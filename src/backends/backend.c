struct output {
    int id;
    char name[64];
    int width;
    int height;
    int physical_width;
    int physical_height;
    int refresh_millihertz;
    float32 scale;
    u64 last_frame_time_nanoseconds;
    bool frame_pending;
    bool needs_repaint;
    bool enabled;
    bool session_lock_frame_rendered;
    bool session_lock_frame_presented;
    u32 active_content_type;
    bool allow_tearing;
    void *backend_data;
    struct wl_global *wayland_output_global;
    struct wl_list in_flight_presentation_feedbacks;
};

ARRAY_OF(Output *, output_pointer, Output_Pointer)

typedef bool (*Backend_Initialize_Procedure)(struct wl_event_loop *event_loop);
typedef void (*Backend_Shutdown_Procedure)(void);
typedef void *(*Backend_Get_Egl_Display_Procedure)(void);
typedef void *(*Backend_Get_Egl_Context_Procedure)(void);
typedef const char *(*Backend_Get_Drm_Device_Path_Procedure)(void);
typedef bool (*Backend_Begin_Output_Frame_Procedure)(Output *output);
typedef bool (*Backend_End_Output_Frame_Procedure)(Output *output);
typedef void (*Backend_Schedule_Output_Frame_Procedure)(Output *output);
typedef bool (*Backend_Switch_Virtual_Terminal_Procedure)(int terminal_number);
typedef int (*Backend_Open_Drm_Lease_Read_Only_File_Descriptor_Procedure)(void);
typedef bool (*Backend_Create_Drm_Lease_Procedure)(const u32 *connector_identifiers, int connector_count, int *output_lease_file_descriptor, u32 *output_lessee_identifier);
typedef void (*Backend_Revoke_Drm_Lease_Procedure)(u32 lessee_identifier);
typedef void (*Backend_Enumerate_Drm_Lease_Connectors_Procedure)(void);
typedef void (*Backend_Set_Output_Content_Type_Procedure)(Output *output, u32 content_type);

struct display_backend {
    const char *name;
    const char *label;
    bool default_modifier_is_alt;
    bool defers_presentation_completion;
    Backend_Initialize_Procedure initialize;
    Backend_Shutdown_Procedure shutdown;
    Backend_Get_Egl_Display_Procedure get_egl_display;
    Backend_Get_Egl_Context_Procedure get_egl_context;
    Backend_Get_Drm_Device_Path_Procedure get_drm_device_path;
    Backend_Begin_Output_Frame_Procedure begin_output_frame;
    Backend_End_Output_Frame_Procedure end_output_frame;
    Backend_Schedule_Output_Frame_Procedure schedule_output_frame;
    Backend_Switch_Virtual_Terminal_Procedure switch_virtual_terminal;
    Backend_Open_Drm_Lease_Read_Only_File_Descriptor_Procedure open_drm_lease_read_only_file_descriptor;
    Backend_Create_Drm_Lease_Procedure create_drm_lease;
    Backend_Revoke_Drm_Lease_Procedure revoke_drm_lease;
    Backend_Enumerate_Drm_Lease_Connectors_Procedure enumerate_drm_lease_connectors;
    Backend_Set_Output_Content_Type_Procedure set_output_content_type;
};

struct backend_state {
    const Display_Backend *selected_backend;
    Array_Output_Pointer outputs;
    int next_output_id;
    void *backend_data;
};

#define backend_state  (active_window_manager_context->backend_module_state)
#define active_backend (active_window_manager_context->backend_module_state->selected_backend)

