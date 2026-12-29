bool wayland_server_initialize(void) {
    wl_list_init(&wayland_state->surfaces);
    wl_list_init(&wayland_state->xdg_surfaces);
    wl_list_init(&wayland_state->xdg_toplevels);
    wl_list_init(&wayland_state->xdg_popups);
    wl_list_init(&wayland_state->keyboard_clients);
    wl_list_init(&wayland_state->pointer_clients);
    wl_list_init(&wayland_state->data_devices);
    wl_list_init(&wayland_state->data_sources);

    wayland_state->keymap_file_descriptor              = -1;
    wayland_state->dmabuf_format_table_file_descriptor = -1;

    wayland_state->display = wl_display_create();

    if (wayland_state->display == NULL) {
        fprintf(stderr, "Error: failed to create wl_display\n");
        return false;
    }

    wayland_state->event_loop = wl_display_get_event_loop(wayland_state->display);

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

    wayland_dmabuf_shutdown();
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
