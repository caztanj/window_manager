static struct wl_client *xwayland_shell_allowed_client = NULL;
static bool xwayland_shell_restrict_to_client          = false;

static bool wayland_xwayland_shell_client_is_allowed(const struct wl_client *client) {
    if (!xwayland_shell_restrict_to_client) return true;

    return client != NULL && client == xwayland_shell_allowed_client;
}

static bool wayland_xwayland_shell_global_filter(const struct wl_client *client, const struct wl_global *global, void *user_data) {
    Wayland_State *state = user_data;

    if (state != NULL && global == state->xwayland_shell_global) {
        return wayland_xwayland_shell_client_is_allowed(client);
    }

    return true;
}

void wayland_xwayland_shell_set_allowed_client(struct wl_client *client) {
    xwayland_shell_allowed_client     = client;
    xwayland_shell_restrict_to_client = (client != NULL);
}

static void wayland_xwayland_shell_set_restricted(bool restricted) {
    xwayland_shell_restrict_to_client = restricted;

    if (!restricted) {
        xwayland_shell_allowed_client = NULL;
    }
}

static void wayland_xwayland_surface_destroy_handler(struct wl_resource *resource) {
    Wayland_Xwayland_Surface *xwayland_surface = wl_resource_get_user_data(resource);

    if (xwayland_surface == NULL) return;

    if (xwayland_surface->surface != NULL) {
        if (xwayland_surface->surface->xwayland_surface == xwayland_surface) {
            xwayland_surface->surface->xwayland_surface = NULL;
        }

        if (xwayland_surface->surface->role_object == xwayland_surface) {
            xwayland_surface->surface->role_object = NULL;
        }

        xwayland_surface->surface = NULL;
    }

    xwayland_surface->window = NULL;
    wl_list_remove(&xwayland_surface->link);
    memory_free(default_allocator, xwayland_surface);
}

static void wayland_xwayland_surface_set_serial_request(struct wl_client *client, struct wl_resource *resource, uint32_t serial_lo, uint32_t serial_hi) {
    UNUSED(client);

    Wayland_Xwayland_Surface *xwayland_surface = wl_resource_get_user_data(resource);

    if (xwayland_surface == NULL) return;

    u64 serial = ((u64)serial_hi << 32) | (u64)serial_lo;

    if (serial == 0) {
        wl_resource_post_error(resource, XWAYLAND_SURFACE_V1_ERROR_INVALID_SERIAL, "xwayland_surface_v1 serial must not be zero");
        return;
    }

    if (xwayland_surface->surface == NULL) return;

    xwayland_surface->surface->pending.has_xwayland_serial_update = true;
    xwayland_surface->surface->pending.xwayland_serial            = serial;
}

static void wayland_xwayland_surface_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static const struct xwayland_surface_v1_interface wayland_xwayland_surface_implementation = {
    .set_serial = wayland_xwayland_surface_set_serial_request,
    .destroy    = wayland_xwayland_surface_destroy_request,
};

bool wayland_xwayland_surface_handle_commit(Wayland_Surface *surface, Wayland_Surface_State *state) {
    if (surface == NULL || state == NULL || !state->has_xwayland_serial_update) {
        return true;
    }

    u64 serial                        = state->xwayland_serial;
    state->has_xwayland_serial_update = false;

    if (surface->has_xwayland_serial) {
        struct wl_resource *error_resource = (surface->xwayland_surface != NULL && surface->xwayland_surface->resource != NULL)
                                                 ? surface->xwayland_surface->resource
                                                 : surface->resource;

        if (error_resource != NULL) {
            wl_resource_post_error(error_resource, XWAYLAND_SURFACE_V1_ERROR_ALREADY_ASSOCIATED, "wl_surface already has a committed xwayland serial");
        }

        return false;
    }

    surface->has_xwayland_serial = true;
    surface->xwayland_serial     = serial;

    if (surface->xwayland_surface != NULL) {
        surface->xwayland_surface->has_committed_serial = true;
        surface->xwayland_surface->serial               = serial;
    }

    xwayland_handle_surface_serial_committed(surface, serial);
    return true;
}

