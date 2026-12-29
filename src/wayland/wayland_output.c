static void wayland_output_release_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static const struct wl_output_interface wayland_output_implementation = {
    .release = wayland_output_release_request,
};

static void wayland_output_send_info(struct wl_resource *resource, Output *output) {
    uint32_t version = wl_resource_get_version(resource);

    wl_output_send_geometry(resource, 0, 0, output->width, output->height,
                            WL_OUTPUT_SUBPIXEL_UNKNOWN, "unknown", output->name, WL_OUTPUT_TRANSFORM_NORMAL);

    wl_output_send_mode(resource, WL_OUTPUT_MODE_CURRENT | WL_OUTPUT_MODE_PREFERRED,
                        output->width, output->height, output->refresh_millihertz);

    if (version >= 2) {
        wl_output_send_scale(resource, MAX(1, (int)(output->scale + 0.5f)));
    }

    if (version >= 4) {
        wl_output_send_name(resource, output->name);
    }

    if (version >= 2) {
        wl_output_send_done(resource);
    }
}

static void wayland_output_bind(struct wl_client *client, void *data, uint32_t version, uint32_t id) {
    Output *output               = data;
    uint32_t bound_version       = MIN(version, 4U);
    struct wl_resource *resource = wl_resource_create(client, &wl_output_interface, bound_version, id);

    if (resource == NULL) {
        wl_client_post_no_memory(client);
        return;
    }

    wl_resource_set_implementation(resource, &wayland_output_implementation, output, NULL);
    wayland_output_send_info(resource, output);
}

void wayland_output_advertise(Output *output) {
    if (output == NULL || wayland_state->display == NULL || output->wayland_output_global != NULL) return;

    output->wayland_output_global = wl_global_create(wayland_state->display, &wl_output_interface, 4, output, wayland_output_bind);
}

void wayland_output_notify_mode_changed(Output *output) {
    UNUSED(output);
}

void wayland_output_remove(Output *output) {
    if (output == NULL || output->wayland_output_global == NULL) return;

    wl_global_destroy(output->wayland_output_global);
    output->wayland_output_global = NULL;
}
