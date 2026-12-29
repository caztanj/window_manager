typedef struct nested_wayland_host Nested_Wayland_Host;

typedef struct nested_wayland_host_callbacks {
    void *user_data;
    void (*on_resize)(void *user_data, int width, int height);
    void (*on_close)(void *user_data);
    void (*on_key)(void *user_data, u32 time_milliseconds, u32 evdev_keycode, bool pressed);
    void (*on_keyboard_leave)(void *user_data);
    void (*on_modifiers)(void *user_data, u32 depressed, u32 latched, u32 locked, u32 group);
    void (*on_pointer_motion)(void *user_data, u32 time_milliseconds, float64 x, float64 y);
    void (*on_pointer_button)(void *user_data, u32 time_milliseconds, u32 button_code, bool pressed);
    void (*on_pointer_axis)(void *user_data, u32 time_milliseconds, bool horizontal, float64 delta_value);
    void (*on_frame_ready)(void *user_data);
} Nested_Wayland_Host_Callbacks;

Nested_Wayland_Host *nested_wayland_host_create(const char *window_title, int width, int height, Nested_Wayland_Host_Callbacks callbacks);
void nested_wayland_host_destroy(Nested_Wayland_Host *host);
int nested_wayland_host_get_file_descriptor(Nested_Wayland_Host *host);
void *nested_wayland_host_get_egl_display(Nested_Wayland_Host *host);
void *nested_wayland_host_get_egl_context(Nested_Wayland_Host *host);
int nested_wayland_host_get_width(Nested_Wayland_Host *host);
int nested_wayland_host_get_height(Nested_Wayland_Host *host);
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

static void nested_on_resize(void *user_data, int width, int height) {
    Nested_Backend_Data *data = user_data;
    window_manager_handle_output_resized(data->output, width, height);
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
    UNUSED(user_data);
    window_manager_handle_pointer_motion_absolute(time_milliseconds, x, y);
}

static void nested_on_pointer_button(void *user_data, u32 time_milliseconds, u32 button_code, bool pressed) {
    UNUSED(user_data);
    window_manager_handle_pointer_button(time_milliseconds, button_code, pressed);
}

static void nested_on_pointer_axis(void *user_data, u32 time_milliseconds, bool horizontal, float64 delta_value) {
    UNUSED(user_data);
    window_manager_handle_pointer_axis(time_milliseconds, horizontal, delta_value);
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
        .on_pointer_axis   = nested_on_pointer_axis,
        .on_frame_ready    = nested_on_frame_ready,
    };

    data->host = nested_wayland_host_create(title_buffer, 1280, 720, callbacks);

    if (data->host == NULL) {
        memory_free(default_allocator, data);
        backend_state->backend_data = NULL;
        return false;
    }

    int host_file_descriptor = nested_wayland_host_get_file_descriptor(data->host);
    data->host_event_source  = wl_event_loop_add_fd(event_loop, host_file_descriptor, WL_EVENT_READABLE, nested_host_event_handler, data);

    data->output = backend_register_output("NESTED-1",
                                           nested_wayland_host_get_width(data->host),
                                           nested_wayland_host_get_height(data->host),
                                           60000, 1.0f, data);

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
