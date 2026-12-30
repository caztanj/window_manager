void wayland_surface_send_preferred_buffer_properties(Wayland_Surface *surface, Output *output);
void wayland_presentation_discard_output_feedbacks(Output *output);

static void wayland_output_client_destroy_handler(struct wl_resource *resource) {
    Wayland_Output_Client *output_client = wl_resource_get_user_data(resource);

    if (output_client == NULL) return;

    wl_list_remove(&output_client->link);
    memory_free(default_allocator, output_client);
}

static void wayland_output_release_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static const struct wl_output_interface wayland_output_implementation = {
    .release = wayland_output_release_request,
};

static void wayland_output_send_info(struct wl_resource *resource, Output *output) {
    if (resource == NULL || output == NULL) return;

    uint32_t version = wl_resource_get_version(resource);

    wl_output_send_geometry(resource, 0, 0, 0, 0,
                            WL_OUTPUT_SUBPIXEL_UNKNOWN, "unknown", output->name, WL_OUTPUT_TRANSFORM_NORMAL);

    wl_output_send_mode(resource, WL_OUTPUT_MODE_CURRENT | WL_OUTPUT_MODE_PREFERRED,
                        output->physical_width, output->physical_height, output->refresh_millihertz);

    if (version >= WL_OUTPUT_SCALE_SINCE_VERSION) {
        wl_output_send_scale(resource, backend_output_get_integer_scale(output));
    }

    if (version >= WL_OUTPUT_NAME_SINCE_VERSION) {
        wl_output_send_name(resource, output->name);
    }

    if (version >= WL_OUTPUT_DESCRIPTION_SINCE_VERSION) {
        char description[128];
        snprintf(description, sizeof(description), "Wayland output %s", output->name);
        wl_output_send_description(resource, description);
    }

    if (version >= WL_OUTPUT_DONE_SINCE_VERSION) {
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

    Wayland_Output_Client *output_client = memory_allocate(default_allocator, sizeof(Wayland_Output_Client));
    output_client->resource              = resource;
    output_client->output                = output;

    wl_list_insert(&wayland_state->output_clients, &output_client->link);
    wl_resource_set_implementation(resource, &wayland_output_implementation, output_client, wayland_output_client_destroy_handler);
    wayland_output_send_info(resource, output);

    Wayland_Surface *surface = NULL;

    wl_list_for_each(surface, &wayland_state->surfaces, link) {
        if (surface->entered_output == output && surface->resource != NULL && wl_resource_get_client(surface->resource) == client) {
            wl_surface_send_enter(surface->resource, resource);
        }
    }
}

void wayland_output_send_surface_enter(Wayland_Surface *surface, Output *output) {
    if (surface == NULL || surface->resource == NULL || output == NULL) return;

    struct wl_client *target_client      = wl_resource_get_client(surface->resource);
    Wayland_Output_Client *output_client = NULL;

    wl_list_for_each(output_client, &wayland_state->output_clients, link) {
        if (output_client->output == output && output_client->resource != NULL &&
            wl_resource_get_client(output_client->resource) == target_client) {
            wl_surface_send_enter(surface->resource, output_client->resource);
        }
    }
}

void wayland_output_send_surface_leave(Wayland_Surface *surface, Output *output) {
    if (surface == NULL || surface->resource == NULL || output == NULL) return;

    struct wl_client *target_client      = wl_resource_get_client(surface->resource);
    Wayland_Output_Client *output_client = NULL;

    wl_list_for_each(output_client, &wayland_state->output_clients, link) {
        if (output_client->output == output && output_client->resource != NULL &&
            wl_resource_get_client(output_client->resource) == target_client) {
            wl_surface_send_leave(surface->resource, output_client->resource);
        }
    }
}

void wayland_output_advertise(Output *output) {
    if (output == NULL || wayland_state->display == NULL || output->wayland_output_global != NULL) return;

    output->wayland_output_global = wl_global_create(wayland_state->display, &wl_output_interface, 4, output, wayland_output_bind);
}

void wayland_output_notify_mode_changed(Output *output) {
    if (output == NULL) return;

    Wayland_Output_Client *output_client = NULL;

    wl_list_for_each(output_client, &wayland_state->output_clients, link) {
        if (output_client->output == output && output_client->resource != NULL) {
            wayland_output_send_info(output_client->resource, output);
        }
    }

    Wayland_Surface *surface = NULL;

    wl_list_for_each(surface, &wayland_state->surfaces, link) {
        if (surface->entered_output == output) {
            wayland_surface_send_preferred_buffer_properties(surface, output);
        }
    }

    wayland_fractional_scale_notify_output_scale_changed(output);
    wayland_session_lock_handle_output_resized(output);
    wayland_image_copy_capture_handle_output_resized(output);
}

void wayland_output_remove(Output *output) {
    if (output == NULL) return;

    wayland_image_capture_source_handle_output_removed(output);
    wayland_session_lock_handle_output_removed(output);
    wayland_presentation_discard_output_feedbacks(output);

    Wayland_Surface *surface = NULL;

    wl_list_for_each(surface, &wayland_state->surfaces, link) {
        if (surface->entered_output == output) {
            wayland_output_send_surface_leave(surface, output);
            surface->entered_output = NULL;
        }
    }

    Wayland_Output_Client *output_client = NULL;

    wl_list_for_each(output_client, &wayland_state->output_clients, link) {
        if (output_client->output == output) {
            output_client->output = NULL;
        }
    }

    if (output->wayland_output_global != NULL) {
        wl_global_destroy(output->wayland_output_global);
        output->wayland_output_global = NULL;
    }
}