void window_manager_notify_input_activity(void);
void window_manager_handle_key_event(u32 time_milliseconds, u32 evdev_keycode, bool pressed);
void window_manager_handle_pointer_motion_absolute(u32 time_milliseconds, float64 x, float64 y);
void window_manager_handle_pointer_motion_relative(u32 time_milliseconds, float64 delta_x, float64 delta_y);
void window_manager_handle_pointer_button(u32 time_milliseconds, u32 button_code, bool pressed);
void window_manager_handle_pointer_axis(u32 time_milliseconds, bool horizontal, float64 delta_value);
void window_manager_handle_pointer_axis_detailed(u32 time_milliseconds, bool horizontal, float64 delta_value, s32 value120, u32 axis_source, bool is_stop);
void window_manager_handle_touch_down(u32 time_milliseconds, s32 touch_id, float64 x, float64 y);
void window_manager_handle_touch_motion(u32 time_milliseconds, s32 touch_id, float64 x, float64 y);
void window_manager_handle_touch_up(u32 time_milliseconds, s32 touch_id);
void window_manager_handle_touch_frame(void);
void window_manager_handle_touch_cancel(void);
Wayland_Tablet *wayland_tablet_add_device(const Tablet_Device_Description *description);
void wayland_tablet_remove_device(Wayland_Tablet *tablet);
Wayland_Tablet *wayland_tablet_find_by_backend_device(void *backend_device);
Wayland_Tablet_Tool *wayland_tablet_add_tool(const Tablet_Tool_Description *description);
void wayland_tablet_remove_tool(Wayland_Tablet_Tool *tool);
Wayland_Tablet_Tool *wayland_tablet_find_tool(void *backend_tool, Wayland_Tablet *owner_tablet);
Wayland_Tablet_Pad *wayland_tablet_add_pad(const Tablet_Pad_Description *description);
void wayland_tablet_remove_pad(Wayland_Tablet_Pad *pad);
Wayland_Tablet_Pad *wayland_tablet_find_pad_by_backend_device(void *backend_device);
void window_manager_handle_tablet_tool_event(Wayland_Tablet *tablet, Wayland_Tablet_Tool *tool, const Tablet_Tool_Frame_Event *frame_event);
void window_manager_handle_tablet_pad_button(Wayland_Tablet_Pad *pad, u32 time_milliseconds, u32 group_index, u32 mode, u32 button_index, bool pressed, bool is_mode_toggle);
void window_manager_handle_tablet_pad_mode_switch(Wayland_Tablet_Pad *pad, u32 time_milliseconds, u32 group_index, u32 mode);
void window_manager_handle_tablet_pad_ring(Wayland_Tablet_Pad *pad, u32 time_milliseconds, u32 ring_index, bool has_angle, float64 angle_degrees, bool is_stop, bool is_finger_source);
void window_manager_handle_tablet_pad_strip(Wayland_Tablet_Pad *pad, u32 time_milliseconds, u32 strip_index, bool has_position, u32 position_value, bool is_stop, bool is_finger_source);
void window_manager_handle_tablet_pad_dial(Wayland_Tablet_Pad *pad, u32 time_milliseconds, u32 dial_index, s32 delta_value120);
void window_manager_handle_output_resized(Output *output, int width, int height);
void window_manager_handle_output_geometry_changed(Output *output, int physical_width, int physical_height, float32 scale);
void window_manager_handle_output_scale_changed(Output *output, float32 scale);
void window_manager_handle_output_frame(Output *output);
Wayland_Drm_Lease_Connector *wayland_drm_lease_add_connector(u32 connector_identifier, const char *name, const char *description);
void wayland_drm_lease_remove_connector(Wayland_Drm_Lease_Connector *connector);
void wayland_drm_lease_revoke_all_leases(void);

void wayland_output_advertise(Output *output);
void wayland_output_notify_mode_changed(Output *output);
void wayland_output_remove(Output *output);

void backend_state_initialize(void) {
    backend_state->outputs        = array_output_pointer_new();
    backend_state->next_output_id = 1;
}

void backend_state_shutdown(void) {
    for (int i = 0; i < backend_state->outputs.count; i++) {
        Output *output = backend_state->outputs.data[i];

        wayland_output_remove(output);
        memory_free(default_allocator, output);
    }

    array_output_pointer_free(&backend_state->outputs);
    backend_state->selected_backend = NULL;
    backend_state->backend_data     = NULL;
}

u32 backend_quantize_scale_120(float32 scale) {
    if (scale <= 0.0f) return 120U;

    float32 clamped = clamp_float32(scale, 0.5f, 4.0f);
    return (u32)clamp_integer((int)(clamped * 120.0f + 0.5f), 60, 480);
}

