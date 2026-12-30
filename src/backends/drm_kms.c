#include <gbm.h>
#include <libinput.h>
#include <libseat.h>
#if defined(__linux__)
#include <linux/input.h>
#endif
#if defined(WINDOW_MANAGER_ENABLE_UDEV)
#include <libudev.h>
#endif
#include <xf86drm.h>
#include <xf86drmMode.h>

#ifndef BUS_USB
#define BUS_USB 0x03
#endif
#ifndef BUS_BLUETOOTH
#define BUS_BLUETOOTH 0x05
#endif
#ifndef BUS_VIRTUAL
#define BUS_VIRTUAL 0x06
#endif
#ifndef BUS_I8042
#define BUS_I8042 0x11
#endif
#ifndef BUS_RS232
#define BUS_RS232 0x13
#endif
#ifndef BUS_I2C
#define BUS_I2C 0x18
#endif

#define MAXIMUM_OPEN_INPUT_DEVICES 128
#define MAXIMUM_REFERENCED_TABLET_TOOLS 64
#define MAXIMUM_DRM_ACTIVE_LEASES 16

typedef struct drm_leasable_connector {
    u32 connector_identifier;
    char name[64];
    char description[256];
} Drm_Leasable_Connector;

typedef struct drm_active_lease {
    bool active;
    u32 lessee_identifier;
    u32 crtc_mask;
} Drm_Active_Lease;

typedef struct drm_framebuffer_info {
    int drm_file_descriptor;
    u32 framebuffer_id;
} Drm_Framebuffer_Info;

typedef struct drm_output_data {
    Output *output;
    u32 connector_id;
    u32 crtc_id;
    drmModeModeInfo mode;
    drmModeCrtc *saved_crtc;
    struct gbm_surface *gbm_surface;
    EGLSurface egl_surface;
    struct gbm_bo *current_buffer_object;
    struct gbm_bo *next_buffer_object;
    bool needs_modeset;
    bool page_flip_pending;
    bool page_flip_is_async;
    bool has_content_type_property;
    u32 content_type_property_id;
    bool has_content_type_enum_value[4];
    u64 content_type_enum_values[4];
    u32 last_applied_content_type;
    bool has_applied_content_type;
} Drm_Output_Data;

typedef struct seat_input_device {
    int file_descriptor;
    int seat_device_id;
    bool active;
} Seat_Input_Device;

typedef struct drm_backend_data {
    struct wl_event_loop *event_loop;
    struct libseat *seat;
    struct wl_event_source *seat_event_source;
    bool session_active;

#if defined(WINDOW_MANAGER_ENABLE_UDEV)
    struct udev *udev;
#endif
    int drm_file_descriptor;
    int drm_seat_device_id;
    char drm_device_path[256];
    bool supports_addfb2_modifiers;
    bool supports_async_page_flip;
    struct wl_event_source *drm_event_source;

    struct gbm_device *gbm_device;
    u32 gbm_format;
    EGLDisplay egl_display;
    EGLConfig egl_config;
    EGLContext egl_context;

    struct libinput *libinput;
    struct wl_event_source *libinput_event_source;
    Seat_Input_Device open_devices[MAXIMUM_OPEN_INPUT_DEVICES];
    struct libinput_tablet_tool *referenced_tablet_tools[MAXIMUM_REFERENCED_TABLET_TOOLS];
    int referenced_tablet_tool_count;

    struct wl_event_source *idle_repaint_source;
    Drm_Output_Data *outputs[16];
    int output_count;

    u32 used_crtc_mask;
    u32 leased_crtc_mask;
    Drm_Leasable_Connector leasable_connectors[MAXIMUM_DRM_LEASE_CONNECTORS];
    int leasable_connector_count;
    Drm_Active_Lease active_leases[MAXIMUM_DRM_ACTIVE_LEASES];
} Drm_Backend_Data;

#define drm_data ((Drm_Backend_Data *)backend_state->backend_data)

static void drm_load_extension_symbol(const char *symbol_name, void *output_pointer) {
    __eglMustCastToProperFunctionPointerType address = eglGetProcAddress(symbol_name);
    memcpy(output_pointer, &address, sizeof(address));
}

static void drm_destroy_framebuffer_callback(struct gbm_bo *buffer_object, void *user_data) {
    UNUSED(buffer_object);

    Drm_Framebuffer_Info *framebuffer = user_data;

    if (framebuffer == NULL) return;

    if (framebuffer->framebuffer_id != 0 && framebuffer->drm_file_descriptor >= 0) {
        drmModeRmFB(framebuffer->drm_file_descriptor, framebuffer->framebuffer_id);
    }

    memory_free(default_allocator, framebuffer);
}

static u32 drm_framebuffer_from_gbm_buffer_object(Drm_Backend_Data *data, struct gbm_bo *buffer_object) {
    Drm_Framebuffer_Info *existing = gbm_bo_get_user_data(buffer_object);

    if (existing != NULL) {
        return existing->framebuffer_id;
    }

    u32 width        = gbm_bo_get_width(buffer_object);
    u32 height       = gbm_bo_get_height(buffer_object);
    u32 format       = gbm_bo_get_format(buffer_object);
    u64 modifier     = gbm_bo_get_modifier(buffer_object);
    int plane_count  = gbm_bo_get_plane_count(buffer_object);

    if (plane_count <= 0) plane_count = 1;
    if (plane_count > 4) plane_count = 4;

    u32 handles[4]   = { 0 };
    u32 strides[4]   = { 0 };
    u32 offsets[4]   = { 0 };
    u64 modifiers[4] = { 0 };

    for (int i = 0; i < plane_count; i++) {
        handles[i]   = gbm_bo_get_handle_for_plane(buffer_object, i).u32;
        strides[i]   = gbm_bo_get_stride_for_plane(buffer_object, i);
        offsets[i]   = gbm_bo_get_offset(buffer_object, i);
        modifiers[i] = modifier;
    }

    u32 framebuffer_id = 0;
    int result         = -1;

    if (data->supports_addfb2_modifiers && modifier != DRM_FORMAT_MOD_INVALID) {
        result = drmModeAddFB2WithModifiers(data->drm_file_descriptor, width, height, format, handles, strides, offsets, modifiers, &framebuffer_id, DRM_MODE_FB_MODIFIERS);
    }

    if (result != 0) {
        result = drmModeAddFB2(data->drm_file_descriptor, width, height, format, handles, strides, offsets, &framebuffer_id, 0);
    }

    if (result != 0) {
        u32 handle = gbm_bo_get_handle(buffer_object).u32;
        u32 stride = gbm_bo_get_stride(buffer_object);
        result     = drmModeAddFB(data->drm_file_descriptor, width, height, 24, 32, stride, handle, &framebuffer_id);
    }

    if (result != 0) {
        fprintf(stderr, "Error: drmModeAddFB failed: %s\n", strerror(errno));
        return 0;
    }

    Drm_Framebuffer_Info *framebuffer = memory_allocate(default_allocator, sizeof(Drm_Framebuffer_Info));
    framebuffer->drm_file_descriptor  = data->drm_file_descriptor;
    framebuffer->framebuffer_id       = framebuffer_id;

    gbm_bo_set_user_data(buffer_object, framebuffer, drm_destroy_framebuffer_callback);

    return framebuffer_id;
}

static void drm_idle_repaint_callback(void *user_data) {
    Drm_Backend_Data *data    = user_data;
    data->idle_repaint_source = NULL;

    if (!data->session_active) return;

    for (int i = 0; i < data->output_count; i++) {
        Drm_Output_Data *output_data = data->outputs[i];

        if (output_data->output->needs_repaint && !output_data->page_flip_pending) {
            window_manager_handle_output_frame(output_data->output);
        }
    }
}

static void drm_backend_schedule_output_frame(Output *output) {
    Drm_Backend_Data *data = drm_data;

    if (data == NULL || output == NULL) return;

    output->needs_repaint = true;

    if (data->session_active && data->idle_repaint_source == NULL && data->event_loop != NULL) {
        data->idle_repaint_source = wl_event_loop_add_idle(data->event_loop, drm_idle_repaint_callback, data);
    }
}

static void drm_page_flip_handler(int file_descriptor, unsigned int frame, unsigned int seconds, unsigned int microseconds, void *user_data) {
    UNUSED(file_descriptor);

    Drm_Output_Data *output_data = user_data;

    if (output_data->current_buffer_object != NULL && output_data->current_buffer_object != output_data->next_buffer_object) {
        gbm_surface_release_buffer(output_data->gbm_surface, output_data->current_buffer_object);
    }

    output_data->current_buffer_object = output_data->next_buffer_object;
    output_data->next_buffer_object    = NULL;
    output_data->page_flip_pending     = false;

    bool was_async_flip           = output_data->page_flip_is_async;
    output_data->page_flip_is_async = false;

    bool has_hardware_timestamp = (seconds != 0 || microseconds != 0);
    u64 timestamp_nanoseconds   = has_hardware_timestamp
        ? ((u64)seconds * 1000000000ULL + (u64)microseconds * 1000ULL)
        : platform_get_time_nanoseconds();
    u32 refresh_nanoseconds     = (output_data->output->refresh_millihertz > 0)
        ? (u32)(1000000000000ULL / (u64)output_data->output->refresh_millihertz)
        : 0;
    u32 presentation_flags      = (was_async_flip ? 0U : WP_PRESENTATION_FEEDBACK_KIND_VSYNC) |
                                  WP_PRESENTATION_FEEDBACK_KIND_HW_COMPLETION |
                                  (has_hardware_timestamp ? WP_PRESENTATION_FEEDBACK_KIND_HW_CLOCK : 0);

    wayland_presentation_finish_output_frame(output_data->output, timestamp_nanoseconds, refresh_nanoseconds, (u64)frame, presentation_flags);

    if (output_data->output->needs_repaint) {
        drm_backend_schedule_output_frame(output_data->output);
    }
}

static int drm_event_handler(int file_descriptor, uint32_t mask, void *user_data) {
    UNUSED(mask);
    UNUSED(user_data);

    drmEventContext event_context = {
        .version           = DRM_EVENT_CONTEXT_VERSION,
        .page_flip_handler = drm_page_flip_handler,
    };

    drmHandleEvent(file_descriptor, &event_context);
    return 0;
}

static int drm_libinput_open_restricted(const char *path, int flags, void *user_data) {
    UNUSED(flags);

    Drm_Backend_Data *data = user_data;
    int file_descriptor    = -1;
    int device_id          = libseat_open_device(data->seat, path, &file_descriptor);

    if (device_id < 0) {
        return -errno;
    }

    for (int i = 0; i < MAXIMUM_OPEN_INPUT_DEVICES; i++) {
        if (!data->open_devices[i].active) {
            data->open_devices[i] = (Seat_Input_Device) {
                .file_descriptor = file_descriptor,
                .seat_device_id  = device_id,
                .active          = true,
            };
            break;
        }
    }

    return file_descriptor;
}

