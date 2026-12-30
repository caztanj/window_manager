typedef struct nested_wayland_host Nested_Wayland_Host;

typedef struct nested_tablet_tool_frame {
    u32 time_milliseconds;
    bool has_proximity_change;
    bool proximity_in;
    bool has_tip_change;
    bool tip_down;
    bool has_position;
    float64 global_x;
    float64 global_y;
    bool has_pressure;
    u32 pressure_value;
    bool has_distance;
    u32 distance_value;
    bool has_tilt;
    float64 tilt_x;
    float64 tilt_y;
    bool has_rotation;
    float64 rotation_degrees;
    bool has_slider;
    s32 slider_value;
    bool has_wheel;
    float64 wheel_degrees;
    s32 wheel_clicks;
    bool has_button;
    u32 button_code;
    bool button_pressed;
} Nested_Tablet_Tool_Frame;

typedef struct nested_tablet_pad_group_info {
    u32 mode_count;
    u32 buttons[MAXIMUM_TABLET_PAD_BUTTONS];
    int button_count;
    u32 rings[MAXIMUM_TABLET_PAD_CONTROLS];
    int ring_count;
    u32 strips[MAXIMUM_TABLET_PAD_CONTROLS];
    int strip_count;
    u32 dials[MAXIMUM_TABLET_PAD_CONTROLS];
    int dial_count;
} Nested_Tablet_Pad_Group_Info;

typedef struct nested_tablet_pad_info {
    char path[256];
    u32 button_count;
    u32 ring_count;
    u32 strip_count;
    u32 dial_count;
    Nested_Tablet_Pad_Group_Info groups[MAXIMUM_TABLET_PAD_GROUPS];
    int group_count;
} Nested_Tablet_Pad_Info;

typedef struct nested_wayland_host_callbacks {
    void *user_data;
    void (*on_resize)(void *user_data, int physical_width, int physical_height, float scale);
    void (*on_close)(void *user_data);
    void (*on_key)(void *user_data, u32 time_milliseconds, u32 evdev_keycode, bool pressed);
    void (*on_keyboard_leave)(void *user_data);
    void (*on_modifiers)(void *user_data, u32 depressed, u32 latched, u32 locked, u32 group);
    void (*on_pointer_motion)(void *user_data, u32 time_milliseconds, float64 x, float64 y);
    void (*on_pointer_button)(void *user_data, u32 time_milliseconds, u32 button_code, bool pressed);
    void (*on_pointer_axis)(void *user_data, u32 time_milliseconds, bool horizontal, float64 delta_value);
    void (*on_frame_ready)(void *user_data);
    void (*on_tablet_added)(void *user_data, void *host_tablet, const char *name, u32 vendor_identifier, u32 product_identifier, bool has_vendor_product_identifier, u32 bus_type, bool has_bus_type, const char *const *paths, int path_count);
    void (*on_tablet_removed)(void *user_data, void *host_tablet);
    void (*on_tablet_tool_added)(void *user_data, void *host_tool, u32 tool_type, u64 hardware_serial, bool has_hardware_serial, u64 hardware_identifier_wacom, bool has_hardware_identifier_wacom, u32 capability_mask);
    void (*on_tablet_tool_removed)(void *user_data, void *host_tool);
    void (*on_tablet_tool_frame)(void *user_data, void *host_tablet, void *host_tool, const Nested_Tablet_Tool_Frame *frame);
    void (*on_tablet_pad_added)(void *user_data, void *host_pad, const Nested_Tablet_Pad_Info *info);
    void (*on_tablet_pad_removed)(void *user_data, void *host_pad);
    void (*on_tablet_pad_button)(void *user_data, void *host_pad, u32 time_milliseconds, u32 button_index, bool pressed);
    void (*on_tablet_pad_mode_switch)(void *user_data, void *host_pad, u32 time_milliseconds, u32 group_index, u32 mode);
    void (*on_tablet_pad_ring)(void *user_data, void *host_pad, u32 time_milliseconds, u32 ring_index, bool has_angle, float64 angle_degrees, bool is_stop, bool is_finger_source);
    void (*on_tablet_pad_strip)(void *user_data, void *host_pad, u32 time_milliseconds, u32 strip_index, bool has_position, u32 position_value, bool is_stop, bool is_finger_source);
    void (*on_tablet_pad_dial)(void *user_data, void *host_pad, u32 time_milliseconds, u32 dial_index, s32 delta_value120);
} Nested_Wayland_Host_Callbacks;

