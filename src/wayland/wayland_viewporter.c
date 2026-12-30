static void wayland_viewport_destroy_handler(struct wl_resource *resource) {
    Wayland_Viewport *viewport = wl_resource_get_user_data(resource);

    if (viewport == NULL) return;

    if (viewport->surface != NULL) {
        viewport->surface->pending.has_viewport_source_update      = true;
        viewport->surface->pending.has_viewport_source             = false;
        viewport->surface->pending.has_viewport_destination_update = true;
        viewport->surface->pending.has_viewport_destination        = false;

        if (viewport->surface->viewport == viewport) {
            viewport->surface->viewport = NULL;
        }
    }

    memory_free(default_allocator, viewport);
}

static void wayland_viewport_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_viewport_set_source_request(struct wl_client *client, struct wl_resource *resource, wl_fixed_t x, wl_fixed_t y, wl_fixed_t width, wl_fixed_t height) {
    UNUSED(client);

    Wayland_Viewport *viewport = wl_resource_get_user_data(resource);

    if (viewport == NULL || viewport->surface == NULL) {
        wl_resource_post_error(resource, WP_VIEWPORT_ERROR_NO_SURFACE, "associated wl_surface was destroyed");
        return;
    }

    wl_fixed_t unset = wl_fixed_from_int(-1);

    if (x == unset && y == unset && width == unset && height == unset) {
        viewport->surface->pending.has_viewport_source_update = true;
        viewport->surface->pending.has_viewport_source        = false;
        return;
    }

    if (x < 0 || y < 0 || width <= 0 || height <= 0) {
        wl_resource_post_error(resource, WP_VIEWPORT_ERROR_BAD_VALUE, "invalid viewport source rectangle");
        return;
    }

    viewport->surface->pending.has_viewport_source_update = true;
    viewport->surface->pending.has_viewport_source        = true;
    viewport->surface->pending.viewport_source_x          = x;
    viewport->surface->pending.viewport_source_y          = y;
    viewport->surface->pending.viewport_source_width      = width;
    viewport->surface->pending.viewport_source_height     = height;
}

static void wayland_viewport_set_destination_request(struct wl_client *client, struct wl_resource *resource, int32_t width, int32_t height) {
    UNUSED(client);

    Wayland_Viewport *viewport = wl_resource_get_user_data(resource);

    if (viewport == NULL || viewport->surface == NULL) {
        wl_resource_post_error(resource, WP_VIEWPORT_ERROR_NO_SURFACE, "associated wl_surface was destroyed");
        return;
    }

    if (width == -1 && height == -1) {
        viewport->surface->pending.has_viewport_destination_update = true;
        viewport->surface->pending.has_viewport_destination        = false;
        return;
    }

    if (width <= 0 || height <= 0) {
        wl_resource_post_error(resource, WP_VIEWPORT_ERROR_BAD_VALUE, "invalid viewport destination size");
        return;
    }

    viewport->surface->pending.has_viewport_destination_update = true;
    viewport->surface->pending.has_viewport_destination        = true;
    viewport->surface->pending.viewport_destination_width      = width;
    viewport->surface->pending.viewport_destination_height     = height;
}

static const struct wp_viewport_interface wayland_viewport_implementation = {
    .destroy         = wayland_viewport_destroy_request,
    .set_source      = wayland_viewport_set_source_request,
    .set_destination = wayland_viewport_set_destination_request,
};

static void wayland_viewporter_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_viewporter_get_viewport_request(struct wl_client *client, struct wl_resource *resource, uint32_t viewport_id, struct wl_resource *surface_resource) {
    Wayland_Surface *surface = wl_resource_get_user_data(surface_resource);

    if (surface == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    if (surface->viewport != NULL) {
        wl_resource_post_error(resource, WP_VIEWPORTER_ERROR_VIEWPORT_EXISTS, "wl_surface already has a wp_viewport");
        return;
    }

    uint32_t version                      = wl_resource_get_version(resource);
    struct wl_resource *viewport_resource = wl_resource_create(client, &wp_viewport_interface, version, viewport_id);

    if (viewport_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Viewport *viewport = memory_allocate(default_allocator, sizeof(Wayland_Viewport));
    viewport->resource         = viewport_resource;
    viewport->surface          = surface;
    surface->viewport          = viewport;

    wl_resource_set_implementation(viewport_resource, &wayland_viewport_implementation, viewport, wayland_viewport_destroy_handler);
}

static const struct wp_viewporter_interface wayland_viewporter_implementation = {
    .destroy      = wayland_viewporter_destroy_request,
    .get_viewport = wayland_viewporter_get_viewport_request,
};

static void wayland_viewporter_bind(struct wl_client *client, void *data, uint32_t version, uint32_t id) {
    UNUSED(data);

    uint32_t bound_version       = MIN(version, 1U);
    struct wl_resource *resource = wl_resource_create(client, &wp_viewporter_interface, bound_version, id);

    if (resource == NULL) {
        wl_client_post_no_memory(client);
        return;
    }

    wl_resource_set_implementation(resource, &wayland_viewporter_implementation, NULL, NULL);
}

bool wayland_viewporter_initialize(void) {
    if (wayland_state->display == NULL) return false;

    wayland_state->viewporter_global = wl_global_create(wayland_state->display, &wp_viewporter_interface, 1, NULL, wayland_viewporter_bind);
    return wayland_state->viewporter_global != NULL;
}

void wayland_viewporter_shutdown(void) {
    if (wayland_state->viewporter_global != NULL) {
        wl_global_destroy(wayland_state->viewporter_global);
        wayland_state->viewporter_global = NULL;
    }
}
