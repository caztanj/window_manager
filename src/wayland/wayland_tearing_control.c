static void wayland_tearing_control_destroy_handler(struct wl_resource *resource) {
    Wayland_Tearing_Control *tearing_control = wl_resource_get_user_data(resource);

    if (tearing_control == NULL) return;

    if (tearing_control->surface != NULL) {
        tearing_control->surface->pending.has_tearing_hint_update = true;
        tearing_control->surface->pending.tearing_hint            = WP_TEARING_CONTROL_V1_PRESENTATION_HINT_VSYNC;

        if (tearing_control->surface->tearing_control == tearing_control) {
            tearing_control->surface->tearing_control = NULL;
        }
    }

    memory_free(default_allocator, tearing_control);
}

static void wayland_tearing_control_set_presentation_hint_request(struct wl_client *client, struct wl_resource *resource, uint32_t hint) {
    UNUSED(client);

    Wayland_Tearing_Control *tearing_control = wl_resource_get_user_data(resource);

    if (tearing_control == NULL || tearing_control->surface == NULL) return;

    u32 normalized_hint = (hint == WP_TEARING_CONTROL_V1_PRESENTATION_HINT_ASYNC)
        ? WP_TEARING_CONTROL_V1_PRESENTATION_HINT_ASYNC
        : WP_TEARING_CONTROL_V1_PRESENTATION_HINT_VSYNC;

    tearing_control->surface->pending.has_tearing_hint_update = true;
    tearing_control->surface->pending.tearing_hint            = normalized_hint;
}

static void wayland_tearing_control_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static const struct wp_tearing_control_v1_interface wayland_tearing_control_implementation = {
    .set_presentation_hint = wayland_tearing_control_set_presentation_hint_request,
    .destroy               = wayland_tearing_control_destroy_request,
};

static void wayland_tearing_control_manager_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_tearing_control_manager_get_tearing_control_request(struct wl_client *client, struct wl_resource *resource, uint32_t tearing_control_identifier, struct wl_resource *surface_resource) {
    Wayland_Surface *surface = wl_resource_get_user_data(surface_resource);

    if (surface == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    if (surface->tearing_control != NULL) {
        wl_resource_post_error(resource, WP_TEARING_CONTROL_MANAGER_V1_ERROR_TEARING_CONTROL_EXISTS, "wl_surface already has a wp_tearing_control_v1 object");
        return;
    }

    uint32_t version                             = wl_resource_get_version(resource);
    struct wl_resource *tearing_control_resource = wl_resource_create(client, &wp_tearing_control_v1_interface, version, tearing_control_identifier);

    if (tearing_control_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Tearing_Control *tearing_control = memory_allocate(default_allocator, sizeof(Wayland_Tearing_Control));
    tearing_control->resource                = tearing_control_resource;
    tearing_control->surface                 = surface;
    surface->tearing_control                 = tearing_control;

    wl_resource_set_implementation(tearing_control_resource, &wayland_tearing_control_implementation, tearing_control, wayland_tearing_control_destroy_handler);
}

static const struct wp_tearing_control_manager_v1_interface wayland_tearing_control_manager_implementation = {
    .destroy             = wayland_tearing_control_manager_destroy_request,
    .get_tearing_control = wayland_tearing_control_manager_get_tearing_control_request,
};

static void wayland_tearing_control_manager_bind(struct wl_client *client, void *data, uint32_t version, uint32_t identifier) {
    UNUSED(data);

    uint32_t bound_version       = MIN(version, 1U);
    struct wl_resource *resource = wl_resource_create(client, &wp_tearing_control_manager_v1_interface, bound_version, identifier);

    if (resource == NULL) {
        wl_client_post_no_memory(client);
        return;
    }

    wl_resource_set_implementation(resource, &wayland_tearing_control_manager_implementation, NULL, NULL);
}

static bool wayland_tearing_control_surface_tree_wants_async(const Wayland_Surface *surface, int depth) {
    if (surface == NULL || !surface->mapped || depth > 32) {
        return false;
    }

    if (surface->current_tearing_hint == WP_TEARING_CONTROL_V1_PRESENTATION_HINT_ASYNC) {
        return true;
    }

    Wayland_Subsurface *subsurface = NULL;

    wl_list_for_each(subsurface, &surface->subsurfaces_above, link) {
        if (wayland_tearing_control_surface_tree_wants_async(subsurface->surface, depth + 1)) {
            return true;
        }
    }

    wl_list_for_each(subsurface, &surface->subsurfaces_below, link) {
        if (wayland_tearing_control_surface_tree_wants_async(subsurface->surface, depth + 1)) {
            return true;
        }
    }

    return false;
}

bool wayland_tearing_control_resolve_for_output(Output *output) {
    if (session_is_locked() || launcher_is_open()) {
        return false;
    }

    int active_workspace_index = window_state->active_workspace_index;

    for (int i = 0; i < window_state->windows.count; i++) {
        Managed_Window *window = window_state->windows.data[i];

        if (!window->mapped || window->workspace_index != active_workspace_index || window->mode != WINDOW_MODE_FULLSCREEN) {
            continue;
        }

        if (window->fullscreen_output != NULL && output != NULL && window->fullscreen_output != output) {
            continue;
        }

        return wayland_tearing_control_surface_tree_wants_async(window->surface, 0);
    }

    return false;
}

bool wayland_tearing_control_initialize(void) {
    if (wayland_state->display == NULL) return false;

    wayland_state->tearing_control_manager_global = wl_global_create(wayland_state->display, &wp_tearing_control_manager_v1_interface, 1, NULL, wayland_tearing_control_manager_bind);
    return wayland_state->tearing_control_manager_global != NULL;
}

void wayland_tearing_control_shutdown(void) {
    if (wayland_state == NULL) return;

    if (wayland_state->tearing_control_manager_global != NULL) {
        wl_global_destroy(wayland_state->tearing_control_manager_global);
        wayland_state->tearing_control_manager_global = NULL;
    }
}