Nested_Wayland_Host *nested_wayland_host_create(const char *window_title, int width, int height, float override_scale, Nested_Wayland_Host_Callbacks callbacks);
void nested_wayland_host_destroy(Nested_Wayland_Host *host);
int nested_wayland_host_get_file_descriptor(Nested_Wayland_Host *host);
void *nested_wayland_host_get_egl_display(Nested_Wayland_Host *host);
void *nested_wayland_host_get_egl_context(Nested_Wayland_Host *host);
int nested_wayland_host_get_width(Nested_Wayland_Host *host);
int nested_wayland_host_get_height(Nested_Wayland_Host *host);
int nested_wayland_host_get_physical_width(Nested_Wayland_Host *host);
int nested_wayland_host_get_physical_height(Nested_Wayland_Host *host);
float nested_wayland_host_get_scale(Nested_Wayland_Host *host);
bool nested_wayland_host_dispatch(Nested_Wayland_Host *host);
bool nested_wayland_host_begin_frame(Nested_Wayland_Host *host);
bool nested_wayland_host_end_frame(Nested_Wayland_Host *host);
void nested_wayland_host_flush(Nested_Wayland_Host *host);

typedef struct nested_backend_data {
    Nested_Wayland_Host *host;
    Output *output;
    struct wl_event_loop *event_loop;
    struct wl_event_source *host_event_source;
    struct wl_event_source *idle_repaint_source;
} Nested_Backend_Data;

#define nested_data ((Nested_Backend_Data *)backend_state->backend_data)

static void nested_idle_repaint_callback(void *user_data) {
    Nested_Backend_Data *data = user_data;
    data->idle_repaint_source = NULL;

    if (data->output != NULL && data->output->needs_repaint && !data->output->frame_pending) {
        data->output->frame_pending = true;
        window_manager_handle_output_frame(data->output);
    }
}

static void nested_backend_schedule_output_frame(Output *output) {
    Nested_Backend_Data *data = nested_data;

    if (data == NULL || output == NULL) return;

    output->needs_repaint = true;

    if (!output->frame_pending && data->idle_repaint_source == NULL && data->event_loop != NULL) {
        data->idle_repaint_source = wl_event_loop_add_idle(data->event_loop, nested_idle_repaint_callback, data);
    }
}

static void nested_on_resize(void *user_data, int physical_width, int physical_height, float scale) {
    Nested_Backend_Data *data = user_data;
    window_manager_handle_output_geometry_changed(data->output, physical_width, physical_height, scale);
}

static void nested_on_close(void *user_data) {
    UNUSED(user_data);
    quit = true;
}

static void nested_on_key(void *user_data, u32 time_milliseconds, u32 evdev_keycode, bool pressed) {
    UNUSED(user_data);
    window_manager_handle_key_event(time_milliseconds, evdev_keycode, pressed);
}

static void nested_on_keyboard_leave(void *user_data) {
    UNUSED(user_data);
    lock_screen_cancel_key_repeat();
    launcher_cancel_key_repeat();
}

static void nested_on_modifiers(void *user_data, u32 depressed, u32 latched, u32 locked, u32 group) {
    UNUSED(user_data);
    window_manager_handle_host_modifiers(depressed, latched, locked, group);
}

