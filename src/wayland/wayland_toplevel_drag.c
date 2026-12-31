static Wayland_Xdg_Toplevel_Drag *wayland_toplevel_drag_get_active_drag(void);

bool wayland_toplevel_drag_is_active(const Wayland_Xdg_Toplevel_Drag *drag) {
    return drag != NULL &&
           drag->started &&
           !drag->ended &&
           wayland_state != NULL &&
           wayland_state->drag_active &&
           drag->data_source != NULL &&
           wayland_state->drag_source == drag->data_source;
}

static Wayland_Xdg_Toplevel_Drag *wayland_toplevel_drag_get_active_drag(void) {
    if (wayland_state == NULL || !wayland_state->drag_active || wayland_state->drag_source == NULL) {
        return NULL;
    }

    Wayland_Xdg_Toplevel_Drag *drag = wayland_state->drag_source->toplevel_drag;

    return wayland_toplevel_drag_is_active(drag) ? drag : NULL;
}

Managed_Window *wayland_toplevel_drag_get_active_window(void) {
    Wayland_Xdg_Toplevel_Drag *drag = wayland_toplevel_drag_get_active_drag();

    if (drag == NULL || drag->attached_toplevel == NULL || drag->attached_toplevel->window == NULL ||
        !drag->attached_toplevel->window->mapped) {
        return NULL;
    }

    return drag->attached_toplevel->window;
}

static void wayland_toplevel_drag_compute_window_size(const Managed_Window *window, int border_width, int *output_width, int *output_height) {
    int width  = 0;
    int height = 0;

    if (window->floating_geometry_initialized &&
        window->saved_floating_geometry.width > 0 &&
        window->saved_floating_geometry.height > 0) {
        width  = window->saved_floating_geometry.width;
        height = window->saved_floating_geometry.height;
    } else if (window->surface != NULL) {
        int effective_width  = window->surface->has_window_geometry ? window->surface->window_geometry.width : window->surface->width;
        int effective_height = window->surface->has_window_geometry ? window->surface->window_geometry.height : window->surface->height;

        if (effective_width > 0 && effective_height > 0) {
            width  = effective_width + border_width * 2;
            height = effective_height + border_width * 2;
        }
    }

    if (width <= 0 || height <= 0) {
        width  = MAX(64, window->logical_geometry.width);
        height = MAX(64, window->logical_geometry.height);
    }

    window_clamp_floating_size(window, width, height, output_width, output_height);
}

static void wayland_toplevel_drag_position_window(Wayland_Xdg_Toplevel_Drag *drag, float64 pointer_x, float64 pointer_y) {
    if (drag == NULL || drag->attached_toplevel == NULL || drag->attached_toplevel->window == NULL) {
        return;
    }

    Managed_Window *window = drag->attached_toplevel->window;
    int border_width       = settings.border_width;
    int width              = 0;
    int height             = 0;

    wayland_toplevel_drag_compute_window_size(window, border_width, &width, &height);

    int target_x = (int)pointer_x - drag->x_offset - border_width;
    int target_y = (int)pointer_y - drag->y_offset - border_width;

    window->saved_floating_geometry = (Rectangle_Integer) {
        .x      = target_x,
        .y      = target_y,
        .width  = width,
        .height = height,
    };
    window->logical_geometry                = window->saved_floating_geometry;
    window->floating_geometry_initialized   = true;
    window->visual_geometry                 = rectangle_float_from_integer(window->logical_geometry);
    window->has_visual_geometry_initialized = true;

    if (window->toplevel != NULL) {
        wayland_xdg_reconstrain_reactive_popups_for_toplevel(window->toplevel);
    }

    wayland_image_copy_capture_mark_all_dirty();
    backend_schedule_all_outputs();
}