static void drm_libinput_close_restricted(int file_descriptor, void *user_data) {
    Drm_Backend_Data *data = user_data;

    for (int i = 0; i < MAXIMUM_OPEN_INPUT_DEVICES; i++) {
        if (data->open_devices[i].active && data->open_devices[i].file_descriptor == file_descriptor) {
            libseat_close_device(data->seat, data->open_devices[i].seat_device_id);
            data->open_devices[i].active = false;
            break;
        }
    }

    close(file_descriptor);
}

static const struct libinput_interface drm_libinput_interface = {
    .open_restricted  = drm_libinput_open_restricted,
    .close_restricted = drm_libinput_close_restricted,
};

static u32 drm_map_libinput_tool_type(enum libinput_tablet_tool_type tool_type) {
    switch (tool_type) {
        case LIBINPUT_TABLET_TOOL_TYPE_PEN:
            return ZWP_TABLET_TOOL_V2_TYPE_PEN;
        case LIBINPUT_TABLET_TOOL_TYPE_ERASER:
            return ZWP_TABLET_TOOL_V2_TYPE_ERASER;
        case LIBINPUT_TABLET_TOOL_TYPE_BRUSH:
            return ZWP_TABLET_TOOL_V2_TYPE_BRUSH;
        case LIBINPUT_TABLET_TOOL_TYPE_PENCIL:
            return ZWP_TABLET_TOOL_V2_TYPE_PENCIL;
        case LIBINPUT_TABLET_TOOL_TYPE_AIRBRUSH:
            return ZWP_TABLET_TOOL_V2_TYPE_AIRBRUSH;
        case LIBINPUT_TABLET_TOOL_TYPE_MOUSE:
            return ZWP_TABLET_TOOL_V2_TYPE_MOUSE;
        case LIBINPUT_TABLET_TOOL_TYPE_LENS:
            return ZWP_TABLET_TOOL_V2_TYPE_LENS;
        default:
            return ZWP_TABLET_TOOL_V2_TYPE_PEN;
    }
}

#if defined(WINDOW_MANAGER_LIBINPUT_HAS_BUSTYPE)
static bool drm_map_libinput_bus_type(unsigned int libinput_bus_type, u32 *output_bus_type) {
    if (output_bus_type == NULL) return false;

    switch (libinput_bus_type) {
        case BUS_USB:
            *output_bus_type = ZWP_TABLET_V2_BUSTYPE_USB;
            return true;
        case BUS_BLUETOOTH:
            *output_bus_type = ZWP_TABLET_V2_BUSTYPE_BLUETOOTH;
            return true;
        case BUS_VIRTUAL:
            *output_bus_type = ZWP_TABLET_V2_BUSTYPE_VIRTUAL;
            return true;
        case BUS_I8042:
        case BUS_RS232:
            *output_bus_type = ZWP_TABLET_V2_BUSTYPE_SERIAL;
            return true;
        case BUS_I2C:
            *output_bus_type = ZWP_TABLET_V2_BUSTYPE_I2C;
            return true;
        default:
            return false;
    }
}
#endif

static void drm_query_device_node_path(struct libinput_device *device, char *path_buffer, size_t buffer_size) {
    if (path_buffer == NULL || buffer_size == 0) return;

    path_buffer[0] = '\0';

#if defined(WINDOW_MANAGER_ENABLE_UDEV)
    struct udev_device *udev_handle = libinput_device_get_udev_device(device);

    if (udev_handle != NULL) {
        const char *device_node = udev_device_get_devnode(udev_handle);

        if (device_node != NULL && device_node[0] != '\0') {
            snprintf(path_buffer, buffer_size, "%s", device_node);
        }

        udev_device_unref(udev_handle);
    }
#endif

    if (path_buffer[0] == '\0') {
        const char *system_name = libinput_device_get_sysname(device);

        if (system_name != NULL && system_name[0] != '\0') {
            snprintf(path_buffer, buffer_size, "/dev/input/%s", system_name);
        }
    }
}

static void drm_retain_tablet_tool(Drm_Backend_Data *data, struct libinput_tablet_tool *tool) {
    if (data == NULL || tool == NULL) return;

    for (int i = 0; i < data->referenced_tablet_tool_count; i++) {
        if (data->referenced_tablet_tools[i] == tool) return;
    }

    if (data->referenced_tablet_tool_count < MAXIMUM_REFERENCED_TABLET_TOOLS) {
        data->referenced_tablet_tools[data->referenced_tablet_tool_count++] = libinput_tablet_tool_ref(tool);
    }
}

static Wayland_Tablet_Tool *drm_get_or_create_tablet_tool(Drm_Backend_Data *data, Wayland_Tablet *tablet, struct libinput_tablet_tool *raw_tool) {
    if (tablet == NULL || raw_tool == NULL) return NULL;

    bool is_unique               = (libinput_tablet_tool_is_unique(raw_tool) != 0);
    Wayland_Tablet *owner_tablet = is_unique ? NULL : tablet;
    Wayland_Tablet_Tool *tool    = wayland_tablet_find_tool(raw_tool, owner_tablet);

    if (tool != NULL) return tool;

    u32 capability_mask = 0;

    if (libinput_tablet_tool_has_tilt(raw_tool)) capability_mask |= (1U << ZWP_TABLET_TOOL_V2_CAPABILITY_TILT);
    if (libinput_tablet_tool_has_pressure(raw_tool)) capability_mask |= (1U << ZWP_TABLET_TOOL_V2_CAPABILITY_PRESSURE);
    if (libinput_tablet_tool_has_distance(raw_tool)) capability_mask |= (1U << ZWP_TABLET_TOOL_V2_CAPABILITY_DISTANCE);
    if (libinput_tablet_tool_has_rotation(raw_tool)) capability_mask |= (1U << ZWP_TABLET_TOOL_V2_CAPABILITY_ROTATION);
    if (libinput_tablet_tool_has_slider(raw_tool)) capability_mask |= (1U << ZWP_TABLET_TOOL_V2_CAPABILITY_SLIDER);
    if (libinput_tablet_tool_has_wheel(raw_tool)) capability_mask |= (1U << ZWP_TABLET_TOOL_V2_CAPABILITY_WHEEL);

    u64 hardware_serial           = (u64)libinput_tablet_tool_get_serial(raw_tool);
    u64 hardware_identifier_wacom = (u64)libinput_tablet_tool_get_tool_id(raw_tool);

    Tablet_Tool_Description description = {
        .backend_tool                  = raw_tool,
        .owner_tablet                  = owner_tablet,
        .tool_type                     = drm_map_libinput_tool_type(libinput_tablet_tool_get_type(raw_tool)),
        .hardware_serial               = hardware_serial,
        .has_hardware_serial           = (hardware_serial != 0),
        .hardware_identifier_wacom     = hardware_identifier_wacom,
        .has_hardware_identifier_wacom = (hardware_identifier_wacom != 0),
        .capability_mask               = capability_mask,
    };

    drm_retain_tablet_tool(data, raw_tool);
    return wayland_tablet_add_tool(&description);
}

static void drm_handle_tablet_device_added(struct libinput_device *device) {
    char device_path[256];
    drm_query_device_node_path(device, device_path, sizeof(device_path));

    if (libinput_device_has_capability(device, LIBINPUT_DEVICE_CAP_TABLET_TOOL)) {
        u32 bus_type     = 0;
        bool has_bus_type = false;

#if defined(WINDOW_MANAGER_LIBINPUT_HAS_BUSTYPE)
        has_bus_type = drm_map_libinput_bus_type(libinput_device_get_id_bustype(device), &bus_type);
#endif

        u32 vendor_identifier  = (u32)libinput_device_get_id_vendor(device);
        u32 product_identifier = (u32)libinput_device_get_id_product(device);

        Tablet_Device_Description description = {
            .backend_device                = device,
            .device_group                  = libinput_device_get_device_group(device),
            .name                          = libinput_device_get_name(device),
            .vendor_identifier             = vendor_identifier,
            .product_identifier            = product_identifier,
            .has_vendor_product_identifier = (vendor_identifier != 0 || product_identifier != 0),
            .bus_type                      = bus_type,
            .has_bus_type                  = has_bus_type,
            .paths                         = { device_path },
            .path_count                    = (device_path[0] != '\0') ? 1 : 0,
        };

        wayland_tablet_add_device(&description);
    }

    if (libinput_device_has_capability(device, LIBINPUT_DEVICE_CAP_TABLET_PAD)) {
        int button_count = libinput_device_tablet_pad_get_num_buttons(device);
        int ring_count   = libinput_device_tablet_pad_get_num_rings(device);
        int strip_count  = libinput_device_tablet_pad_get_num_strips(device);
        int dial_count   = 0;

#if defined(WINDOW_MANAGER_LIBINPUT_HAS_TABLET_PAD_DIAL)
        dial_count = libinput_device_tablet_pad_get_num_dials(device);
#endif

        if (button_count < 0) button_count = 0;
        if (ring_count < 0) ring_count = 0;
        if (strip_count < 0) strip_count = 0;
        if (dial_count < 0) dial_count = 0;

        int raw_group_count = libinput_device_tablet_pad_get_num_mode_groups(device);
        int group_limit     = MIN(MAX(0, raw_group_count), MAXIMUM_TABLET_PAD_GROUPS);

        Tablet_Pad_Description description = { 0 };
        description.backend_device         = device;
        description.device_group           = libinput_device_get_device_group(device);
        description.path                   = (device_path[0] != '\0') ? device_path : NULL;
        description.button_count           = (u32)button_count;
        description.ring_count             = (u32)ring_count;
        description.strip_count            = (u32)strip_count;
        description.dial_count             = (u32)dial_count;
        description.group_count            = group_limit;

        for (int group_index = 0; group_index < group_limit; group_index++) {
            struct libinput_tablet_pad_mode_group *mode_group = libinput_device_tablet_pad_get_mode_group(device, (unsigned int)group_index);

            if (mode_group == NULL) continue;

            Tablet_Pad_Group_Description *group_description = &description.groups[group_index];
            group_description->mode_count                   = MAX(1U, libinput_tablet_pad_mode_group_get_num_modes(mode_group));
            group_description->current_mode                 = libinput_tablet_pad_mode_group_get_mode(mode_group);

            int button_limit = MIN(button_count, MAXIMUM_TABLET_PAD_BUTTONS);

            for (int button_index = 0; button_index < button_limit; button_index++) {
                if (libinput_tablet_pad_mode_group_has_button(mode_group, (unsigned int)button_index) &&
                    !libinput_tablet_pad_mode_group_button_is_toggle(mode_group, (unsigned int)button_index)) {
                    group_description->buttons[group_description->button_count++] = (u32)button_index;
                }
            }

            int ring_limit = MIN(ring_count, MAXIMUM_TABLET_PAD_CONTROLS);

            for (int ring_index = 0; ring_index < ring_limit; ring_index++) {
                if (libinput_tablet_pad_mode_group_has_ring(mode_group, (unsigned int)ring_index)) {
                    group_description->rings[group_description->ring_count++] = (u32)ring_index;
                }
            }

            int strip_limit = MIN(strip_count, MAXIMUM_TABLET_PAD_CONTROLS);

            for (int strip_index = 0; strip_index < strip_limit; strip_index++) {
                if (libinput_tablet_pad_mode_group_has_strip(mode_group, (unsigned int)strip_index)) {
                    group_description->strips[group_description->strip_count++] = (u32)strip_index;
                }
            }

#if defined(WINDOW_MANAGER_LIBINPUT_HAS_TABLET_PAD_DIAL)
            int dial_limit = MIN(dial_count, MAXIMUM_TABLET_PAD_CONTROLS);

            for (int dial_index = 0; dial_index < dial_limit; dial_index++) {
                if (libinput_tablet_pad_mode_group_has_dial(mode_group, (unsigned int)dial_index)) {
                    group_description->dials[group_description->dial_count++] = (u32)dial_index;
                }
            }
#endif
        }

        wayland_tablet_add_pad(&description);
    }
}