void wayland_xwayland_surface_handle_surface_destroy(Wayland_Surface *surface) {
    if (surface == NULL) return;

    xwayland_handle_surface_destroyed(surface);

    if (surface->xwayland_surface != NULL) {
        Wayland_Xwayland_Surface *xwayland_surface = surface->xwayland_surface;
        surface->xwayland_surface                  = NULL;

        if (surface->role_object == xwayland_surface) {
            surface->role_object = NULL;
        }

        xwayland_surface->surface = NULL;
        xwayland_surface->window  = NULL;
    }
}

static void wayland_xwayland_shell_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_xwayland_shell_get_xwayland_surface_request(struct wl_client *client, struct wl_resource *resource, uint32_t identifier, struct wl_resource *surface_resource) {
    if (surface_resource == NULL) return;

    Wayland_Surface *surface = wl_resource_get_user_data(surface_resource);

    if (surface == NULL) return;

    if (surface->xwayland_surface != NULL ||
        surface->xdg_surface != NULL ||
        (surface->role != WAYLAND_SURFACE_ROLE_NONE && surface->role != WAYLAND_SURFACE_ROLE_XWAYLAND)) {
        wl_resource_post_error(resource, XWAYLAND_SHELL_V1_ERROR_ROLE, "given wl_surface already has a role or xwayland_surface_v1");
        return;
    }

    uint32_t version                    = wl_resource_get_version(resource);
    struct wl_resource *child_resource  = wl_resource_create(client, &xwayland_surface_v1_interface, version, identifier);

    if (child_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Xwayland_Surface *xwayland_surface = memory_allocate(default_allocator, sizeof(Wayland_Xwayland_Surface));
    xwayland_surface->resource                 = child_resource;
    xwayland_surface->surface                  = surface;
    xwayland_surface->has_committed_serial     = surface->has_xwayland_serial;
    xwayland_surface->serial                   = surface->xwayland_serial;
    xwayland_surface->window                   = NULL;

    surface->role             = WAYLAND_SURFACE_ROLE_XWAYLAND;
    surface->role_object      = xwayland_surface;
    surface->xwayland_surface = xwayland_surface;

    wl_list_insert(&wayland_state->xwayland_surfaces, &xwayland_surface->link);
    wl_resource_set_implementation(child_resource, &wayland_xwayland_surface_implementation, xwayland_surface, wayland_xwayland_surface_destroy_handler);
}

static const struct xwayland_shell_v1_interface wayland_xwayland_shell_implementation = {
    .destroy              = wayland_xwayland_shell_destroy_request,
    .get_xwayland_surface = wayland_xwayland_shell_get_xwayland_surface_request,
};

static void wayland_xwayland_shell_bind(struct wl_client *client, void *data, uint32_t version, uint32_t identifier) {
    UNUSED(data);

    if (!wayland_xwayland_shell_client_is_allowed(client)) {
        wl_client_post_implementation_error(client, "xwayland_shell_v1 may only be bound by Xwayland");
        return;
    }

    uint32_t bound_version       = MIN(version, 1U);
    struct wl_resource *resource = wl_resource_create(client, &xwayland_shell_v1_interface, bound_version, identifier);

    if (resource == NULL) {
        wl_client_post_no_memory(client);
        return;
    }

    wl_resource_set_implementation(resource, &wayland_xwayland_shell_implementation, NULL, NULL);
}

bool wayland_xwayland_shell_initialize(void) {
    if (wayland_state->display == NULL) return false;

    xwayland_shell_allowed_client     = NULL;
    xwayland_shell_restrict_to_client = false;

    wl_display_set_global_filter(wayland_state->display, wayland_xwayland_shell_global_filter, wayland_state);

    wayland_state->xwayland_shell_global = wl_global_create(wayland_state->display,
                                                            &xwayland_shell_v1_interface,
                                                            1,
                                                            NULL,
                                                            wayland_xwayland_shell_bind);
    return wayland_state->xwayland_shell_global != NULL;
}

void wayland_xwayland_shell_shutdown(void) {
    if (wayland_state == NULL) return;

    if (wayland_state->xwayland_shell_global != NULL) {
        wl_global_destroy(wayland_state->xwayland_shell_global);
        wayland_state->xwayland_shell_global = NULL;
    }

    xwayland_shell_allowed_client     = NULL;
    xwayland_shell_restrict_to_client = false;
}
