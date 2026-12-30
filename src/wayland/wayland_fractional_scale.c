static void wayland_fractional_scale_destroy_handler(struct wl_resource *resource) {
    Wayland_Fractional_Scale *fractional_scale = wl_resource_get_user_data(resource);

    if (fractional_scale == NULL) return;

    if (fractional_scale->surface != NULL && fractional_scale->surface->fractional_scale == fractional_scale) {
        fractional_scale->surface->fractional_scale = NULL;
    }

    fractional_scale->surface = NULL;
    wl_list_remove(&fractional_scale->link);
    memory_free(default_allocator, fractional_scale);
}

static void wayland_fractional_scale_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static const struct wp_fractional_scale_v1_interface wayland_fractional_scale_implementation = {
    .destroy = wayland_fractional_scale_destroy_request,
};

void wayland_fractional_scale_send_preferred_scale(Wayland_Surface *surface, Output *output) {
    if (surface == NULL || surface->fractional_scale == NULL || surface->fractional_scale->resource == NULL || output == NULL) {
        return;
    }

    Wayland_Fractional_Scale *fractional_scale = surface->fractional_scale;
    u32 scale_120                              = backend_output_get_fractional_scale_120(output);

    if (fractional_scale->has_sent_scale && fractional_scale->last_sent_scale == scale_120) {
        return;
    }

    fractional_scale->has_sent_scale  = true;
    fractional_scale->last_sent_scale = scale_120;
    wp_fractional_scale_v1_send_preferred_scale(fractional_scale->resource, scale_120);
}

void wayland_fractional_scale_notify_output_scale_changed(Output *output) {
    if (wayland_state == NULL || output == NULL) return;

    Output *primary_output                     = backend_get_primary_output();
    Wayland_Fractional_Scale *fractional_scale = NULL;

    wl_list_for_each(fractional_scale, &wayland_state->fractional_scales, link) {
        if (fractional_scale->surface == NULL) continue;

        if (fractional_scale->surface->entered_output == output ||
            (fractional_scale->surface->entered_output == NULL && output == primary_output)) {
            wayland_fractional_scale_send_preferred_scale(fractional_scale->surface, output);
        }
    }
}

void wayland_fractional_scale_handle_surface_destroy(Wayland_Surface *surface) {
    if (surface == NULL || surface->fractional_scale == NULL) return;

    surface->fractional_scale->surface = NULL;
    surface->fractional_scale          = NULL;
}

static void wayland_fractional_scale_manager_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_fractional_scale_manager_get_fractional_scale_request(struct wl_client *client, struct wl_resource *resource, uint32_t identifier, struct wl_resource *surface_resource) {
    if (surface_resource == NULL) return;

    Wayland_Surface *surface = wl_resource_get_user_data(surface_resource);

    if (surface == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    if (surface->fractional_scale != NULL) {
        wl_resource_post_error(resource, WP_FRACTIONAL_SCALE_MANAGER_V1_ERROR_FRACTIONAL_SCALE_EXISTS, "wl_surface already has a wp_fractional_scale_v1");
        return;
    }

    uint32_t version                   = wl_resource_get_version(resource);
    struct wl_resource *scale_resource = wl_resource_create(client, &wp_fractional_scale_v1_interface, version, identifier);

    if (scale_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Fractional_Scale *fractional_scale = memory_allocate(default_allocator, sizeof(Wayland_Fractional_Scale));
    fractional_scale->resource                 = scale_resource;
    fractional_scale->surface                  = surface;
    surface->fractional_scale                  = fractional_scale;

    wl_list_insert(&wayland_state->fractional_scales, &fractional_scale->link);
    wl_resource_set_implementation(scale_resource, &wayland_fractional_scale_implementation, fractional_scale, wayland_fractional_scale_destroy_handler);

    Output *target_output = (surface->entered_output != NULL) ? surface->entered_output : backend_get_primary_output();

    if (target_output != NULL) {
        wayland_fractional_scale_send_preferred_scale(surface, target_output);
    }
}

static const struct wp_fractional_scale_manager_v1_interface wayland_fractional_scale_manager_implementation = {
    .destroy              = wayland_fractional_scale_manager_destroy_request,
    .get_fractional_scale = wayland_fractional_scale_manager_get_fractional_scale_request,
};

static void wayland_fractional_scale_manager_bind(struct wl_client *client, void *data, uint32_t version, uint32_t identifier) {
    UNUSED(data);

    uint32_t bound_version       = MIN(version, 1U);
    struct wl_resource *resource = wl_resource_create(client, &wp_fractional_scale_manager_v1_interface, bound_version, identifier);

    if (resource == NULL) {
        wl_client_post_no_memory(client);
        return;
    }

    wl_resource_set_implementation(resource, &wayland_fractional_scale_manager_implementation, NULL, NULL);
}

bool wayland_fractional_scale_initialize(void) {
    if (wayland_state->display == NULL) return false;

    wayland_state->fractional_scale_manager_global = wl_global_create(wayland_state->display,
                                                                      &wp_fractional_scale_manager_v1_interface,
                                                                      1,
                                                                      NULL,
                                                                      wayland_fractional_scale_manager_bind);
    return wayland_state->fractional_scale_manager_global != NULL;
}

void wayland_fractional_scale_shutdown(void) {
    if (wayland_state == NULL) return;

    if (wayland_state->fractional_scale_manager_global != NULL) {
        wl_global_destroy(wayland_state->fractional_scale_manager_global);
        wayland_state->fractional_scale_manager_global = NULL;
    }
}