static void drm_handle_tablet_tool_libinput_event(Drm_Backend_Data *data, struct libinput_event *event, enum libinput_event_type event_type) {
    struct libinput_device *device                 = libinput_event_get_device(event);
    struct libinput_event_tablet_tool *tablet_event = libinput_event_get_tablet_tool_event(event);

    if (device == NULL || tablet_event == NULL) return;

    Wayland_Tablet *tablet = wayland_tablet_find_by_backend_device(device);

    if (tablet == NULL) return;

    struct libinput_tablet_tool *raw_tool = libinput_event_tablet_tool_get_tool(tablet_event);
    Wayland_Tablet_Tool *tool             = drm_get_or_create_tablet_tool(data, tablet, raw_tool);

    if (tool == NULL) return;

    Output *output                      = backend_get_primary_output();
    Tablet_Tool_Frame_Event frame_event = { 0 };
    frame_event.time_milliseconds       = (u32)(libinput_event_tablet_tool_get_time_usec(tablet_event) / 1000ULL);

    if (event_type == LIBINPUT_EVENT_TABLET_TOOL_PROXIMITY) {
        enum libinput_tablet_tool_proximity_state state = libinput_event_tablet_tool_get_proximity_state(tablet_event);
        frame_event.has_proximity_change                = true;
        frame_event.proximity_in                        = (state == LIBINPUT_TABLET_TOOL_PROXIMITY_STATE_IN);
    }

    if (event_type == LIBINPUT_EVENT_TABLET_TOOL_TIP) {
        enum libinput_tablet_tool_tip_state state = libinput_event_tablet_tool_get_tip_state(tablet_event);
        frame_event.has_tip_change                = true;
        frame_event.tip_down                      = (state == LIBINPUT_TABLET_TOOL_TIP_DOWN);
    }

    if (event_type == LIBINPUT_EVENT_TABLET_TOOL_BUTTON) {
        frame_event.has_button     = true;
        frame_event.button_code    = libinput_event_tablet_tool_get_button(tablet_event);
        frame_event.button_pressed = (libinput_event_tablet_tool_get_button_state(tablet_event) == LIBINPUT_BUTTON_STATE_PRESSED);
    }

    bool should_read_position = (output != NULL) &&
                                (event_type == LIBINPUT_EVENT_TABLET_TOOL_PROXIMITY ||
                                 event_type == LIBINPUT_EVENT_TABLET_TOOL_TIP ||
                                 libinput_event_tablet_tool_x_has_changed(tablet_event) ||
                                 libinput_event_tablet_tool_y_has_changed(tablet_event));

    if (should_read_position) {
        frame_event.has_position = true;
        frame_event.global_x     = libinput_event_tablet_tool_get_x_transformed(tablet_event, (uint32_t)output->width);
        frame_event.global_y     = libinput_event_tablet_tool_get_y_transformed(tablet_event, (uint32_t)output->height);
    }

    if (libinput_event_tablet_tool_pressure_has_changed(tablet_event)) {
        float64 normalized = libinput_event_tablet_tool_get_pressure(tablet_event);

        if (normalized < 0.0) normalized = 0.0;
        if (normalized > 1.0) normalized = 1.0;

        frame_event.has_pressure   = true;
        frame_event.pressure_value = (u32)(normalized * 65535.0 + 0.5);
    }

    if (libinput_event_tablet_tool_distance_has_changed(tablet_event)) {
        float64 normalized = libinput_event_tablet_tool_get_distance(tablet_event);

        if (normalized < 0.0) normalized = 0.0;
        if (normalized > 1.0) normalized = 1.0;

        frame_event.has_distance   = true;
        frame_event.distance_value = (u32)(normalized * 65535.0 + 0.5);
    }

    if (libinput_event_tablet_tool_tilt_x_has_changed(tablet_event) ||
        libinput_event_tablet_tool_tilt_y_has_changed(tablet_event)) {
        frame_event.has_tilt = true;
        frame_event.tilt_x   = libinput_event_tablet_tool_get_tilt_x(tablet_event);
        frame_event.tilt_y   = libinput_event_tablet_tool_get_tilt_y(tablet_event);
    }

    if (libinput_event_tablet_tool_rotation_has_changed(tablet_event)) {
        frame_event.has_rotation     = true;
        frame_event.rotation_degrees = libinput_event_tablet_tool_get_rotation(tablet_event);
    }

    if (libinput_event_tablet_tool_slider_has_changed(tablet_event)) {
        float64 normalized = libinput_event_tablet_tool_get_slider_position(tablet_event);

        if (normalized < -1.0) normalized = -1.0;
        if (normalized > 1.0) normalized = 1.0;

        frame_event.has_slider   = true;
        frame_event.slider_value = (s32)(normalized * 65535.0);
    }

    if (libinput_event_tablet_tool_wheel_has_changed(tablet_event)) {
        frame_event.has_wheel     = true;
        frame_event.wheel_degrees = libinput_event_tablet_tool_get_wheel_delta(tablet_event);
        frame_event.wheel_clicks  = (s32)libinput_event_tablet_tool_get_wheel_delta_discrete(tablet_event);
    }

    window_manager_handle_tablet_tool_event(tablet, tool, &frame_event);
}

