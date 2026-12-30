static void wayland_content_type_destroy_handler(struct wl_resource *resource) {
    Wayland_Content_Type *content_type = wl_resource_get_user_data(resource);

    if (content_type == NULL) return;

    if (content_type->surface != NULL) {
        content_type->surface->pending.has_content_type_update = true;
        content_type->surface->pending.content_type            = WP_CONTENT_TYPE_V1_TYPE_NONE;

        if (content_type->surface->content_type == content_type) {
            content_type->surface->content_type = NULL;
        }
    }

    memory_free(default_allocator, content_type);
}

static void wayland_content_type_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_content_type_set_content_type_request(struct wl_client *client, struct wl_resource *resource, uint32_t content_type_value) {
    UNUSED(client);

    Wayland_Content_Type *content_type = wl_resource_get_user_data(resource);

    if (content_type == NULL || content_type->surface == NULL) return;

    u32 normalized_type = WP_CONTENT_TYPE_V1_TYPE_NONE;

    if (content_type_value <= WP_CONTENT_TYPE_V1_TYPE_GAME) {
        normalized_type = content_type_value;
    }

    content_type->surface->pending.has_content_type_update = true;
    content_type->surface->pending.content_type            = normalized_type;
}

static const struct wp_content_type_v1_interface wayland_content_type_implementation = {
    .destroy          = wayland_content_type_destroy_request,
    .set_content_type = wayland_content_type_set_content_type_request,
};

static void wayland_content_type_manager_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_content_type_manager_get_surface_content_type_request(struct wl_client *client, struct wl_resource *resource, uint32_t content_type_identifier, struct wl_resource *surface_resource) {
    Wayland_Surface *surface = wl_resource_get_user_data(surface_resource);

    if (surface == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    if (surface->content_type != NULL) {
        wl_resource_post_error(resource, WP_CONTENT_TYPE_MANAGER_V1_ERROR_ALREADY_CONSTRUCTED, "wl_surface already has a wp_content_type_v1 object");
        return;
    }

    uint32_t version                          = wl_resource_get_version(resource);
    struct wl_resource *content_type_resource = wl_resource_create(client, &wp_content_type_v1_interface, version, content_type_identifier);

    if (content_type_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Content_Type *content_type = memory_allocate(default_allocator, sizeof(Wayland_Content_Type));
    content_type->resource             = content_type_resource;
    content_type->surface              = surface;
    surface->content_type              = content_type;

    wl_resource_set_implementation(content_type_resource, &wayland_content_type_implementation, content_type, wayland_content_type_destroy_handler);
}

static const struct wp_content_type_manager_v1_interface wayland_content_type_manager_implementation = {
    .destroy                  = wayland_content_type_manager_destroy_request,
    .get_surface_content_type = wayland_content_type_manager_get_surface_content_type_request,
};

static void wayland_content_type_manager_bind(struct wl_client *client, void *data, uint32_t version, uint32_t identifier) {
    UNUSED(data);

    uint32_t bound_version       = MIN(version, 1U);
    struct wl_resource *resource = wl_resource_create(client, &wp_content_type_manager_v1_interface, bound_version, identifier);

    if (resource == NULL) {
        wl_client_post_no_memory(client);
        return;
    }

    wl_resource_set_implementation(resource, &wayland_content_type_manager_implementation, NULL, NULL);
}

static u32 wayland_content_type_resolve_surface_tree(const Wayland_Surface *surface, int depth) {
    if (surface == NULL || !surface->mapped || depth > 32) {
        return WP_CONTENT_TYPE_V1_TYPE_NONE;
    }

    if (surface->current_content_type != WP_CONTENT_TYPE_V1_TYPE_NONE) {
        return surface->current_content_type;
    }

    Wayland_Subsurface *subsurface = NULL;

    wl_list_for_each(subsurface, &surface->subsurfaces_above, link) {
        u32 child_type = wayland_content_type_resolve_surface_tree(subsurface->surface, depth + 1);

        if (child_type != WP_CONTENT_TYPE_V1_TYPE_NONE) {
            return child_type;
        }
    }

    wl_list_for_each(subsurface, &surface->subsurfaces_below, link) {
        u32 child_type = wayland_content_type_resolve_surface_tree(subsurface->surface, depth + 1);

        if (child_type != WP_CONTENT_TYPE_V1_TYPE_NONE) {
            return child_type;
        }
    }

    return WP_CONTENT_TYPE_V1_TYPE_NONE;
}

u32 wayland_content_type_resolve_for_output(Output *output) {
    if (session_is_locked()) {
        if (wayland_session_lock_is_locked()) {
            return wayland_content_type_resolve_surface_tree(wayland_session_lock_get_mapped_surface_for_output(output), 0);
        }

        return WP_CONTENT_TYPE_V1_TYPE_NONE;
    }

    if (launcher_is_open()) {
        return WP_CONTENT_TYPE_V1_TYPE_NONE;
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

        return wayland_content_type_resolve_surface_tree(window->surface, 0);
    }

    Managed_Window *focused = window_get_focused();

    if (focused != NULL && focused->mapped && focused->workspace_index == active_workspace_index) {
        u32 focused_type = wayland_content_type_resolve_surface_tree(focused->surface, 0);

        if (focused_type != WP_CONTENT_TYPE_V1_TYPE_NONE) {
            return focused_type;
        }
    }

    u32 resolved_type = WP_CONTENT_TYPE_V1_TYPE_NONE;

    for (int i = 0; i < window_state->windows.count; i++) {
        Managed_Window *window = window_state->windows.data[i];

        if (!window->mapped || window->workspace_index != active_workspace_index) {
            continue;
        }

        u32 window_type = wayland_content_type_resolve_surface_tree(window->surface, 0);

        if (window_type == WP_CONTENT_TYPE_V1_TYPE_NONE) {
            continue;
        }

        if (resolved_type == WP_CONTENT_TYPE_V1_TYPE_NONE) {
            resolved_type = window_type;
        } else if (resolved_type != window_type) {
            return WP_CONTENT_TYPE_V1_TYPE_NONE;
        }
    }

    return resolved_type;
}

bool wayland_content_type_initialize(void) {
    if (wayland_state->display == NULL) return false;

    wayland_state->content_type_manager_global = wl_global_create(wayland_state->display, &wp_content_type_manager_v1_interface, 1, NULL, wayland_content_type_manager_bind);
    return wayland_state->content_type_manager_global != NULL;
}

void wayland_content_type_shutdown(void) {
    if (wayland_state->content_type_manager_global != NULL) {
        wl_global_destroy(wayland_state->content_type_manager_global);
        wayland_state->content_type_manager_global = NULL;
    }
}
