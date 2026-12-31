static bool wayland_server_global_filter(const struct wl_client *client, const struct wl_global *global, void *user_data) {
    Wayland_State *state = user_data;

    if (state == NULL || global == NULL) return true;

    if (global == state->xwayland_shell_global) {
        return !wayland_security_context_client_is_sandboxed(client) &&
               wayland_xwayland_shell_client_is_allowed(client);
    }

    if (wayland_security_context_client_is_sandboxed(client)) {
        if (global == state->security_context_manager_global ||
            global == state->session_lock_manager_global ||
            global == state->foreign_toplevel_list_global ||
            global == state->output_image_capture_source_manager_global ||
            global == state->foreign_toplevel_image_capture_source_manager_global ||
            global == state->image_copy_capture_manager_global ||
            global == state->drm_lease_device_global ||
            global == state->transient_seat_manager_global) {
            return false;
        }
    }

    return true;
}

static int wayland_clock_timer_callback(void *user_data) {
    UNUSED(user_data);

    bar_handle_clock_timer_tick();

    if (wayland_state->clock_timer_source != NULL) {
        wl_event_source_timer_update(wayland_state->clock_timer_source, 1000);
    }

    return 0;
}

bool wayland_server_initialize(void) {
    wl_list_init(&wayland_state->surfaces);
    wl_list_init(&wayland_state->xdg_clients);
    wl_list_init(&wayland_state->xdg_surfaces);
    wl_list_init(&wayland_state->xdg_toplevels);
    wl_list_init(&wayland_state->xdg_popups);
    wl_list_init(&wayland_state->grabbed_popups);
    wl_list_init(&wayland_state->seat_clients);
    wl_list_init(&wayland_state->keyboard_clients);
    wl_list_init(&wayland_state->pointer_clients);
    wl_list_init(&wayland_state->touch_clients);
    wl_list_init(&wayland_state->tablet_seats);
    wl_list_init(&wayland_state->tablets);
    wl_list_init(&wayland_state->tablet_tools);
    wl_list_init(&wayland_state->tablet_pads);
    wl_list_init(&wayland_state->cursor_shape_devices);
    wl_list_init(&wayland_state->activation_token_builders);
    wl_list_init(&wayland_state->activation_tokens);
    wl_list_init(&wayland_state->drm_lease_devices);
    wl_list_init(&wayland_state->drm_lease_connectors);
    wl_list_init(&wayland_state->drm_lease_requests);
    wl_list_init(&wayland_state->drm_leases);
    wl_list_init(&wayland_state->drm_syncobj_timelines);
    wl_list_init(&wayland_state->session_locks);
    wl_list_init(&wayland_state->fractional_scales);
    wl_list_init(&wayland_state->idle_notifications);
    wl_list_init(&wayland_state->foreign_toplevel_lists);
    wl_list_init(&wayland_state->foreign_toplevel_handles);
    wl_list_init(&wayland_state->image_capture_sources);
    wl_list_init(&wayland_state->image_copy_capture_sessions);
    wl_list_init(&wayland_state->image_copy_capture_cursor_sessions);
    wl_list_init(&wayland_state->image_copy_capture_frames);
    wl_list_init(&wayland_state->xwayland_surfaces);
    wl_list_init(&wayland_state->xwayland_windows);
    wl_list_init(&wayland_state->security_context_listeners);
    wl_list_init(&wayland_state->security_context_clients);
    wl_list_init(&wayland_state->transient_seats);
    wl_list_init(&wayland_state->toplevel_drags);
    wl_list_init(&wayland_state->toplevel_icons);
    wl_list_init(&wayland_state->output_clients);
    wl_list_init(&wayland_state->data_devices);
    wl_list_init(&wayland_state->data_sources);
    wl_list_init(&wayland_state->data_offers);

    wayland_state->seat_capabilities = WL_SEAT_CAPABILITY_POINTER | WL_SEAT_CAPABILITY_KEYBOARD;

    wayland_state->keymap_file_descriptor              = -1;
    wayland_state->dmabuf_format_table_file_descriptor = -1;
    wayland_state->drm_syncobj_file_descriptor         = -1;

    wayland_state->display = wl_display_create();

    if (wayland_state->display == NULL) {
        fprintf(stderr, "Error: failed to create wl_display\n");
        return false;
    }

    wayland_state->event_loop = wl_display_get_event_loop(wayland_state->display);
    wl_display_set_global_filter(wayland_state->display, wayland_server_global_filter, wayland_state);

    const char *socket_name = wl_display_add_socket_auto(wayland_state->display);

    if (socket_name == NULL) {
        fprintf(stderr, "Error: failed to create Wayland socket\n");
        wl_display_destroy(wayland_state->display);
        wayland_state->display = NULL;
        return false;
    }

    snprintf(wayland_state->socket_name, sizeof(wayland_state->socket_name), "%s", socket_name);

    if (!wayland_compositor_initialize()) {
        fprintf(stderr, "Error: failed to initialize wl_compositor\n");
        return false;
    }

    if (!wayland_xdg_shell_initialize()) {
        fprintf(stderr, "Error: failed to initialize xdg_wm_base\n");
        return false;
    }

    if (!wayland_seat_initialize()) {
        fprintf(stderr, "Error: failed to initialize wl_seat\n");
        return false;
    }

    if (!wayland_presentation_initialize()) {
        fprintf(stderr, "Error: failed to initialize wp_presentation\n");
        return false;
    }

    if (!wayland_viewporter_initialize()) {
        fprintf(stderr, "Error: failed to initialize wp_viewporter\n");
        return false;
    }

    if (!wayland_fractional_scale_initialize()) {
        fprintf(stderr, "Error: failed to initialize wp_fractional_scale_manager_v1\n");
        return false;
    }

    if (!wayland_content_type_initialize()) {
        fprintf(stderr, "Error: failed to initialize wp_content_type_manager_v1\n");
        return false;
    }

    if (!wayland_tearing_control_initialize()) {
        fprintf(stderr, "Error: failed to initialize wp_tearing_control_manager_v1\n");
        return false;
    }

    if (!wayland_tablet_initialize()) {
        fprintf(stderr, "Error: failed to initialize zwp_tablet_manager_v2\n");
        return false;
    }

    if (!wayland_cursor_shape_initialize()) {
        fprintf(stderr, "Error: failed to initialize wp_cursor_shape_manager_v1\n");
        return false;
    }

    if (!wayland_activation_initialize()) {
        fprintf(stderr, "Error: failed to initialize xdg_activation_v1\n");
        return false;
    }

    if (!wayland_session_lock_initialize()) {
        fprintf(stderr, "Error: failed to initialize ext_session_lock_manager_v1\n");
        return false;
    }

    if (!wayland_single_pixel_buffer_initialize()) {
        fprintf(stderr, "Error: failed to initialize wp_single_pixel_buffer_manager_v1\n");
        return false;
    }

    if (!wayland_idle_notify_initialize()) {
        fprintf(stderr, "Error: failed to initialize ext_idle_notifier_v1\n");
        return false;
    }

    if (!wayland_foreign_toplevel_initialize()) {
        fprintf(stderr, "Error: failed to initialize ext_foreign_toplevel_list_v1\n");
        return false;
    }

    if (!wayland_image_capture_source_initialize()) {
        fprintf(stderr, "Error: failed to initialize ext_image_capture_source_v1\n");
        return false;
    }

    if (!wayland_image_copy_capture_initialize()) {
        fprintf(stderr, "Error: failed to initialize ext_image_copy_capture_manager_v1\n");
        return false;
    }

    if (!wayland_security_context_initialize()) {
        fprintf(stderr, "Error: failed to initialize wp_security_context_manager_v1\n");
        return false;
    }

    if (!wayland_transient_seat_initialize()) {
        fprintf(stderr, "Error: failed to initialize ext_transient_seat_manager_v1\n");
        return false;
    }

    if (!wayland_toplevel_drag_initialize()) {
        fprintf(stderr, "Error: failed to initialize xdg_toplevel_drag_manager_v1\n");
        return false;
    }

    if (!wayland_toplevel_icon_initialize()) {
        fprintf(stderr, "Error: failed to initialize xdg_toplevel_icon_manager_v1\n");
        return false;
    }

    if (!wayland_xwayland_shell_initialize()) {
        fprintf(stderr, "Error: failed to initialize xwayland_shell_v1\n");
        return false;
    }

    wayland_state->clock_timer_source = wl_event_loop_add_timer(wayland_state->event_loop, wayland_clock_timer_callback, NULL);

    if (wayland_state->clock_timer_source != NULL) {
        wl_event_source_timer_update(wayland_state->clock_timer_source, 1000);
    }

    wayland_state->initialized = true;
    return true;
}