static void wayland_toplevel_drag_activate_window(Wayland_Xdg_Toplevel_Drag *drag) {
    if (drag == NULL || drag->attached_toplevel == NULL || drag->attached_toplevel->window == NULL ||
        !drag->attached_toplevel->window->mapped) {
        return;
    }

    Managed_Window *window = drag->attached_toplevel->window;
    bool mode_changed      = (window->mode != WINDOW_MODE_FLOATING);

    if (mode_changed) {
        if (!window->floating_geometry_initialized) {
            int width  = 0;
            int height = 0;

            wayland_toplevel_drag_compute_window_size(window, settings.border_width, &width, &height);
            window->saved_floating_geometry.width  = width;
            window->saved_floating_geometry.height = height;
            window->floating_geometry_initialized  = true;
        }

        window->fullscreen_output = NULL;
        window->mode              = WINDOW_MODE_FLOATING;

        Output *output = backend_get_primary_output();

        if (output != NULL) {
            layout_arrange_workspace(output, window->workspace_index);
        }
    }

    window->workspace_index = window_state->active_workspace_index;
    window_raise_with_descendants(window);

    float32 pointer_x = 0.0f;
    float32 pointer_y = 0.0f;

    input_get_pointer_position(&pointer_x, &pointer_y);
    wayland_toplevel_drag_position_window(drag, (float64)pointer_x, (float64)pointer_y);
    window_send_configure(window, window->id == window_state->focused_window_id, mode_changed);
}

void wayland_toplevel_drag_handle_drag_started(Wayland_Data_Source *source) {
    if (source == NULL || source->toplevel_drag == NULL) return;

    Wayland_Xdg_Toplevel_Drag *drag = source->toplevel_drag;
    drag->started                   = true;
    drag->ended                     = false;

    if (drag->attached_toplevel != NULL && drag->attached_toplevel->window != NULL &&
        drag->attached_toplevel->window->mapped) {
        wayland_toplevel_drag_activate_window(drag);
    }
}

void wayland_toplevel_drag_handle_motion(float64 pointer_x, float64 pointer_y) {
    Wayland_Xdg_Toplevel_Drag *drag = wayland_toplevel_drag_get_active_drag();

    if (drag == NULL || drag->attached_toplevel == NULL || drag->attached_toplevel->window == NULL ||
        !drag->attached_toplevel->window->mapped) {
        return;
    }

    wayland_toplevel_drag_position_window(drag, pointer_x, pointer_y);
}

void wayland_toplevel_drag_handle_drag_ended(Wayland_Data_Source *source, bool drop_accepted) {
    if (source == NULL || source->toplevel_drag == NULL) return;

    Wayland_Xdg_Toplevel_Drag *drag = source->toplevel_drag;
    Wayland_Xdg_Toplevel *toplevel  = drag->attached_toplevel;

    drag->ended             = true;
    drag->attached_toplevel = NULL;

    if (toplevel != NULL && toplevel->active_drag == drag) {
        toplevel->active_drag = NULL;
    }

    if (!drop_accepted && toplevel != NULL && toplevel->window != NULL && toplevel->window->mapped) {
        window_focus(toplevel->window);
        backend_schedule_all_outputs();
    }
}

void wayland_toplevel_drag_handle_data_source_destroyed(Wayland_Data_Source *source) {
    if (source == NULL || source->toplevel_drag == NULL) return;

    Wayland_Xdg_Toplevel_Drag *drag = source->toplevel_drag;
    Wayland_Xdg_Toplevel *toplevel  = drag->attached_toplevel;

    drag->data_source       = NULL;
    drag->ended             = true;
    drag->attached_toplevel = NULL;

    if (toplevel != NULL && toplevel->active_drag == drag) {
        toplevel->active_drag = NULL;
    }

    source->toplevel_drag                  = NULL;
    source->toplevel_drag_manager_resource = NULL;
}