static int drm_libinput_event_handler(int file_descriptor, uint32_t mask, void *user_data) {
    UNUSED(file_descriptor);
    UNUSED(mask);

    Drm_Backend_Data *data = user_data;

    if (data->libinput == NULL) return 0;

    libinput_dispatch(data->libinput);

    struct libinput_event *event = NULL;

    while ((event = libinput_get_event(data->libinput)) != NULL) {
        enum libinput_event_type event_type = libinput_event_get_type(event);

        switch (event_type) {
            case LIBINPUT_EVENT_KEYBOARD_KEY: {
                struct libinput_event_keyboard *keyboard_event = libinput_event_get_keyboard_event(event);
                u32 time_milliseconds = (u32)(libinput_event_keyboard_get_time_usec(keyboard_event) / 1000ULL);
                u32 keycode           = libinput_event_keyboard_get_key(keyboard_event);
                bool pressed          = (libinput_event_keyboard_get_key_state(keyboard_event) == LIBINPUT_KEY_STATE_PRESSED);

                window_manager_handle_key_event(time_milliseconds, keycode, pressed);
                break;
            }

            case LIBINPUT_EVENT_POINTER_MOTION: {
                struct libinput_event_pointer *pointer_event = libinput_event_get_pointer_event(event);
                u32 time_milliseconds = (u32)(libinput_event_pointer_get_time_usec(pointer_event) / 1000ULL);
                float64 delta_x       = libinput_event_pointer_get_dx(pointer_event);
                float64 delta_y       = libinput_event_pointer_get_dy(pointer_event);

                window_manager_handle_pointer_motion_relative(time_milliseconds, delta_x, delta_y);
                break;
            }

            case LIBINPUT_EVENT_POINTER_MOTION_ABSOLUTE: {
                Output *output = backend_get_primary_output();

                if (output != NULL) {
                    struct libinput_event_pointer *pointer_event = libinput_event_get_pointer_event(event);
                    u32 time_milliseconds = (u32)(libinput_event_pointer_get_time_usec(pointer_event) / 1000ULL);
                    float64 x             = libinput_event_pointer_get_absolute_x_transformed(pointer_event, (uint32_t)output->width);
                    float64 y             = libinput_event_pointer_get_absolute_y_transformed(pointer_event, (uint32_t)output->height);

                    window_manager_handle_pointer_motion_absolute(time_milliseconds, x, y);
                }

                break;
            }

            case LIBINPUT_EVENT_POINTER_BUTTON: {
                struct libinput_event_pointer *pointer_event = libinput_event_get_pointer_event(event);
                u32 time_milliseconds = (u32)(libinput_event_pointer_get_time_usec(pointer_event) / 1000ULL);
                u32 button_code       = libinput_event_pointer_get_button(pointer_event);
                bool pressed          = (libinput_event_pointer_get_button_state(pointer_event) == LIBINPUT_BUTTON_STATE_PRESSED);

                window_manager_handle_pointer_button(time_milliseconds, button_code, pressed);
                break;
            }

            case LIBINPUT_EVENT_DEVICE_ADDED:
            case LIBINPUT_EVENT_DEVICE_REMOVED: {
                struct libinput_device *device = libinput_event_get_device(event);

                if (event_type == LIBINPUT_EVENT_DEVICE_ADDED) {
                    if (libinput_device_has_capability(device, LIBINPUT_DEVICE_CAP_TOUCH)) {
                        wayland_seat_set_touch_capability(true);
                    }

                    drm_handle_tablet_device_added(device);
                } else {
                    Wayland_Tablet_Pad *pad = wayland_tablet_find_pad_by_backend_device(device);

                    if (pad != NULL) {
                        wayland_tablet_remove_pad(pad);
                    }

                    Wayland_Tablet *tablet = wayland_tablet_find_by_backend_device(device);

                    if (tablet != NULL) {
                        wayland_tablet_remove_device(tablet);
                    }
                }

                break;
            }

            case LIBINPUT_EVENT_TABLET_TOOL_PROXIMITY:
            case LIBINPUT_EVENT_TABLET_TOOL_AXIS:
            case LIBINPUT_EVENT_TABLET_TOOL_TIP:
            case LIBINPUT_EVENT_TABLET_TOOL_BUTTON: {
                drm_handle_tablet_tool_libinput_event(data, event, event_type);
                break;
            }

            case LIBINPUT_EVENT_TABLET_PAD_BUTTON: {
                struct libinput_device *device               = libinput_event_get_device(event);
                Wayland_Tablet_Pad *pad                      = wayland_tablet_find_pad_by_backend_device(device);
                struct libinput_event_tablet_pad *pad_event  = libinput_event_get_tablet_pad_event(event);

                if (pad != NULL && pad_event != NULL) {
                    u32 time_milliseconds                             = (u32)(libinput_event_tablet_pad_get_time_usec(pad_event) / 1000ULL);
                    u32 button_index                                  = libinput_event_tablet_pad_get_button_number(pad_event);
                    bool pressed                                      = (libinput_event_tablet_pad_get_button_state(pad_event) == LIBINPUT_BUTTON_STATE_PRESSED);
                    u32 mode                                          = libinput_event_tablet_pad_get_mode(pad_event);
                    struct libinput_tablet_pad_mode_group *mode_group = libinput_event_tablet_pad_get_mode_group(pad_event);
                    u32 group_index                                   = (mode_group != NULL) ? libinput_tablet_pad_mode_group_get_index(mode_group) : 0U;
                    bool is_mode_toggle                               = (mode_group != NULL) && (libinput_tablet_pad_mode_group_button_is_toggle(mode_group, button_index) != 0);

                    window_manager_handle_tablet_pad_button(pad, time_milliseconds, group_index, mode, button_index, pressed, is_mode_toggle);
                }

                break;
            }

            case LIBINPUT_EVENT_TABLET_PAD_RING: {
                struct libinput_device *device              = libinput_event_get_device(event);
                Wayland_Tablet_Pad *pad                     = wayland_tablet_find_pad_by_backend_device(device);
                struct libinput_event_tablet_pad *pad_event = libinput_event_get_tablet_pad_event(event);

                if (pad != NULL && pad_event != NULL) {
                    u32 time_milliseconds = (u32)(libinput_event_tablet_pad_get_time_usec(pad_event) / 1000ULL);
                    u32 ring_index        = libinput_event_tablet_pad_get_ring_number(pad_event);
                    float64 angle_degrees = libinput_event_tablet_pad_get_ring_position(pad_event);
                    bool is_stop          = (angle_degrees < 0.0);
                    bool is_finger_source = (libinput_event_tablet_pad_get_ring_source(pad_event) == LIBINPUT_TABLET_PAD_RING_SOURCE_FINGER);

                    window_manager_handle_tablet_pad_ring(pad, time_milliseconds, ring_index, !is_stop, is_stop ? 0.0 : angle_degrees, is_stop, is_finger_source);
                }

                break;
            }

            case LIBINPUT_EVENT_TABLET_PAD_STRIP: {
                struct libinput_device *device              = libinput_event_get_device(event);
                Wayland_Tablet_Pad *pad                     = wayland_tablet_find_pad_by_backend_device(device);
                struct libinput_event_tablet_pad *pad_event = libinput_event_get_tablet_pad_event(event);

                if (pad != NULL && pad_event != NULL) {
                    u32 time_milliseconds = (u32)(libinput_event_tablet_pad_get_time_usec(pad_event) / 1000ULL);
                    u32 strip_index       = libinput_event_tablet_pad_get_strip_number(pad_event);
                    float64 normalized    = libinput_event_tablet_pad_get_strip_position(pad_event);
                    bool is_stop          = (normalized < 0.0);
                    u32 position_value    = 0;

                    if (!is_stop) {
                        if (normalized > 1.0) normalized = 1.0;
                        position_value = (u32)(normalized * 65535.0 + 0.5);
                    }

                    bool is_finger_source = (libinput_event_tablet_pad_get_strip_source(pad_event) == LIBINPUT_TABLET_PAD_STRIP_SOURCE_FINGER);
                    window_manager_handle_tablet_pad_strip(pad, time_milliseconds, strip_index, !is_stop, position_value, is_stop, is_finger_source);
                }

                break;
            }

#if defined(WINDOW_MANAGER_LIBINPUT_HAS_TABLET_PAD_DIAL)
            case LIBINPUT_EVENT_TABLET_PAD_DIAL: {
                struct libinput_device *device              = libinput_event_get_device(event);
                Wayland_Tablet_Pad *pad                     = wayland_tablet_find_pad_by_backend_device(device);
                struct libinput_event_tablet_pad *pad_event = libinput_event_get_tablet_pad_event(event);

                if (pad != NULL && pad_event != NULL) {
                    u32 time_milliseconds = (u32)(libinput_event_tablet_pad_get_time_usec(pad_event) / 1000ULL);
                    u32 dial_index        = libinput_event_tablet_pad_get_dial_number(pad_event);
                    float64 delta_value   = libinput_event_tablet_pad_get_dial_delta_v120(pad_event);
                    s32 rounded_delta     = (s32)((delta_value >= 0.0) ? (delta_value + 0.5) : (delta_value - 0.5));

                    window_manager_handle_tablet_pad_dial(pad, time_milliseconds, dial_index, rounded_delta);
                }

                break;
            }
#endif

#if defined(WINDOW_MANAGER_LIBINPUT_HAS_TABLET_PAD_KEY)
            case LIBINPUT_EVENT_TABLET_PAD_KEY: {
                struct libinput_event_tablet_pad *pad_event = libinput_event_get_tablet_pad_event(event);

                if (pad_event != NULL) {
                    u32 time_milliseconds = (u32)(libinput_event_tablet_pad_get_time_usec(pad_event) / 1000ULL);
                    u32 keycode           = libinput_event_tablet_pad_get_key(pad_event);
                    bool pressed          = (libinput_event_tablet_pad_get_key_state(pad_event) == LIBINPUT_KEY_STATE_PRESSED);

                    window_manager_handle_key_event(time_milliseconds, keycode, pressed);
                }

                break;
            }
#endif

            case LIBINPUT_EVENT_TOUCH_DOWN: {
                Output *output = backend_get_primary_output();

                if (output != NULL) {
                    struct libinput_event_touch *touch_event = libinput_event_get_touch_event(event);
                    u32 time_milliseconds = (u32)(libinput_event_touch_get_time_usec(touch_event) / 1000ULL);
                    s32 touch_id          = libinput_event_touch_get_slot(touch_event);
                    float64 x             = libinput_event_touch_get_x_transformed(touch_event, (uint32_t)output->width);
                    float64 y             = libinput_event_touch_get_y_transformed(touch_event, (uint32_t)output->height);

                    window_manager_handle_touch_down(time_milliseconds, touch_id, x, y);
                }

                break;
            }

            case LIBINPUT_EVENT_TOUCH_MOTION: {
                Output *output = backend_get_primary_output();

                if (output != NULL) {
                    struct libinput_event_touch *touch_event = libinput_event_get_touch_event(event);
                    u32 time_milliseconds = (u32)(libinput_event_touch_get_time_usec(touch_event) / 1000ULL);
                    s32 touch_id          = libinput_event_touch_get_slot(touch_event);
                    float64 x             = libinput_event_touch_get_x_transformed(touch_event, (uint32_t)output->width);
                    float64 y             = libinput_event_touch_get_y_transformed(touch_event, (uint32_t)output->height);

                    window_manager_handle_touch_motion(time_milliseconds, touch_id, x, y);
                }

                break;
            }

            case LIBINPUT_EVENT_TOUCH_UP: {
                struct libinput_event_touch *touch_event = libinput_event_get_touch_event(event);
                u32 time_milliseconds = (u32)(libinput_event_touch_get_time_usec(touch_event) / 1000ULL);
                s32 touch_id          = libinput_event_touch_get_slot(touch_event);

                window_manager_handle_touch_up(time_milliseconds, touch_id);
                break;
            }

            case LIBINPUT_EVENT_TOUCH_FRAME: {
                window_manager_handle_touch_frame();
                break;
            }

            case LIBINPUT_EVENT_TOUCH_CANCEL: {
                window_manager_handle_touch_cancel();
                break;
            }

            case LIBINPUT_EVENT_POINTER_SCROLL_WHEEL:
            case LIBINPUT_EVENT_POINTER_SCROLL_FINGER:
            case LIBINPUT_EVENT_POINTER_SCROLL_CONTINUOUS: {
                struct libinput_event_pointer *pointer_event = libinput_event_get_pointer_event(event);
                u32 time_milliseconds = (u32)(libinput_event_pointer_get_time_usec(pointer_event) / 1000ULL);
                u32 axis_source       = WL_POINTER_AXIS_SOURCE_WHEEL;

                if (event_type == LIBINPUT_EVENT_POINTER_SCROLL_FINGER) {
                    axis_source = WL_POINTER_AXIS_SOURCE_FINGER;
                } else if (event_type == LIBINPUT_EVENT_POINTER_SCROLL_CONTINUOUS) {
                    axis_source = WL_POINTER_AXIS_SOURCE_CONTINUOUS;
                }

                if (libinput_event_pointer_has_axis(pointer_event, LIBINPUT_POINTER_AXIS_SCROLL_VERTICAL)) {
                    float64 delta = libinput_event_pointer_get_scroll_value(pointer_event, LIBINPUT_POINTER_AXIS_SCROLL_VERTICAL);
                    s32 value120  = (event_type == LIBINPUT_EVENT_POINTER_SCROLL_WHEEL)
                        ? (s32)libinput_event_pointer_get_scroll_value_v120(pointer_event, LIBINPUT_POINTER_AXIS_SCROLL_VERTICAL)
                        : 0;
                    window_manager_handle_pointer_axis_detailed(time_milliseconds, false, delta, value120, axis_source, delta == 0.0);
                }

                if (libinput_event_pointer_has_axis(pointer_event, LIBINPUT_POINTER_AXIS_SCROLL_HORIZONTAL)) {
                    float64 delta = libinput_event_pointer_get_scroll_value(pointer_event, LIBINPUT_POINTER_AXIS_SCROLL_HORIZONTAL);
                    s32 value120  = (event_type == LIBINPUT_EVENT_POINTER_SCROLL_WHEEL)
                        ? (s32)libinput_event_pointer_get_scroll_value_v120(pointer_event, LIBINPUT_POINTER_AXIS_SCROLL_HORIZONTAL)
                        : 0;
                    window_manager_handle_pointer_axis_detailed(time_milliseconds, true, delta, value120, axis_source, delta == 0.0);
                }

                break;
            }

            case LIBINPUT_EVENT_GESTURE_SWIPE_BEGIN:
            case LIBINPUT_EVENT_GESTURE_SWIPE_UPDATE:
            case LIBINPUT_EVENT_GESTURE_SWIPE_END:
            case LIBINPUT_EVENT_GESTURE_PINCH_BEGIN:
            case LIBINPUT_EVENT_GESTURE_PINCH_UPDATE:
            case LIBINPUT_EVENT_GESTURE_PINCH_END:
            case LIBINPUT_EVENT_SWITCH_TOGGLE:
#if defined(WINDOW_MANAGER_LIBINPUT_HAS_GESTURE_HOLD)
            case LIBINPUT_EVENT_GESTURE_HOLD_BEGIN:
            case LIBINPUT_EVENT_GESTURE_HOLD_END:
#endif
                window_manager_notify_input_activity();
                break;

            default:
                break;
        }

        libinput_event_destroy(event);
    }

    return 0;
}