static void nested_on_pointer_motion(void *user_data, u32 time_milliseconds, float64 x, float64 y) {
    Nested_Backend_Data *data = user_data;
    float64 mapped_x          = x;
    float64 mapped_y          = y;

    if (data != NULL && data->output != NULL && data->host != NULL) {
        int host_width  = MAX(1, nested_wayland_host_get_width(data->host));
        int host_height = MAX(1, nested_wayland_host_get_height(data->host));
        mapped_x        = x * ((float64)data->output->width / (float64)host_width);
        mapped_y        = y * ((float64)data->output->height / (float64)host_height);
    }

    window_manager_handle_pointer_motion_absolute(time_milliseconds, mapped_x, mapped_y);
}

static void nested_on_pointer_button(void *user_data, u32 time_milliseconds, u32 button_code, bool pressed) {
    UNUSED(user_data);
    window_manager_handle_pointer_button(time_milliseconds, button_code, pressed);
}

static void nested_on_pointer_axis(void *user_data, u32 time_milliseconds, bool horizontal, float64 delta_value) {
    UNUSED(user_data);
    window_manager_handle_pointer_axis(time_milliseconds, horizontal, delta_value);
}

static void nested_on_tablet_added(void *user_data, void *host_tablet, const char *name, u32 vendor_identifier, u32 product_identifier, bool has_vendor_product_identifier, u32 bus_type, bool has_bus_type, const char *const *paths, int path_count) {
    UNUSED(user_data);

    Tablet_Device_Description description = {
        .backend_device                = host_tablet,
        .name                          = name,
        .vendor_identifier             = vendor_identifier,
        .product_identifier            = product_identifier,
        .has_vendor_product_identifier = has_vendor_product_identifier,
        .bus_type                      = bus_type,
        .has_bus_type                  = has_bus_type,
        .path_count                    = MIN(path_count, MAXIMUM_TABLET_PATHS),
    };

    for (int i = 0; i < description.path_count; i++) {
        description.paths[i] = paths[i];
    }

    wayland_tablet_add_device(&description);
}

static void nested_on_tablet_removed(void *user_data, void *host_tablet) {
    UNUSED(user_data);

    Wayland_Tablet *tablet = wayland_tablet_find_by_backend_device(host_tablet);

    if (tablet != NULL) {
        wayland_tablet_remove_device(tablet);
    }
}

static void nested_on_tablet_tool_added(void *user_data, void *host_tool, u32 tool_type, u64 hardware_serial, bool has_hardware_serial, u64 hardware_identifier_wacom, bool has_hardware_identifier_wacom, u32 capability_mask) {
    UNUSED(user_data);

    Tablet_Tool_Description description = {
        .backend_tool                  = host_tool,
        .owner_tablet                  = NULL,
        .tool_type                     = tool_type,
        .hardware_serial               = hardware_serial,
        .has_hardware_serial           = has_hardware_serial,
        .hardware_identifier_wacom     = hardware_identifier_wacom,
        .has_hardware_identifier_wacom = has_hardware_identifier_wacom,
        .capability_mask               = capability_mask,
    };

    wayland_tablet_add_tool(&description);
}

static void nested_on_tablet_tool_removed(void *user_data, void *host_tool) {
    UNUSED(user_data);

    Wayland_Tablet_Tool *tool = wayland_tablet_find_tool(host_tool, NULL);

    if (tool != NULL) {
        wayland_tablet_remove_tool(tool);
    }
}