void wayland_toplevel_drag_handle_window_mapped(Managed_Window *window) {
    if (window == NULL || window->toplevel == NULL || window->toplevel->active_drag == NULL) {
        return;
    }

    Wayland_Xdg_Toplevel_Drag *drag = window->toplevel->active_drag;

    if (!wayland_toplevel_drag_is_active(drag)) return;

    window->mode                          = WINDOW_MODE_FLOATING;
    window->fullscreen_output             = NULL;
    window->floating_geometry_initialized = false;

    window_raise_with_descendants(window);

    float32 pointer_x = 0.0f;
    float32 pointer_y = 0.0f;

    input_get_pointer_position(&pointer_x, &pointer_y);
    wayland_toplevel_drag_position_window(drag, (float64)pointer_x, (float64)pointer_y);
}

void wayland_toplevel_drag_handle_toplevel_destroyed(Wayland_Xdg_Toplevel *toplevel) {
    if (toplevel == NULL || toplevel->active_drag == NULL) return;

    Wayland_Xdg_Toplevel_Drag *drag = toplevel->active_drag;

    if (drag->attached_toplevel == toplevel) {
        drag->attached_toplevel = NULL;
    }

    toplevel->active_drag = NULL;
}

void wayland_toplevel_drag_handle_window_unmapped(Managed_Window *window) {
    if (window != NULL && window->toplevel != NULL) {
        wayland_toplevel_drag_handle_toplevel_destroyed(window->toplevel);
    }
}

static void wayland_toplevel_drag_destroy_handler(struct wl_resource *resource) {
    Wayland_Xdg_Toplevel_Drag *drag = wl_resource_get_user_data(resource);

    if (drag == NULL) return;

    if (drag->attached_toplevel != NULL && drag->attached_toplevel->active_drag == drag) {
        drag->attached_toplevel->active_drag = NULL;
        drag->attached_toplevel              = NULL;
    }

    if (drag->data_source != NULL && drag->data_source->toplevel_drag == drag) {
        drag->data_source->toplevel_drag = NULL;
    }

    wl_list_remove(&drag->link);
    memory_free(default_allocator, drag);
}

static void wayland_toplevel_drag_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);

    Wayland_Xdg_Toplevel_Drag *drag = wl_resource_get_user_data(resource);

    if (drag != NULL && drag->started && !drag->ended) {
        wl_resource_post_error(resource, XDG_TOPLEVEL_DRAG_V1_ERROR_ONGOING_DRAG, "cannot destroy xdg_toplevel_drag_v1 while drag is ongoing");
        return;
    }

    wl_resource_destroy(resource);
}

static void wayland_toplevel_drag_attach_request(struct wl_client *client, struct wl_resource *resource, struct wl_resource *toplevel_resource, int32_t x_offset, int32_t y_offset) {
    UNUSED(client);

    Wayland_Xdg_Toplevel_Drag *drag = wl_resource_get_user_data(resource);

    if (drag == NULL || drag->ended) return;

    if (drag->attached_toplevel != NULL) {
        wl_resource_post_error(resource, XDG_TOPLEVEL_DRAG_V1_ERROR_TOPLEVEL_ATTACHED, "a toplevel is already attached to this drag");
        return;
    }

    Wayland_Xdg_Toplevel *toplevel = (toplevel_resource != NULL) ? wl_resource_get_user_data(toplevel_resource) : NULL;

    if (toplevel == NULL) return;

    if (toplevel->active_drag != NULL && toplevel->active_drag != drag) {
        wayland_toplevel_drag_handle_toplevel_destroyed(toplevel);
    }

    drag->attached_toplevel = toplevel;
    drag->x_offset          = x_offset;
    drag->y_offset          = y_offset;
    toplevel->active_drag   = drag;

    if (wayland_toplevel_drag_is_active(drag) && toplevel->window != NULL && toplevel->window->mapped) {
        wayland_toplevel_drag_activate_window(drag);
    }
}