void wayland_server_run(void) {
    if (wayland_state->display == NULL || wayland_state->event_loop == NULL) return;

    while (!quit) {
        wl_display_flush_clients(wayland_state->display);
        wl_event_loop_dispatch(wayland_state->event_loop, -1);
        reset_temporary_storage();
    }

    wl_display_flush_clients(wayland_state->display);
}

void wayland_server_shutdown(void) {
    if (wayland_state->display == NULL) return;

    if (wayland_state->clock_timer_source != NULL) {
        wl_event_source_remove(wayland_state->clock_timer_source);
        wayland_state->clock_timer_source = NULL;
    }

    wayland_dmabuf_shutdown();
    xwayland_shutdown();
    wayland_xwayland_shell_shutdown();
    wayland_toplevel_icon_shutdown();
    wayland_toplevel_drag_shutdown();
    wayland_transient_seat_shutdown();
    wayland_security_context_shutdown();
    wayland_image_copy_capture_shutdown();
    wayland_image_capture_source_shutdown();
    wayland_foreign_toplevel_shutdown();
    wayland_idle_notify_shutdown();
    wayland_single_pixel_buffer_shutdown();
    wayland_drm_syncobj_shutdown();
    wayland_drm_lease_shutdown();
    wayland_session_lock_shutdown();
    wayland_activation_shutdown();
    wayland_cursor_shape_shutdown();
    wayland_tablet_shutdown();
    wayland_tearing_control_shutdown();
    wayland_content_type_shutdown();
    wayland_fractional_scale_shutdown();
    wayland_viewporter_shutdown();
    wayland_presentation_shutdown();
    wayland_seat_shutdown();
    wayland_xdg_shell_shutdown();
    wayland_compositor_shutdown();

    for (int i = 0; i < backend_state->outputs.count; i++) {
        wayland_output_remove(backend_state->outputs.data[i]);
    }

    wl_display_destroy_clients(wayland_state->display);
    wl_display_destroy(wayland_state->display);

    wayland_state->display     = NULL;
    wayland_state->event_loop  = NULL;
    wayland_state->initialized = false;
}