static void nested_on_tablet_tool_frame(void *user_data, void *host_tablet, void *host_tool, const Nested_Tablet_Tool_Frame *frame) {
    Nested_Backend_Data *data = user_data;

    if (frame == NULL) return;

    Wayland_Tablet *tablet    = wayland_tablet_find_by_backend_device(host_tablet);
    Wayland_Tablet_Tool *tool = wayland_tablet_find_tool(host_tool, NULL);

    if (tool == NULL) return;

    float64 mapped_x = frame->global_x;
    float64 mapped_y = frame->global_y;

    if (frame->has_position && data != NULL && data->output != NULL && data->host != NULL) {
        int host_width  = MAX(1, nested_wayland_host_get_width(data->host));
        int host_height = MAX(1, nested_wayland_host_get_height(data->host));
        mapped_x        = frame->global_x * ((float64)data->output->width / (float64)host_width);
        mapped_y        = frame->global_y * ((float64)data->output->height / (float64)host_height);
    }

    Tablet_Tool_Frame_Event event = {
        .time_milliseconds    = frame->time_milliseconds,
        .has_proximity_change = frame->has_proximity_change,
        .proximity_in         = frame->proximity_in,
        .has_tip_change       = frame->has_tip_change,
        .tip_down             = frame->tip_down,
        .has_position         = frame->has_position,
        .global_x             = mapped_x,
        .global_y             = mapped_y,
        .has_pressure         = frame->has_pressure,
        .pressure_value       = frame->pressure_value,
        .has_distance         = frame->has_distance,
        .distance_value       = frame->distance_value,
        .has_tilt             = frame->has_tilt,
        .tilt_x               = frame->tilt_x,
        .tilt_y               = frame->tilt_y,
        .has_rotation         = frame->has_rotation,
        .rotation_degrees     = frame->rotation_degrees,
        .has_slider           = frame->has_slider,
        .slider_value         = frame->slider_value,
        .has_wheel            = frame->has_wheel,
        .wheel_degrees        = frame->wheel_degrees,
        .wheel_clicks         = frame->wheel_clicks,
        .has_button           = frame->has_button,
        .button_code          = frame->button_code,
        .button_pressed       = frame->button_pressed,
    };

    window_manager_handle_tablet_tool_event(tablet, tool, &event);
}

static void nested_on_tablet_pad_added(void *user_data, void *host_pad, const Nested_Tablet_Pad_Info *info) {
    UNUSED(user_data);

    if (info == NULL) return;

    Tablet_Pad_Description description = { 0 };
    description.backend_device         = host_pad;
    description.path                   = (info->path[0] != '\0') ? info->path : NULL;
    description.button_count           = info->button_count;
    description.ring_count             = info->ring_count;
    description.strip_count            = info->strip_count;
    description.dial_count             = info->dial_count;
    description.group_count            = MIN(info->group_count, MAXIMUM_TABLET_PAD_GROUPS);

    for (int i = 0; i < description.group_count; i++) {
        const Nested_Tablet_Pad_Group_Info *source_group = &info->groups[i];
        Tablet_Pad_Group_Description *destination_group  = &description.groups[i];

        destination_group->mode_count   = MAX(1U, source_group->mode_count);
        destination_group->button_count = MIN(source_group->button_count, MAXIMUM_TABLET_PAD_BUTTONS);
        destination_group->ring_count   = MIN(source_group->ring_count, MAXIMUM_TABLET_PAD_CONTROLS);
        destination_group->strip_count  = MIN(source_group->strip_count, MAXIMUM_TABLET_PAD_CONTROLS);
        destination_group->dial_count   = MIN(source_group->dial_count, MAXIMUM_TABLET_PAD_CONTROLS);

        for (int button_position = 0; button_position < destination_group->button_count; button_position++) {
            destination_group->buttons[button_position] = source_group->buttons[button_position];
        }

        for (int ring_position = 0; ring_position < destination_group->ring_count; ring_position++) {
            destination_group->rings[ring_position] = source_group->rings[ring_position];
        }

        for (int strip_position = 0; strip_position < destination_group->strip_count; strip_position++) {
            destination_group->strips[strip_position] = source_group->strips[strip_position];
        }

        for (int dial_position = 0; dial_position < destination_group->dial_count; dial_position++) {
            destination_group->dials[dial_position] = source_group->dials[dial_position];
        }
    }

    wayland_tablet_add_pad(&description);
}

static void nested_on_tablet_pad_removed(void *user_data, void *host_pad) {
    UNUSED(user_data);

    Wayland_Tablet_Pad *pad = wayland_tablet_find_pad_by_backend_device(host_pad);

    if (pad != NULL) {
        wayland_tablet_remove_pad(pad);
    }
}