static const struct xdg_toplevel_drag_v1_interface wayland_toplevel_drag_implementation = {
    .destroy = wayland_toplevel_drag_destroy_request,
    .attach  = wayland_toplevel_drag_attach_request,
};

static void wayland_toplevel_drag_manager_destroy_handler(struct wl_resource *resource) {
    if (wayland_state == NULL) return;

    Wayland_Data_Source *source = NULL;

    wl_list_for_each(source, &wayland_state->data_sources, link) {
        if (source->toplevel_drag_manager_resource == resource) {
            source->toplevel_drag_manager_resource = NULL;
        }
    }
}

static void wayland_toplevel_drag_manager_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_toplevel_drag_manager_get_drag_request(struct wl_client *client, struct wl_resource *resource, uint32_t drag_identifier, struct wl_resource *data_source_resource) {
    Wayland_Data_Source *source = (data_source_resource != NULL) ? wl_resource_get_user_data(data_source_resource) : NULL;

    if (source == NULL ||
        source->used_for_toplevel_drag ||
        source->used_for_selection ||
        (source->used_for_drag && wayland_state->drag_source != source)) {
        wl_resource_post_error(resource, XDG_TOPLEVEL_DRAG_MANAGER_V1_ERROR_INVALID_SOURCE, "data_source is invalid or already used for toplevel drag");
        return;
    }

    uint32_t version                  = wl_resource_get_version(resource);
    struct wl_resource *drag_resource = wl_resource_create(client, &xdg_toplevel_drag_v1_interface, version, drag_identifier);

    if (drag_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Xdg_Toplevel_Drag *drag = memory_allocate(default_allocator, sizeof(Wayland_Xdg_Toplevel_Drag));
    drag->resource                  = drag_resource;
    drag->data_source               = source;
    drag->started                   = (wayland_state->drag_active && wayland_state->drag_source == source);
    drag->ended                     = false;

    source->used_for_toplevel_drag         = true;
    source->toplevel_drag                  = drag;
    source->toplevel_drag_manager_resource = resource;

    wl_list_insert(&wayland_state->toplevel_drags, &drag->link);
    wl_resource_set_implementation(drag_resource, &wayland_toplevel_drag_implementation, drag, wayland_toplevel_drag_destroy_handler);
}

static const struct xdg_toplevel_drag_manager_v1_interface wayland_toplevel_drag_manager_implementation = {
    .destroy               = wayland_toplevel_drag_manager_destroy_request,
    .get_xdg_toplevel_drag = wayland_toplevel_drag_manager_get_drag_request,
};

static void wayland_toplevel_drag_manager_bind(struct wl_client *client, void *data, uint32_t version, uint32_t identifier) {
    UNUSED(data);

    uint32_t bound_version       = MIN(version, 1U);
    struct wl_resource *resource = wl_resource_create(client, &xdg_toplevel_drag_manager_v1_interface, bound_version, identifier);

    if (resource == NULL) {
        wl_client_post_no_memory(client);
        return;
    }

    wl_resource_set_implementation(resource, &wayland_toplevel_drag_manager_implementation, NULL, wayland_toplevel_drag_manager_destroy_handler);
}

bool wayland_toplevel_drag_initialize(void) {
    if (wayland_state->display == NULL) return false;

    wayland_state->xdg_toplevel_drag_manager_global = wl_global_create(wayland_state->display,
                                                                       &xdg_toplevel_drag_manager_v1_interface,
                                                                       1,
                                                                       NULL,
                                                                       wayland_toplevel_drag_manager_bind);
    return wayland_state->xdg_toplevel_drag_manager_global != NULL;
}

void wayland_toplevel_drag_shutdown(void) {
    if (wayland_state == NULL) return;

    if (wayland_state->xdg_toplevel_drag_manager_global != NULL) {
        wl_global_destroy(wayland_state->xdg_toplevel_drag_manager_global);
        wayland_state->xdg_toplevel_drag_manager_global = NULL;
    }
}