static void drm_seat_enable_callback(struct libseat *seat, void *user_data) {
    UNUSED(seat);

    Drm_Backend_Data *data = user_data;
    data->session_active   = true;

    if (data->libinput != NULL) {
        libinput_resume(data->libinput);
    }

    window_manager_notify_input_activity();

    for (int i = 0; i < data->output_count; i++) {
        data->outputs[i]->needs_modeset            = true;
        data->outputs[i]->has_applied_content_type = false;
        drm_backend_schedule_output_frame(data->outputs[i]->output);
    }
}

static void drm_seat_disable_callback(struct libseat *seat, void *user_data) {
    Drm_Backend_Data *data = user_data;
    data->session_active   = false;

    lock_screen_cancel_key_repeat();
    launcher_cancel_key_repeat();
    wayland_tablet_clear_all_tool_focus();
    wayland_drm_lease_revoke_all_leases();

    if (data->libinput != NULL) {
        libinput_suspend(data->libinput);
    }

    libseat_disable_seat(seat);
}

static const struct libseat_seat_listener drm_seat_listener = {
    .enable_seat  = drm_seat_enable_callback,
    .disable_seat = drm_seat_disable_callback,
};

static int drm_seat_event_handler(int file_descriptor, uint32_t mask, void *user_data) {
    UNUSED(file_descriptor);
    UNUSED(mask);

    Drm_Backend_Data *data = user_data;

    if (libseat_dispatch(data->seat, 0) < 0) {
        quit = true;
    }

    return 0;
}

static bool drm_input_initialize(Drm_Backend_Data *data) {
#if defined(WINDOW_MANAGER_ENABLE_UDEV)
    data->udev = udev_new();

    if (data->udev == NULL) {
        fprintf(stderr, "Error: udev_new failed\n");
        return false;
    }

    data->libinput = libinput_udev_create_context(&drm_libinput_interface, data, data->udev);

    if (data->libinput == NULL) {
        fprintf(stderr, "Error: libinput_udev_create_context failed\n");
        return false;
    }

    const char *seat_name = libseat_seat_name(data->seat);

    if (libinput_udev_assign_seat(data->libinput, (seat_name != NULL) ? seat_name : "seat0") != 0) {
        fprintf(stderr, "Error: libinput_udev_assign_seat failed\n");
        return false;
    }

    return true;
#else
    data->libinput = libinput_path_create_context(&drm_libinput_interface, data);

    if (data->libinput == NULL) {
        fprintf(stderr, "Error: libinput_path_create_context failed\n");
        return false;
    }

    int path_count                  = 0;
    const char *const *device_paths = platform_get_default_input_device_paths(&path_count);
    int added_device_count          = 0;

    for (int i = 0; i < path_count; i++) {
        if (access(device_paths[i], F_OK) != 0) continue;

        if (libinput_path_add_device(data->libinput, device_paths[i]) != NULL) {
            added_device_count += 1;
        }
    }

    if (added_device_count == 0) {
        fprintf(stderr, "Warning: no input devices could be opened via libinput path backend\n");
    }

    return true;
#endif
}

static void drm_input_shutdown(Drm_Backend_Data *data) {
    for (int i = 0; i < data->referenced_tablet_tool_count; i++) {
        if (data->referenced_tablet_tools[i] != NULL) {
            libinput_tablet_tool_unref(data->referenced_tablet_tools[i]);
            data->referenced_tablet_tools[i] = NULL;
        }
    }

    data->referenced_tablet_tool_count = 0;

    if (data->libinput != NULL) {
        libinput_unref(data->libinput);
        data->libinput = NULL;
    }

#if defined(WINDOW_MANAGER_ENABLE_UDEV)
    if (data->udev != NULL) {
        udev_unref(data->udev);
        data->udev = NULL;
    }
#endif
}

static bool drm_choose_egl_config_for_format(Drm_Backend_Data *data, u32 gbm_format) {
    static const EGLint config_attributes[] = {
        EGL_SURFACE_TYPE,    EGL_WINDOW_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_RED_SIZE,        8,
        EGL_GREEN_SIZE,      8,
        EGL_BLUE_SIZE,       8,
        EGL_NONE,
    };

    EGLint total_config_count = 0;

    if (!eglChooseConfig(data->egl_display, config_attributes, NULL, 0, &total_config_count) || total_config_count <= 0) {
        return false;
    }

    EGLConfig *configs = memory_allocate_uninitialized(temporary_allocator, (s64)total_config_count * (s64)sizeof(EGLConfig));

    if (!eglChooseConfig(data->egl_display, config_attributes, configs, total_config_count, &total_config_count)) {
        return false;
    }

    for (int i = 0; i < total_config_count; i++) {
        EGLint visual_id = 0;

        if (eglGetConfigAttrib(data->egl_display, configs[i], EGL_NATIVE_VISUAL_ID, &visual_id) && (u32)visual_id == gbm_format) {
            data->egl_config = configs[i];
            return true;
        }
    }

    return false;
}

static bool drm_initialize_egl(Drm_Backend_Data *data) {
    PFNEGLGETPLATFORMDISPLAYEXTPROC get_platform_display = NULL;
    drm_load_extension_symbol("eglGetPlatformDisplayEXT", &get_platform_display);

    if (get_platform_display != NULL) {
        data->egl_display = get_platform_display(EGL_PLATFORM_GBM_KHR, data->gbm_device, NULL);
    }

    if (data->egl_display == EGL_NO_DISPLAY) {
        data->egl_display = eglGetDisplay((EGLNativeDisplayType)data->gbm_device);
    }

    if (data->egl_display == EGL_NO_DISPLAY) {
        fprintf(stderr, "Error: DRM backend failed to get EGLDisplay\n");
        return false;
    }

    EGLint major_version = 0;
    EGLint minor_version = 0;

    if (!eglInitialize(data->egl_display, &major_version, &minor_version)) {
        fprintf(stderr, "Error: DRM backend failed to initialize EGL\n");
        return false;
    }

    if (!eglBindAPI(EGL_OPENGL_ES_API)) {
        fprintf(stderr, "Error: DRM backend failed to bind OpenGL ES API\n");
        return false;
    }

    data->gbm_format = GBM_FORMAT_XRGB8888;

    if (!drm_choose_egl_config_for_format(data, data->gbm_format)) {
        data->gbm_format = GBM_FORMAT_ARGB8888;

        if (!drm_choose_egl_config_for_format(data, data->gbm_format)) {
            fprintf(stderr, "Error: DRM backend failed to find EGLConfig matching GBM visual ID\n");
            return false;
        }
    }

    static const EGLint context_attributes[] = {
        EGL_CONTEXT_CLIENT_VERSION, 2,
        EGL_NONE,
    };

    data->egl_context = eglCreateContext(data->egl_display, data->egl_config, EGL_NO_CONTEXT, context_attributes);

    if (data->egl_context == EGL_NO_CONTEXT) {
        fprintf(stderr, "Error: DRM backend failed to create EGLContext\n");
        return false;
    }

    return true;
}

static const char *drm_connector_type_name(u32 connector_type) {
    switch (connector_type) {
        case DRM_MODE_CONNECTOR_VGA:         return "VGA";
        case DRM_MODE_CONNECTOR_DVII:        return "DVI-I";
        case DRM_MODE_CONNECTOR_DVID:        return "DVI-D";
        case DRM_MODE_CONNECTOR_DVIA:        return "DVI-A";
        case DRM_MODE_CONNECTOR_Composite:   return "Composite";
        case DRM_MODE_CONNECTOR_SVIDEO:      return "SVIDEO";
        case DRM_MODE_CONNECTOR_LVDS:        return "LVDS";
        case DRM_MODE_CONNECTOR_Component:   return "Component";
        case DRM_MODE_CONNECTOR_9PinDIN:     return "DIN";
        case DRM_MODE_CONNECTOR_DisplayPort: return "DP";
        case DRM_MODE_CONNECTOR_HDMIA:       return "HDMI-A";
        case DRM_MODE_CONNECTOR_HDMIB:       return "HDMI-B";
        case DRM_MODE_CONNECTOR_TV:          return "TV";
        case DRM_MODE_CONNECTOR_eDP:         return "eDP";
        case DRM_MODE_CONNECTOR_VIRTUAL:     return "Virtual";
        case DRM_MODE_CONNECTOR_DSI:         return "DSI";
        case DRM_MODE_CONNECTOR_DPI:         return "DPI";
#ifdef DRM_MODE_CONNECTOR_WRITEBACK
        case DRM_MODE_CONNECTOR_WRITEBACK:   return "Writeback";
#endif
#ifdef DRM_MODE_CONNECTOR_SPI
        case DRM_MODE_CONNECTOR_SPI:         return "SPI";
#endif
#ifdef DRM_MODE_CONNECTOR_USB
        case DRM_MODE_CONNECTOR_USB:         return "USB";
#endif
        default:                             return "Unknown";
    }
}

static bool drm_connector_is_non_desktop(int drm_file_descriptor, const drmModeConnector *connector) {
    if (drm_file_descriptor < 0 || connector == NULL) return false;

    for (int i = 0; i < connector->count_props; i++) {
        drmModePropertyRes *property = drmModeGetProperty(drm_file_descriptor, connector->props[i]);

        if (property == NULL) continue;

        bool matched = (strcmp(property->name, "non-desktop") == 0);
        drmModeFreeProperty(property);

        if (matched) {
            return connector->prop_values[i] != 0;
        }
    }

    return false;
}