float32 backend_normalize_scale(float32 scale) {
    return (float32)backend_quantize_scale_120(scale) / 120.0f;
}

int backend_output_get_integer_scale(const Output *output) {
    if (output == NULL) return 1;

    return MAX(1, (int)ceilf(output->scale - 0.0001f));
}

u32 backend_output_get_fractional_scale_120(const Output *output) {
    if (output == NULL) return 120U;

    return backend_quantize_scale_120(output->scale);
}

void backend_output_recompute_logical_size(Output *output) {
    if (output == NULL) return;

    output->physical_width  = MAX(1, output->physical_width);
    output->physical_height = MAX(1, output->physical_height);
    output->scale           = backend_normalize_scale(output->scale);
    output->width           = MAX(1, (int)((float32)output->physical_width / output->scale + 0.5f));
    output->height          = MAX(1, (int)((float32)output->physical_height / output->scale + 0.5f));
}

Output *backend_register_output(const char *name, int physical_width, int physical_height, int refresh_millihertz, float32 scale, void *backend_data) {
    Output *output = memory_allocate(default_allocator, sizeof(Output));

    output->id                          = backend_state->next_output_id++;
    output->physical_width              = MAX(1, physical_width);
    output->physical_height             = MAX(1, physical_height);
    output->refresh_millihertz          = (refresh_millihertz > 0) ? refresh_millihertz : 60000;
    output->scale                       = backend_normalize_scale(scale);
    output->last_frame_time_nanoseconds = platform_get_time_nanoseconds();
    output->needs_repaint               = true;
    output->enabled                     = true;
    output->backend_data                = backend_data;
    backend_output_recompute_logical_size(output);
    wl_list_init(&output->in_flight_presentation_feedbacks);

    snprintf(output->name, sizeof(output->name), "%s", (name != NULL && name[0] != '\0') ? name : "OUTPUT-1");

    array_output_pointer_add(&backend_state->outputs, output);

    if (wayland_state->display != NULL) {
        wayland_output_advertise(output);
    }

    return output;
}

Output *backend_get_primary_output(void) {
    if (backend_state->outputs.count <= 0) return NULL;

    return backend_state->outputs.data[0];
}

void backend_schedule_all_outputs(void) {
    if (active_backend == NULL || active_backend->schedule_output_frame == NULL) return;

    for (int i = 0; i < backend_state->outputs.count; i++) {
        Output *output = backend_state->outputs.data[i];

        output->needs_repaint = true;
        active_backend->schedule_output_frame(output);
    }
}

bool backend_initialize(const Display_Backend *backend, struct wl_event_loop *event_loop) {
    if (backend == NULL) return false;

    active_backend = backend;

    if (backend->initialize != NULL && !backend->initialize(event_loop)) {
        active_backend = NULL;
        return false;
    }

    return true;
}

void backend_shutdown(void) {
    if (active_backend != NULL && active_backend->shutdown != NULL) {
        active_backend->shutdown();
    }

    active_backend = NULL;
}

void *backend_get_egl_display(void) {
    if (active_backend == NULL || active_backend->get_egl_display == NULL) return NULL;

    return active_backend->get_egl_display();
}

void *backend_get_egl_context(void) {
    if (active_backend == NULL || active_backend->get_egl_context == NULL) return NULL;

    return active_backend->get_egl_context();
}

const char *backend_get_drm_device_path(void) {
    if (active_backend == NULL || active_backend->get_drm_device_path == NULL) return NULL;

    return active_backend->get_drm_device_path();
}

void backend_set_output_content_type(Output *output, u32 content_type) {
    if (output == NULL) return;

    output->active_content_type = content_type;

    if (active_backend != NULL && active_backend->set_output_content_type != NULL) {
        active_backend->set_output_content_type(output, content_type);
    }
}

void backend_set_output_allow_tearing(Output *output, bool allow_tearing) {
    if (output == NULL) return;

    output->allow_tearing = allow_tearing;
}