static void nested_on_tablet_pad_button(void *user_data, void *host_pad, u32 time_milliseconds, u32 button_index, bool pressed) {
    UNUSED(user_data);

    Wayland_Tablet_Pad *pad = wayland_tablet_find_pad_by_backend_device(host_pad);

    if (pad == NULL) return;

    u32 group_index = 0;
    u32 mode        = 0;

    for (int i = 0; i < pad->group_count; i++) {
        for (int button_position = 0; button_position < pad->groups[i].button_count; button_position++) {
            if (pad->groups[i].buttons[button_position] == button_index) {
                group_index = (u32)i;
                mode        = pad->groups[i].current_mode;
                break;
            }
        }
    }

    window_manager_handle_tablet_pad_button(pad, time_milliseconds, group_index, mode, button_index, pressed, false);
}

static void nested_on_tablet_pad_mode_switch(void *user_data, void *host_pad, u32 time_milliseconds, u32 group_index, u32 mode) {
    UNUSED(user_data);

    Wayland_Tablet_Pad *pad = wayland_tablet_find_pad_by_backend_device(host_pad);

    if (pad != NULL) {
        window_manager_handle_tablet_pad_mode_switch(pad, time_milliseconds, group_index, mode);
    }
}

static void nested_on_tablet_pad_ring(void *user_data, void *host_pad, u32 time_milliseconds, u32 ring_index, bool has_angle, float64 angle_degrees, bool is_stop, bool is_finger_source) {
    UNUSED(user_data);

    Wayland_Tablet_Pad *pad = wayland_tablet_find_pad_by_backend_device(host_pad);

    if (pad != NULL) {
        window_manager_handle_tablet_pad_ring(pad, time_milliseconds, ring_index, has_angle, angle_degrees, is_stop, is_finger_source);
    }
}

static void nested_on_tablet_pad_strip(void *user_data, void *host_pad, u32 time_milliseconds, u32 strip_index, bool has_position, u32 position_value, bool is_stop, bool is_finger_source) {
    UNUSED(user_data);

    Wayland_Tablet_Pad *pad = wayland_tablet_find_pad_by_backend_device(host_pad);

    if (pad != NULL) {
        window_manager_handle_tablet_pad_strip(pad, time_milliseconds, strip_index, has_position, position_value, is_stop, is_finger_source);
    }
}

static void nested_on_tablet_pad_dial(void *user_data, void *host_pad, u32 time_milliseconds, u32 dial_index, s32 delta_value120) {
    UNUSED(user_data);

    Wayland_Tablet_Pad *pad = wayland_tablet_find_pad_by_backend_device(host_pad);

    if (pad != NULL) {
        window_manager_handle_tablet_pad_dial(pad, time_milliseconds, dial_index, delta_value120);
    }
}

static void nested_on_frame_ready(void *user_data) {
    Nested_Backend_Data *data = user_data;

    if (data->output == NULL) return;

    data->output->frame_pending = false;

    if (data->output->needs_repaint) {
        nested_backend_schedule_output_frame(data->output);
    }
}

static int nested_host_event_handler(int file_descriptor, uint32_t mask, void *user_data) {
    UNUSED(file_descriptor);

    Nested_Backend_Data *data = user_data;

    if (mask & (WL_EVENT_HANGUP | WL_EVENT_ERROR)) {
        quit = true;
        return 0;
    }

    if (!nested_wayland_host_dispatch(data->host)) {
        quit = true;
        return 0;
    }

    nested_wayland_host_flush(data->host);
    return 0;
}