static void drm_output_discover_content_type_property(int drm_file_descriptor, const drmModeConnector *connector, Drm_Output_Data *output_data) {
    if (drm_file_descriptor < 0 || connector == NULL || output_data == NULL) return;

    output_data->has_content_type_property = false;
    output_data->content_type_property_id  = 0;
    output_data->has_applied_content_type  = false;
    output_data->last_applied_content_type = WP_CONTENT_TYPE_V1_TYPE_NONE;

    for (int i = 0; i < 4; i++) {
        output_data->has_content_type_enum_value[i] = false;
        output_data->content_type_enum_values[i]    = 0;
    }

    for (int i = 0; i < connector->count_props; i++) {
        drmModePropertyRes *property = drmModeGetProperty(drm_file_descriptor, connector->props[i]);

        if (property == NULL) continue;

        bool matched = (strcmp(property->name, "content type") == 0) && ((property->flags & DRM_MODE_PROP_ENUM) != 0);

        if (matched) {
            output_data->has_content_type_property = true;
            output_data->content_type_property_id  = property->prop_id;

            for (int enum_index = 0; enum_index < property->count_enums; enum_index++) {
                const char *enum_name = property->enums[enum_index].name;
                u64 enum_value        = property->enums[enum_index].value;

                if (strcmp(enum_name, "No Data") == 0) {
                    output_data->has_content_type_enum_value[WP_CONTENT_TYPE_V1_TYPE_NONE] = true;
                    output_data->content_type_enum_values[WP_CONTENT_TYPE_V1_TYPE_NONE]    = enum_value;
                } else if (strcmp(enum_name, "Photo") == 0) {
                    output_data->has_content_type_enum_value[WP_CONTENT_TYPE_V1_TYPE_PHOTO] = true;
                    output_data->content_type_enum_values[WP_CONTENT_TYPE_V1_TYPE_PHOTO]    = enum_value;
                } else if (strcmp(enum_name, "Cinema") == 0) {
                    output_data->has_content_type_enum_value[WP_CONTENT_TYPE_V1_TYPE_VIDEO] = true;
                    output_data->content_type_enum_values[WP_CONTENT_TYPE_V1_TYPE_VIDEO]    = enum_value;
                } else if (strcmp(enum_name, "Game") == 0) {
                    output_data->has_content_type_enum_value[WP_CONTENT_TYPE_V1_TYPE_GAME] = true;
                    output_data->content_type_enum_values[WP_CONTENT_TYPE_V1_TYPE_GAME]    = enum_value;
                }
            }

            drmModeFreeProperty(property);
            return;
        }

        drmModeFreeProperty(property);
    }
}

static void drm_backend_set_output_content_type(Output *output, u32 content_type) {
    Drm_Backend_Data *data = drm_data;

    if (data == NULL || !data->session_active || data->drm_file_descriptor < 0 || output == NULL) return;

    Drm_Output_Data *output_data = output->backend_data;

    if (output_data == NULL || !output_data->has_content_type_property) return;

    u32 effective_type = content_type;

    if (effective_type > WP_CONTENT_TYPE_V1_TYPE_GAME || !output_data->has_content_type_enum_value[effective_type]) {
        effective_type = WP_CONTENT_TYPE_V1_TYPE_NONE;
    }

    if (!output_data->has_content_type_enum_value[effective_type]) return;

    if (output_data->has_applied_content_type && output_data->last_applied_content_type == effective_type) {
        return;
    }

    if (drmModeConnectorSetProperty(data->drm_file_descriptor,
                                    output_data->connector_id,
                                    output_data->content_type_property_id,
                                    output_data->content_type_enum_values[effective_type]) == 0) {
        output_data->last_applied_content_type = effective_type;
        output_data->has_applied_content_type  = true;
    }
}

static void drm_connector_format_description(int drm_file_descriptor, const drmModeConnector *connector, const char *connector_name, char *output, size_t output_capacity) {
    if (output == NULL || output_capacity == 0) return;

    char monitor_name[64] = { 0 };

    if (drm_file_descriptor >= 0 && connector != NULL) {
        for (int i = 0; i < connector->count_props; i++) {
            drmModePropertyRes *property = drmModeGetProperty(drm_file_descriptor, connector->props[i]);

            if (property == NULL) continue;

            bool is_edid = (strcmp(property->name, "EDID") == 0);
            drmModeFreeProperty(property);

            if (!is_edid) continue;

            drmModePropertyBlobRes *blob = drmModeGetPropertyBlob(drm_file_descriptor, (u32)connector->prop_values[i]);

            if (blob != NULL && blob->data != NULL && blob->length >= 128) {
                const u8 *edid_bytes = (const u8 *)blob->data;

                for (int descriptor_index = 0; descriptor_index < 4; descriptor_index++) {
                    const u8 *descriptor = edid_bytes + 54 + descriptor_index * 18;

                    if (descriptor[0] == 0 && descriptor[1] == 0 && descriptor[2] == 0 && descriptor[3] == 0xFC) {
                        int write_index = 0;

                        for (int byte_index = 5; byte_index < 18 && write_index < (int)sizeof(monitor_name) - 1; byte_index++) {
                            u8 value = descriptor[byte_index];

                            if (value == '\n' || value == '\r' || value == '\0') break;
                            if (value >= 0x20 && value <= 0x7E) {
                                monitor_name[write_index++] = (char)value;
                            }
                        }

                        while (write_index > 0 && monitor_name[write_index - 1] == ' ') {
                            write_index -= 1;
                        }

                        monitor_name[write_index] = '\0';
                        break;
                    }
                }
            }

            if (blob != NULL) {
                drmModeFreePropertyBlob(blob);
            }

            break;
        }
    }

    if (monitor_name[0] != '\0') {
        snprintf(output, output_capacity, "%s (%s)", monitor_name, connector_name);
    } else if (connector != NULL) {
        snprintf(output, output_capacity, "%s (DRM connector %u)", connector_name, connector->connector_id);
    } else {
        snprintf(output, output_capacity, "%s", connector_name);
    }
}

static u32 drm_query_plane_type(int drm_file_descriptor, u32 plane_identifier) {
    u32 plane_type                = 0xFFFFFFFFU;
    drmModeObjectProperties *properties = drmModeObjectGetProperties(drm_file_descriptor, plane_identifier, DRM_MODE_OBJECT_PLANE);

    if (properties == NULL) return plane_type;

    for (u32 i = 0; i < properties->count_props; i++) {
        drmModePropertyRes *property = drmModeGetProperty(drm_file_descriptor, properties->props[i]);

        if (property == NULL) continue;

        if (strcmp(property->name, "type") == 0) {
            plane_type = (u32)properties->prop_values[i];
            drmModeFreeProperty(property);
            break;
        }

        drmModeFreeProperty(property);
    }

    drmModeFreeObjectProperties(properties);
    return plane_type;
}

static bool drm_append_unique_object_identifier(u32 *objects, int *object_count, int maximum_objects, u32 object_identifier) {
    if (object_identifier == 0) return false;

    for (int i = 0; i < *object_count; i++) {
        if (objects[i] == object_identifier) return true;
    }

    if (*object_count >= maximum_objects) return false;

    objects[(*object_count)++] = object_identifier;
    return true;
}

static bool drm_setup_outputs(Drm_Backend_Data *data) {
    drmModeRes *resources = drmModeGetResources(data->drm_file_descriptor);

    if (resources == NULL) {
        fprintf(stderr, "Error: drmModeGetResources failed\n");
        return false;
    }

    PFNEGLCREATEPLATFORMWINDOWSURFACEEXTPROC create_platform_window_surface = NULL;
    drm_load_extension_symbol("eglCreatePlatformWindowSurfaceEXT", &create_platform_window_surface);

    u32 used_crtc_mask = 0;

    for (int i = 0; i < resources->count_connectors; i++) {
        drmModeConnector *connector = drmModeGetConnector(data->drm_file_descriptor, resources->connectors[i]);

        if (connector == NULL) continue;

        if (connector->connection != DRM_MODE_CONNECTED) {
            drmModeFreeConnector(connector);
            continue;
        }

        char connector_name[64];
        snprintf(connector_name, sizeof(connector_name), "%s-%u",
                 drm_connector_type_name(connector->connector_type),
                 connector->connector_type_id);

        if (drm_connector_is_non_desktop(data->drm_file_descriptor, connector)) {
            if (data->leasable_connector_count < MAXIMUM_DRM_LEASE_CONNECTORS) {
                Drm_Leasable_Connector *entry = &data->leasable_connectors[data->leasable_connector_count++];
                entry->connector_identifier   = connector->connector_id;
                snprintf(entry->name, sizeof(entry->name), "%s", connector_name);
                drm_connector_format_description(data->drm_file_descriptor, connector, connector_name, entry->description, sizeof(entry->description));
            }

            drmModeFreeConnector(connector);
            continue;
        }

        if (data->output_count >= 16 || connector->count_modes <= 0) {
            drmModeFreeConnector(connector);
            continue;
        }

        drmModeModeInfo chosen_mode = connector->modes[0];

        for (int mode_index = 0; mode_index < connector->count_modes; mode_index++) {
            if (connector->modes[mode_index].type & DRM_MODE_TYPE_PREFERRED) {
                chosen_mode = connector->modes[mode_index];
                break;
            }
        }

        u32 chosen_crtc_id = 0;

        if (connector->encoder_id != 0) {
            drmModeEncoder *encoder = drmModeGetEncoder(data->drm_file_descriptor, connector->encoder_id);

            if (encoder != NULL) {
                for (int crtc_index = 0; crtc_index < resources->count_crtcs; crtc_index++) {
                    if (resources->crtcs[crtc_index] == encoder->crtc_id && !(used_crtc_mask & (1U << crtc_index))) {
                        chosen_crtc_id  = encoder->crtc_id;
                        used_crtc_mask |= (1U << crtc_index);
                        break;
                    }
                }

                drmModeFreeEncoder(encoder);
            }
        }

        if (chosen_crtc_id == 0) {
            for (int encoder_index = 0; encoder_index < connector->count_encoders && chosen_crtc_id == 0; encoder_index++) {
                drmModeEncoder *encoder = drmModeGetEncoder(data->drm_file_descriptor, connector->encoders[encoder_index]);

                if (encoder == NULL) continue;

                for (int crtc_index = 0; crtc_index < resources->count_crtcs; crtc_index++) {
                    if ((encoder->possible_crtcs & (1U << crtc_index)) && !(used_crtc_mask & (1U << crtc_index))) {
                        chosen_crtc_id  = resources->crtcs[crtc_index];
                        used_crtc_mask |= (1U << crtc_index);
                        break;
                    }
                }

                drmModeFreeEncoder(encoder);
            }
        }

        if (chosen_crtc_id == 0) {
            drmModeFreeConnector(connector);
            continue;
        }

        struct gbm_surface *gbm_surface = gbm_surface_create(data->gbm_device, chosen_mode.hdisplay, chosen_mode.vdisplay,
                                                             data->gbm_format, GBM_BO_USE_SCANOUT | GBM_BO_USE_RENDERING);

        if (gbm_surface == NULL) {
            drmModeFreeConnector(connector);
            continue;
        }

        EGLSurface egl_surface = EGL_NO_SURFACE;

        if (create_platform_window_surface != NULL) {
            egl_surface = create_platform_window_surface(data->egl_display, data->egl_config, gbm_surface, NULL);
        }

        if (egl_surface == EGL_NO_SURFACE) {
            egl_surface = eglCreateWindowSurface(data->egl_display, data->egl_config, (EGLNativeWindowType)gbm_surface, NULL);
        }

        if (egl_surface == EGL_NO_SURFACE) {
            gbm_surface_destroy(gbm_surface);
            drmModeFreeConnector(connector);
            continue;
        }

        Drm_Output_Data *output_data = memory_allocate(default_allocator, sizeof(Drm_Output_Data));
        output_data->connector_id    = connector->connector_id;
        output_data->crtc_id         = chosen_crtc_id;
        output_data->mode            = chosen_mode;
        output_data->saved_crtc      = drmModeGetCrtc(data->drm_file_descriptor, chosen_crtc_id);
        output_data->gbm_surface     = gbm_surface;
        output_data->egl_surface     = egl_surface;
        output_data->needs_modeset   = true;

        drm_output_discover_content_type_property(data->drm_file_descriptor, connector, output_data);

        char name_buffer[64];
        snprintf(name_buffer, sizeof(name_buffer), "DRM-%u", connector->connector_id);

        int refresh_millihertz = (int)chosen_mode.vrefresh * 1000;
        float32 initial_scale  = (settings.output_scale > 0.0f) ? settings.output_scale : 1.0f;
        output_data->output    = backend_register_output(name_buffer, chosen_mode.hdisplay, chosen_mode.vdisplay, refresh_millihertz, initial_scale, output_data);

        data->outputs[data->output_count++] = output_data;
        drmModeFreeConnector(connector);
    }

    drmModeFreeResources(resources);
    data->used_crtc_mask = used_crtc_mask;

    if (data->output_count == 0) {
        fprintf(stderr, "Error: no connected DRM outputs found\n");
        return false;
    }

    if (!eglMakeCurrent(data->egl_display, data->outputs[0]->egl_surface, data->outputs[0]->egl_surface, data->egl_context)) {
        fprintf(stderr, "Error: DRM backend failed to make EGLContext current\n");
        return false;
    }

    return true;
}

