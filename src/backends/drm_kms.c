#include <gbm.h>
#include <libinput.h>
#include <libseat.h>
#if defined(WINDOW_MANAGER_ENABLE_UDEV)
#include <libudev.h>
#endif
#include <xf86drm.h>
#include <xf86drmMode.h>

#define MAXIMUM_OPEN_INPUT_DEVICES 128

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
    struct wl_event_source *drm_event_source;

    struct gbm_device *gbm_device;
    u32 gbm_format;
    EGLDisplay egl_display;
    EGLConfig egl_config;
    EGLContext egl_context;

    struct libinput *libinput;
    struct wl_event_source *libinput_event_source;
    Seat_Input_Device open_devices[MAXIMUM_OPEN_INPUT_DEVICES];

    struct wl_event_source *idle_repaint_source;
    Drm_Output_Data *outputs[16];
    int output_count;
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

    bool has_hardware_timestamp = (seconds != 0 || microseconds != 0);
    u64 timestamp_nanoseconds   = has_hardware_timestamp
        ? ((u64)seconds * 1000000000ULL + (u64)microseconds * 1000ULL)
        : platform_get_time_nanoseconds();
    u32 refresh_nanoseconds     = (output_data->output->refresh_millihertz > 0)
        ? (u32)(1000000000000ULL / (u64)output_data->output->refresh_millihertz)
        : 0;
    u32 presentation_flags      = WP_PRESENTATION_FEEDBACK_KIND_VSYNC |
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

                if (event_type == LIBINPUT_EVENT_DEVICE_ADDED &&
                    libinput_device_has_capability(device, LIBINPUT_DEVICE_CAP_TOUCH)) {
                    wayland_seat_set_touch_capability(true);
                }

                break;
            }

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

    for (int i = 0; i < data->output_count; i++) {
        data->outputs[i]->needs_modeset = true;
        drm_backend_schedule_output_frame(data->outputs[i]->output);
    }
}

static void drm_seat_disable_callback(struct libseat *seat, void *user_data) {
    Drm_Backend_Data *data = user_data;
    data->session_active   = false;

    lock_screen_cancel_key_repeat();
    launcher_cancel_key_repeat();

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

static bool drm_setup_outputs(Drm_Backend_Data *data) {
    drmModeRes *resources = drmModeGetResources(data->drm_file_descriptor);

    if (resources == NULL) {
        fprintf(stderr, "Error: drmModeGetResources failed\n");
        return false;
    }

    PFNEGLCREATEPLATFORMWINDOWSURFACEEXTPROC create_platform_window_surface = NULL;
    drm_load_extension_symbol("eglCreatePlatformWindowSurfaceEXT", &create_platform_window_surface);

    u32 used_crtc_mask = 0;

    for (int i = 0; i < resources->count_connectors && data->output_count < 16; i++) {
        drmModeConnector *connector = drmModeGetConnector(data->drm_file_descriptor, resources->connectors[i]);

        if (connector == NULL) continue;

        if (connector->connection != DRM_MODE_CONNECTED || connector->count_modes <= 0) {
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

        char name_buffer[64];
        snprintf(name_buffer, sizeof(name_buffer), "DRM-%u", connector->connector_id);

        int refresh_millihertz = (int)chosen_mode.vrefresh * 1000;
        output_data->output    = backend_register_output(name_buffer, chosen_mode.hdisplay, chosen_mode.vdisplay, refresh_millihertz, 1.0f, output_data);

        data->outputs[data->output_count++] = output_data;
        drmModeFreeConnector(connector);
    }

    drmModeFreeResources(resources);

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

    drm_input_shutdown(data);

    for (int i = 0; i < data->output_count; i++) {
        Drm_Output_Data *output_data = data->outputs[i];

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

    int flip_result = drmModePageFlip(data->drm_file_descriptor, output_data->crtc_id, framebuffer_id,
                                      DRM_MODE_PAGE_FLIP_EVENT, output_data);

    if (flip_result != 0) {
        fprintf(stderr, "Error: drmModePageFlip failed: %s\n", strerror(errno));
        gbm_surface_release_buffer(output_data->gbm_surface, front_buffer_object);
        return false;
    }

    output_data->next_buffer_object = front_buffer_object;
    output_data->page_flip_pending  = true;

    return true;
}

static bool drm_backend_switch_virtual_terminal(int terminal_number) {
    Drm_Backend_Data *data = drm_data;

    if (data == NULL || data->seat == NULL) return false;

    return libseat_switch_session(data->seat, terminal_number) == 0;
}

static const Display_Backend drm_kms_backend = {
    .name                           = "drm",
    .label                          = "DRM/KMS (libseat + GBM)",
    .default_modifier_is_alt        = false,
    .defers_presentation_completion = true,
    .initialize                     = drm_backend_initialize,
    .shutdown                = drm_backend_shutdown,
    .get_egl_display         = drm_backend_get_egl_display,
    .get_egl_context         = drm_backend_get_egl_context,
    .get_drm_device_path     = drm_backend_get_drm_device_path,
    .begin_output_frame      = drm_backend_begin_output_frame,
    .end_output_frame        = drm_backend_end_output_frame,
    .schedule_output_frame   = drm_backend_schedule_output_frame,
    .switch_virtual_terminal = drm_backend_switch_virtual_terminal,
};