static bool nested_backend_initialize(struct wl_event_loop *event_loop) {
    Nested_Backend_Data *data = memory_allocate(default_allocator, sizeof(Nested_Backend_Data));
    data->event_loop          = event_loop;
    backend_state->backend_data = data;

    char title_buffer[160];
    snprintf(title_buffer, sizeof(title_buffer), "window_manager [%s]", wayland_state->socket_name);

    Nested_Wayland_Host_Callbacks callbacks = {
        .user_data         = data,
        .on_resize         = nested_on_resize,
        .on_close          = nested_on_close,
        .on_key            = nested_on_key,
        .on_keyboard_leave = nested_on_keyboard_leave,
        .on_modifiers      = nested_on_modifiers,
        .on_pointer_motion = nested_on_pointer_motion,
        .on_pointer_button = nested_on_pointer_button,
        .on_pointer_axis           = nested_on_pointer_axis,
        .on_frame_ready            = nested_on_frame_ready,
        .on_tablet_added           = nested_on_tablet_added,
        .on_tablet_removed         = nested_on_tablet_removed,
        .on_tablet_tool_added      = nested_on_tablet_tool_added,
        .on_tablet_tool_removed    = nested_on_tablet_tool_removed,
        .on_tablet_tool_frame      = nested_on_tablet_tool_frame,
        .on_tablet_pad_added       = nested_on_tablet_pad_added,
        .on_tablet_pad_removed     = nested_on_tablet_pad_removed,
        .on_tablet_pad_button      = nested_on_tablet_pad_button,
        .on_tablet_pad_mode_switch = nested_on_tablet_pad_mode_switch,
        .on_tablet_pad_ring        = nested_on_tablet_pad_ring,
        .on_tablet_pad_strip       = nested_on_tablet_pad_strip,
        .on_tablet_pad_dial        = nested_on_tablet_pad_dial,
    };

    data->host = nested_wayland_host_create(title_buffer, 1280, 720, settings.output_scale, callbacks);

    if (data->host == NULL) {
        memory_free(default_allocator, data);
        backend_state->backend_data = NULL;
        return false;
    }

    int host_file_descriptor = nested_wayland_host_get_file_descriptor(data->host);
    data->host_event_source  = wl_event_loop_add_fd(event_loop, host_file_descriptor, WL_EVENT_READABLE, nested_host_event_handler, data);

    data->output = backend_register_output("NESTED-1",
                                           nested_wayland_host_get_physical_width(data->host),
                                           nested_wayland_host_get_physical_height(data->host),
                                           60000,
                                           nested_wayland_host_get_scale(data->host),
                                           data);

    nested_backend_schedule_output_frame(data->output);
    return true;
}

static void nested_backend_shutdown(void) {
    Nested_Backend_Data *data = nested_data;

    if (data == NULL) return;

    if (data->idle_repaint_source != NULL) {
        wl_event_source_remove(data->idle_repaint_source);
        data->idle_repaint_source = NULL;
    }

    if (data->host_event_source != NULL) {
        wl_event_source_remove(data->host_event_source);
        data->host_event_source = NULL;
    }

    if (data->host != NULL) {
        nested_wayland_host_destroy(data->host);
        data->host = NULL;
    }

    memory_free(default_allocator, data);
    backend_state->backend_data = NULL;
}

static void *nested_backend_get_egl_display(void) {
    return (nested_data != NULL) ? nested_wayland_host_get_egl_display(nested_data->host) : NULL;
}

static void *nested_backend_get_egl_context(void) {
    return (nested_data != NULL) ? nested_wayland_host_get_egl_context(nested_data->host) : NULL;
}

static const char *nested_backend_get_drm_device_path(void) {
    return NULL;
}

static bool nested_backend_begin_output_frame(Output *output) {
    UNUSED(output);
    return (nested_data != NULL) && nested_wayland_host_begin_frame(nested_data->host);
}

static bool nested_backend_end_output_frame(Output *output) {
    UNUSED(output);
    return (nested_data != NULL) && nested_wayland_host_end_frame(nested_data->host);
}

static const Display_Backend nested_wayland_backend = {
    .name                    = "nested",
    .label                   = "Nested Wayland",
    .default_modifier_is_alt = true,
    .initialize              = nested_backend_initialize,
    .shutdown                = nested_backend_shutdown,
    .get_egl_display         = nested_backend_get_egl_display,
    .get_egl_context         = nested_backend_get_egl_context,
    .get_drm_device_path     = nested_backend_get_drm_device_path,
    .begin_output_frame      = nested_backend_begin_output_frame,
    .end_output_frame        = nested_backend_end_output_frame,
    .schedule_output_frame   = nested_backend_schedule_output_frame,
    .switch_virtual_terminal = NULL,
};