static bool drm_backend_initialize(struct wl_event_loop *event_loop) {
    Drm_Backend_Data *data    = memory_allocate(default_allocator, sizeof(Drm_Backend_Data));
    data->event_loop          = event_loop;
    data->drm_file_descriptor = -1;
    data->drm_seat_device_id  = -1;
    data->egl_display         = EGL_NO_DISPLAY;
    data->egl_context         = EGL_NO_CONTEXT;
    backend_state->backend_data = data;

    data->seat = libseat_open_seat(&drm_seat_listener, data);

    if (data->seat == NULL) {
        fprintf(stderr, "Error: libseat_open_seat failed: %s\n", strerror(errno));
        return false;
    }

    while (!data->session_active) {
        if (libseat_dispatch(data->seat, -1) < 0) {
            fprintf(stderr, "Error: failed waiting for seat activation\n");
            return false;
        }
    }

    data->seat_event_source = wl_event_loop_add_fd(event_loop, libseat_get_fd(data->seat), WL_EVENT_READABLE, drm_seat_event_handler, data);

    if (!platform_find_primary_drm_device_path(data->drm_device_path, (int)sizeof(data->drm_device_path))) {
        fprintf(stderr, "Error: failed to find DRM GPU device\n");
        return false;
    }

    data->drm_seat_device_id = libseat_open_device(data->seat, data->drm_device_path, &data->drm_file_descriptor);

    if (data->drm_seat_device_id < 0 || data->drm_file_descriptor < 0) {
        fprintf(stderr, "Error: failed to open DRM device '%s' via libseat: %s\n", data->drm_device_path, strerror(errno));
        return false;
    }

    uint64_t modifiers_capability = 0;

    if (drmGetCap(data->drm_file_descriptor, DRM_CAP_ADDFB2_MODIFIERS, &modifiers_capability) == 0 && modifiers_capability != 0) {
        data->supports_addfb2_modifiers = true;
    }

#ifdef DRM_CAP_ASYNC_PAGE_FLIP
    uint64_t async_flip_capability = 0;

    if (drmGetCap(data->drm_file_descriptor, DRM_CAP_ASYNC_PAGE_FLIP, &async_flip_capability) == 0 && async_flip_capability != 0) {
        data->supports_async_page_flip = true;
    }
#endif

    drmSetClientCap(data->drm_file_descriptor, DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1);

    data->gbm_device = gbm_create_device(data->drm_file_descriptor);

    if (data->gbm_device == NULL) {
        fprintf(stderr, "Error: gbm_create_device failed\n");
        return false;
    }

    if (!drm_initialize_egl(data)) {
        return false;
    }

    if (!drm_setup_outputs(data)) {
        return false;
    }

    data->drm_event_source = wl_event_loop_add_fd(event_loop, data->drm_file_descriptor, WL_EVENT_READABLE, drm_event_handler, data);

    if (!drm_input_initialize(data)) {
        return false;
    }

    data->libinput_event_source = wl_event_loop_add_fd(event_loop, libinput_get_fd(data->libinput), WL_EVENT_READABLE, drm_libinput_event_handler, data);

    for (int i = 0; i < data->output_count; i++) {
        drm_backend_schedule_output_frame(data->outputs[i]->output);
    }

    return true;
}

static void drm_backend_shutdown(void) {
    Drm_Backend_Data *data = drm_data;

    if (data == NULL) return;

    if (data->idle_repaint_source != NULL) wl_event_source_remove(data->idle_repaint_source);
    if (data->libinput_event_source != NULL) wl_event_source_remove(data->libinput_event_source);
    if (data->drm_event_source != NULL) wl_event_source_remove(data->drm_event_source);
    if (data->seat_event_source != NULL) wl_event_source_remove(data->seat_event_source);

    wayland_drm_lease_revoke_all_leases();
    drm_input_shutdown(data);

    for (int i = 0; i < data->output_count; i++) {
        Drm_Output_Data *output_data = data->outputs[i];

        if (data->drm_file_descriptor >= 0 && output_data->has_content_type_property &&
            output_data->has_content_type_enum_value[WP_CONTENT_TYPE_V1_TYPE_NONE]) {
            drmModeConnectorSetProperty(data->drm_file_descriptor,
                                        output_data->connector_id,
                                        output_data->content_type_property_id,
                                        output_data->content_type_enum_values[WP_CONTENT_TYPE_V1_TYPE_NONE]);
        }

        if (output_data->saved_crtc != NULL && data->drm_file_descriptor >= 0) {
            drmModeSetCrtc(data->drm_file_descriptor, output_data->saved_crtc->crtc_id,
                           output_data->saved_crtc->buffer_id,
                           output_data->saved_crtc->x, output_data->saved_crtc->y,
                           &output_data->connector_id, 1, &output_data->saved_crtc->mode);
            drmModeFreeCrtc(output_data->saved_crtc);
        }

        if (output_data->next_buffer_object != NULL) gbm_surface_release_buffer(output_data->gbm_surface, output_data->next_buffer_object);
        if (output_data->current_buffer_object != NULL) gbm_surface_release_buffer(output_data->gbm_surface, output_data->current_buffer_object);
        if (output_data->egl_surface != EGL_NO_SURFACE && data->egl_display != EGL_NO_DISPLAY) eglDestroySurface(data->egl_display, output_data->egl_surface);
        if (output_data->gbm_surface != NULL) gbm_surface_destroy(output_data->gbm_surface);

        memory_free(default_allocator, output_data);
    }

    if (data->egl_display != EGL_NO_DISPLAY) {
        eglMakeCurrent(data->egl_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (data->egl_context != EGL_NO_CONTEXT) eglDestroyContext(data->egl_display, data->egl_context);
        eglTerminate(data->egl_display);
    }

    if (data->gbm_device != NULL) gbm_device_destroy(data->gbm_device);

    if (data->drm_seat_device_id >= 0 && data->seat != NULL) {
        libseat_close_device(data->seat, data->drm_seat_device_id);
    }

    if (data->drm_file_descriptor >= 0) close(data->drm_file_descriptor);
    if (data->seat != NULL) libseat_close_seat(data->seat);

    memory_free(default_allocator, data);
    backend_state->backend_data = NULL;
}

static void *drm_backend_get_egl_display(void) {
    return (drm_data != NULL) ? drm_data->egl_display : NULL;
}

static void *drm_backend_get_egl_context(void) {
    return (drm_data != NULL) ? drm_data->egl_context : NULL;
}

static const char *drm_backend_get_drm_device_path(void) {
    return (drm_data != NULL && drm_data->drm_device_path[0] != '\0') ? drm_data->drm_device_path : NULL;
}

static bool drm_backend_begin_output_frame(Output *output) {
    Drm_Backend_Data *data = drm_data;

    if (data == NULL || !data->session_active || output == NULL) return false;

    Drm_Output_Data *output_data = output->backend_data;

    if (output_data == NULL || output_data->page_flip_pending) return false;

    return eglMakeCurrent(data->egl_display, output_data->egl_surface, output_data->egl_surface, data->egl_context) == EGL_TRUE;
}

static bool drm_backend_end_output_frame(Output *output) {
    Drm_Backend_Data *data = drm_data;

    if (data == NULL || !data->session_active || output == NULL) return false;

    Drm_Output_Data *output_data = output->backend_data;

    if (!eglSwapBuffers(data->egl_display, output_data->egl_surface)) {
        return false;
    }

    struct gbm_bo *front_buffer_object = gbm_surface_lock_front_buffer(output_data->gbm_surface);

    if (front_buffer_object == NULL) {
        return false;
    }

    u32 framebuffer_id = drm_framebuffer_from_gbm_buffer_object(data, front_buffer_object);

    if (framebuffer_id == 0) {
        gbm_surface_release_buffer(output_data->gbm_surface, front_buffer_object);
        return false;
    }

    if (output_data->needs_modeset) {
        int result = drmModeSetCrtc(data->drm_file_descriptor, output_data->crtc_id, framebuffer_id, 0, 0,
                                    &output_data->connector_id, 1, &output_data->mode);

        if (result != 0) {
            fprintf(stderr, "Error: drmModeSetCrtc failed: %s\n", strerror(errno));
            gbm_surface_release_buffer(output_data->gbm_surface, front_buffer_object);
            return false;
        }

        if (output_data->current_buffer_object != NULL) {
            gbm_surface_release_buffer(output_data->gbm_surface, output_data->current_buffer_object);
        }

        output_data->current_buffer_object = front_buffer_object;
        output_data->needs_modeset         = false;

        u32 refresh_nanoseconds = (output->refresh_millihertz > 0) ? (u32)(1000000000000ULL / (u64)output->refresh_millihertz) : 0;
        wayland_presentation_finish_output_frame(output, platform_get_time_nanoseconds(), refresh_nanoseconds, 0, WP_PRESENTATION_FEEDBACK_KIND_VSYNC);
        return true;
    }

    bool used_async_flip = false;
    int flip_result      = -1;

#ifdef DRM_MODE_PAGE_FLIP_ASYNC
    if (data->supports_async_page_flip && output->allow_tearing) {
        flip_result = drmModePageFlip(data->drm_file_descriptor, output_data->crtc_id, framebuffer_id,
                                      DRM_MODE_PAGE_FLIP_EVENT | DRM_MODE_PAGE_FLIP_ASYNC, output_data);

        if (flip_result == 0) {
            used_async_flip = true;
        }
    }
#endif

    if (flip_result != 0) {
        flip_result = drmModePageFlip(data->drm_file_descriptor, output_data->crtc_id, framebuffer_id,
                                      DRM_MODE_PAGE_FLIP_EVENT, output_data);
    }

    if (flip_result != 0) {
        fprintf(stderr, "Error: drmModePageFlip failed: %s\n", strerror(errno));
        gbm_surface_release_buffer(output_data->gbm_surface, front_buffer_object);
        return false;
    }

    output_data->next_buffer_object = front_buffer_object;
    output_data->page_flip_pending  = true;
    output_data->page_flip_is_async = used_async_flip;

    return true;
}

static bool drm_backend_switch_virtual_terminal(int terminal_number) {
    Drm_Backend_Data *data = drm_data;

    if (data == NULL || data->seat == NULL) return false;

    return libseat_switch_session(data->seat, terminal_number) == 0;
}

static int drm_backend_open_lease_read_only_file_descriptor(void) {
    Drm_Backend_Data *data = drm_data;

    if (data == NULL || data->drm_device_path[0] == '\0') return -1;

    int file_descriptor = open(data->drm_device_path, O_RDONLY | O_CLOEXEC);

    if (file_descriptor < 0) return -1;

    if (drmIsMaster(file_descriptor)) {
        drmDropMaster(file_descriptor);
    }

    return file_descriptor;
}

static void drm_backend_enumerate_lease_connectors(void) {
    Drm_Backend_Data *data = drm_data;

    if (data == NULL) return;

    for (int i = 0; i < data->leasable_connector_count; i++) {
        const Drm_Leasable_Connector *entry = &data->leasable_connectors[i];
        wayland_drm_lease_add_connector(entry->connector_identifier, entry->name, entry->description);
    }
}

static bool drm_backend_create_lease(const u32 *connector_identifiers, int connector_count, int *output_lease_file_descriptor, u32 *output_lessee_identifier) {
    Drm_Backend_Data *data = drm_data;

    if (data == NULL || !data->session_active || data->drm_file_descriptor < 0) return false;
    if (connector_identifiers == NULL || connector_count <= 0 || output_lease_file_descriptor == NULL || output_lessee_identifier == NULL) return false;

    int active_slot = -1;

    for (int i = 0; i < MAXIMUM_DRM_ACTIVE_LEASES; i++) {
        if (!data->active_leases[i].active) {
            active_slot = i;
            break;
        }
    }

    if (active_slot < 0) return false;

    drmModeRes *resources = drmModeGetResources(data->drm_file_descriptor);

    if (resources == NULL) return false;

    drmModePlaneRes *plane_resources = drmModeGetPlaneResources(data->drm_file_descriptor);
    u32 object_identifiers[MAXIMUM_DRM_LEASE_CONNECTORS * 4];
    int object_count                 = 0;
    u32 allocated_crtc_mask          = 0;
    u32 unavailable_crtc_mask        = data->used_crtc_mask | data->leased_crtc_mask;
    u32 used_plane_identifiers[MAXIMUM_DRM_LEASE_CONNECTORS * 2];
    int used_plane_count             = 0;
    bool succeeded                   = true;

    for (int i = 0; i < connector_count && succeeded; i++) {
        u32 connector_identifier    = connector_identifiers[i];
        drmModeConnector *connector = drmModeGetConnector(data->drm_file_descriptor, connector_identifier);

        if (connector == NULL || connector->connection != DRM_MODE_CONNECTED) {
            if (connector != NULL) drmModeFreeConnector(connector);
            succeeded = false;
            break;
        }

        if (!drm_append_unique_object_identifier(object_identifiers, &object_count, (int)(sizeof(object_identifiers) / sizeof(object_identifiers[0])), connector_identifier)) {
            drmModeFreeConnector(connector);
            succeeded = false;
            break;
        }

        int chosen_crtc_index   = -1;
        u32 chosen_crtc_id      = 0;

        for (int encoder_index = 0; encoder_index < connector->count_encoders && chosen_crtc_id == 0; encoder_index++) {
            drmModeEncoder *encoder = drmModeGetEncoder(data->drm_file_descriptor, connector->encoders[encoder_index]);

            if (encoder == NULL) continue;

            for (int crtc_index = 0; crtc_index < resources->count_crtcs && crtc_index < 32; crtc_index++) {
                u32 crtc_bit = (1U << crtc_index);

                if ((encoder->possible_crtcs & crtc_bit) != 0 && (unavailable_crtc_mask & crtc_bit) == 0 && (allocated_crtc_mask & crtc_bit) == 0) {
                    chosen_crtc_index = crtc_index;
                    chosen_crtc_id    = resources->crtcs[crtc_index];
                    break;
                }
            }

            drmModeFreeEncoder(encoder);
        }

        drmModeFreeConnector(connector);

        if (chosen_crtc_id == 0) {
            succeeded = false;
            break;
        }

        allocated_crtc_mask |= (1U << chosen_crtc_index);

        if (!drm_append_unique_object_identifier(object_identifiers, &object_count, (int)(sizeof(object_identifiers) / sizeof(object_identifiers[0])), chosen_crtc_id)) {
            succeeded = false;
            break;
        }

        u32 primary_plane_id = 0;
        u32 cursor_plane_id  = 0;

        if (plane_resources != NULL) {
            u32 crtc_bit = (1U << chosen_crtc_index);

            for (u32 plane_index = 0; plane_index < plane_resources->count_planes; plane_index++) {
                u32 plane_id      = plane_resources->planes[plane_index];
                bool already_used = false;

                for (int used_index = 0; used_index < used_plane_count; used_index++) {
                    if (used_plane_identifiers[used_index] == plane_id) {
                        already_used = true;
                        break;
                    }
                }

                if (already_used) continue;

                drmModePlane *plane = drmModeGetPlane(data->drm_file_descriptor, plane_id);

                if (plane == NULL) continue;

                bool compatible = ((plane->possible_crtcs & crtc_bit) != 0);
                drmModeFreePlane(plane);

                if (!compatible) continue;

                u32 plane_type = drm_query_plane_type(data->drm_file_descriptor, plane_id);

                if (plane_type == DRM_PLANE_TYPE_PRIMARY && primary_plane_id == 0) {
                    primary_plane_id = plane_id;
                } else if (plane_type == DRM_PLANE_TYPE_CURSOR && cursor_plane_id == 0) {
                    cursor_plane_id = plane_id;
                }
            }
        }

        if (primary_plane_id != 0) {
            drm_append_unique_object_identifier(object_identifiers, &object_count, (int)(sizeof(object_identifiers) / sizeof(object_identifiers[0])), primary_plane_id);

            if (used_plane_count < (int)(sizeof(used_plane_identifiers) / sizeof(used_plane_identifiers[0]))) {
                used_plane_identifiers[used_plane_count++] = primary_plane_id;
            }
        }

        if (cursor_plane_id != 0) {
            drm_append_unique_object_identifier(object_identifiers, &object_count, (int)(sizeof(object_identifiers) / sizeof(object_identifiers[0])), cursor_plane_id);

            if (used_plane_count < (int)(sizeof(used_plane_identifiers) / sizeof(used_plane_identifiers[0]))) {
                used_plane_identifiers[used_plane_count++] = cursor_plane_id;
            }
        }
    }

    if (plane_resources != NULL) drmModeFreePlaneResources(plane_resources);
    drmModeFreeResources(resources);

    if (!succeeded || object_count <= 0) return false;

    u32 lessee_identifier     = 0;
    int lease_file_descriptor = drmModeCreateLease(data->drm_file_descriptor, object_identifiers, object_count, O_CLOEXEC, &lessee_identifier);

    if (lease_file_descriptor < 0) {
        return false;
    }

    data->active_leases[active_slot] = (Drm_Active_Lease) {
        .active            = true,
        .lessee_identifier = lessee_identifier,
        .crtc_mask         = allocated_crtc_mask,
    };
    data->leased_crtc_mask |= allocated_crtc_mask;

    *output_lease_file_descriptor = lease_file_descriptor;
    *output_lessee_identifier     = lessee_identifier;
    return true;
}

static void drm_backend_revoke_lease(u32 lessee_identifier) {
    Drm_Backend_Data *data = drm_data;

    if (data == NULL) return;

    if (data->drm_file_descriptor >= 0 && lessee_identifier != 0) {
        drmModeRevokeLease(data->drm_file_descriptor, lessee_identifier);
    }

    for (int i = 0; i < MAXIMUM_DRM_ACTIVE_LEASES; i++) {
        if (data->active_leases[i].active && data->active_leases[i].lessee_identifier == lessee_identifier) {
            data->leased_crtc_mask      &= ~data->active_leases[i].crtc_mask;
            data->active_leases[i].active = false;
            data->active_leases[i].lessee_identifier = 0;
            data->active_leases[i].crtc_mask         = 0;
            break;
        }
    }
}

static const Display_Backend drm_kms_backend = {
    .name                                      = "drm",
    .label                                     = "DRM/KMS (libseat + GBM)",
    .default_modifier_is_alt                   = false,
    .defers_presentation_completion            = true,
    .initialize                                = drm_backend_initialize,
    .shutdown                                  = drm_backend_shutdown,
    .get_egl_display                           = drm_backend_get_egl_display,
    .get_egl_context                           = drm_backend_get_egl_context,
    .get_drm_device_path                       = drm_backend_get_drm_device_path,
    .begin_output_frame                        = drm_backend_begin_output_frame,
    .end_output_frame                          = drm_backend_end_output_frame,
    .schedule_output_frame                     = drm_backend_schedule_output_frame,
    .switch_virtual_terminal                   = drm_backend_switch_virtual_terminal,
    .open_drm_lease_read_only_file_descriptor  = drm_backend_open_lease_read_only_file_descriptor,
    .create_drm_lease                          = drm_backend_create_lease,
    .revoke_drm_lease                          = drm_backend_revoke_lease,
    .enumerate_drm_lease_connectors            = drm_backend_enumerate_lease_connectors,
    .set_output_content_type                   = drm_backend_set_output_content_type,
};
