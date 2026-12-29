void input_begin_interactive_move(Managed_Window *window);
void input_begin_interactive_resize(Managed_Window *window);

static void wayland_xdg_surface_send_configure_with_serial(Wayland_Xdg_Surface *xdg_surface) {
    if (xdg_surface == NULL || xdg_surface->resource == NULL) return;

    u32 serial = wayland_next_serial();
    xdg_surface->pending_configure_serial = serial;
    xdg_surface_send_configure(xdg_surface->resource, serial);
}

void wayland_xdg_toplevel_send_configure_for_window(Managed_Window *window, bool activated) {
    if (window == NULL || window->toplevel == NULL || window->toplevel->xdg_surface == NULL) return;

    Wayland_Xdg_Toplevel *toplevel   = window->toplevel;
    Wayland_Xdg_Surface *xdg_surface = toplevel->xdg_surface;

    if (toplevel->resource == NULL || xdg_surface->resource == NULL) return;

    int border_width   = (window->mode == WINDOW_MODE_FULLSCREEN) ? 0 : settings.border_width;
    int content_width  = MAX(0, window->logical_geometry.width - border_width * 2);
    int content_height = MAX(0, window->logical_geometry.height - border_width * 2);

    u32 state_mask = 0;

    if (activated) state_mask |= (1U << XDG_TOPLEVEL_STATE_ACTIVATED);
    if (window->mode == WINDOW_MODE_FULLSCREEN) state_mask |= (1U << XDG_TOPLEVEL_STATE_FULLSCREEN);

    if (window->mode == WINDOW_MODE_TILED) {
        state_mask |= (1U << XDG_TOPLEVEL_STATE_TILED_LEFT);
        state_mask |= (1U << XDG_TOPLEVEL_STATE_TILED_RIGHT);
        state_mask |= (1U << XDG_TOPLEVEL_STATE_TILED_TOP);
        state_mask |= (1U << XDG_TOPLEVEL_STATE_TILED_BOTTOM);
    }

    if (xdg_surface->configured &&
        toplevel->last_configured_width == content_width &&
        toplevel->last_configured_height == content_height &&
        toplevel->last_configured_states == state_mask) {
        return;
    }

    struct wl_array states;
    wl_array_init(&states);

    if (activated) {
        u32 *entry = wl_array_add(&states, sizeof(u32));
        if (entry != NULL) *entry = XDG_TOPLEVEL_STATE_ACTIVATED;
    }

    if (window->mode == WINDOW_MODE_FULLSCREEN) {
        u32 *entry = wl_array_add(&states, sizeof(u32));
        if (entry != NULL) *entry = XDG_TOPLEVEL_STATE_FULLSCREEN;
    }

    if (window->mode == WINDOW_MODE_TILED) {
        u32 tiled_states[4] = {
            XDG_TOPLEVEL_STATE_TILED_LEFT,
            XDG_TOPLEVEL_STATE_TILED_RIGHT,
            XDG_TOPLEVEL_STATE_TILED_TOP,
            XDG_TOPLEVEL_STATE_TILED_BOTTOM,
        };

        for (int i = 0; i < 4; i++) {
            u32 *entry = wl_array_add(&states, sizeof(u32));
            if (entry != NULL) *entry = tiled_states[i];
        }
    }

    xdg_toplevel_send_configure(toplevel->resource, content_width, content_height, &states);
    wl_array_release(&states);

    toplevel->last_configured_width  = content_width;
    toplevel->last_configured_height = content_height;
    toplevel->last_configured_states = state_mask;

    xdg_surface->configured = true;
    wayland_xdg_surface_send_configure_with_serial(xdg_surface);
}

void wayland_xdg_toplevel_send_close(Wayland_Xdg_Toplevel *toplevel) {
    if (toplevel == NULL || toplevel->resource == NULL) return;

    xdg_toplevel_send_close(toplevel->resource);
}

void wayland_xdg_dismiss_popups(void) {
    Wayland_Xdg_Popup *popup = NULL;
    Wayland_Xdg_Popup *temporary_popup = NULL;

    wl_list_for_each_safe(popup, temporary_popup, &wayland_state->xdg_popups, link) {
        if (popup->resource != NULL) {
            xdg_popup_send_popup_done(popup->resource);
            popup->mapped = false;
        }
    }
}

void wayland_xdg_surface_handle_commit(Wayland_Xdg_Surface *xdg_surface) {
    if (xdg_surface == NULL || xdg_surface->surface == NULL) return;

    Wayland_Surface *surface = xdg_surface->surface;

    if (xdg_surface->has_window_geometry) {
        surface->has_window_geometry = true;
        surface->window_geometry     = xdg_surface->window_geometry;
    }

    if (xdg_surface->toplevel != NULL) {
        Wayland_Xdg_Toplevel *toplevel = xdg_surface->toplevel;

        if (!xdg_surface->initial_commit_done) {
            xdg_surface->initial_commit_done = true;

            if (toplevel->window == NULL) {
                window_create(toplevel, surface);
            }

            Output *output = backend_get_primary_output();

            if (output != NULL) {
                if (toplevel->requested_fullscreen) {
                    toplevel->window->mode             = WINDOW_MODE_FULLSCREEN;
                    toplevel->window->logical_geometry = (Rectangle_Integer) {
                        .x      = 0,
                        .y      = 0,
                        .width  = MAX(1, output->width),
                        .height = MAX(1, output->height),
                    };
                } else {
                    Rectangle_Integer work_area = layout_get_usable_work_area(output);
                    int initial_width           = MAX(200, work_area.width - settings.outer_gap * 2);
                    int initial_height          = MAX(150, work_area.height - settings.outer_gap * 2);

                    toplevel->window->logical_geometry = (Rectangle_Integer) {
                        .x      = work_area.x + settings.outer_gap,
                        .y      = work_area.y + settings.outer_gap,
                        .width  = initial_width,
                        .height = initial_height,
                    };
                }
            } else if (toplevel->requested_fullscreen) {
                toplevel->window->mode = WINDOW_MODE_FULLSCREEN;
            }

            wayland_xdg_toplevel_send_configure_for_window(toplevel->window, true);
            return;
        }

        if (surface->mapped && toplevel->window != NULL && !toplevel->window->mapped) {
            window_map(toplevel->window);
        } else if (!surface->mapped && toplevel->window != NULL && toplevel->window->mapped) {
            window_unmap(toplevel->window);
        }
    } else if (xdg_surface->popup != NULL) {
        Wayland_Xdg_Popup *popup = xdg_surface->popup;

        if (!xdg_surface->initial_commit_done) {
            xdg_surface->initial_commit_done = true;
            xdg_popup_send_configure(popup->resource, popup->geometry.x, popup->geometry.y, popup->geometry.width, popup->geometry.height);
            wayland_xdg_surface_send_configure_with_serial(xdg_surface);
            return;
        }

        popup->mapped = surface->mapped;
    }
}

void wayland_xdg_surface_handle_surface_destroy(Wayland_Surface *surface) {
    Wayland_Xdg_Surface *xdg_surface = surface->role_object;

    if (xdg_surface == NULL) return;

    if (xdg_surface->toplevel != NULL && xdg_surface->toplevel->window != NULL) {
        window_destroy(xdg_surface->toplevel->window);
    }

    xdg_surface->surface = NULL;
}

static void wayland_xdg_positioner_destroy_handler(struct wl_resource *resource) {
    Wayland_Xdg_Positioner *positioner = wl_resource_get_user_data(resource);
    memory_free(default_allocator, positioner);
}

static void wayland_xdg_positioner_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_xdg_positioner_set_size_request(struct wl_client *client, struct wl_resource *resource, int32_t width, int32_t height) {
    UNUSED(client);

    Wayland_Xdg_Positioner *positioner = wl_resource_get_user_data(resource);
    positioner->width                  = width;
    positioner->height                 = height;
}

static void wayland_xdg_positioner_set_anchor_rect_request(struct wl_client *client, struct wl_resource *resource, int32_t x, int32_t y, int32_t width, int32_t height) {
    UNUSED(client);

    Wayland_Xdg_Positioner *positioner = wl_resource_get_user_data(resource);
    positioner->anchor_rectangle       = (Rectangle_Integer) { x, y, width, height };
}

static void wayland_xdg_positioner_set_anchor_request(struct wl_client *client, struct wl_resource *resource, uint32_t anchor) {
    UNUSED(client);

    Wayland_Xdg_Positioner *positioner = wl_resource_get_user_data(resource);
    positioner->anchor                 = anchor;
}

static void wayland_xdg_positioner_set_gravity_request(struct wl_client *client, struct wl_resource *resource, uint32_t gravity) {
    UNUSED(client);

    Wayland_Xdg_Positioner *positioner = wl_resource_get_user_data(resource);
    positioner->gravity                = gravity;
}

static void wayland_xdg_positioner_set_constraint_adjustment_request(struct wl_client *client, struct wl_resource *resource, uint32_t constraint_adjustment) {
    UNUSED(client);

    Wayland_Xdg_Positioner *positioner = wl_resource_get_user_data(resource);
    positioner->constraint_adjustment  = constraint_adjustment;
}

static void wayland_xdg_positioner_set_offset_request(struct wl_client *client, struct wl_resource *resource, int32_t x, int32_t y) {
    UNUSED(client);

    Wayland_Xdg_Positioner *positioner = wl_resource_get_user_data(resource);
    positioner->offset_x               = x;
    positioner->offset_y               = y;
}

static void wayland_xdg_positioner_set_reactive_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    UNUSED(resource);
}

static void wayland_xdg_positioner_set_parent_size_request(struct wl_client *client, struct wl_resource *resource, int32_t parent_width, int32_t parent_height) {
    UNUSED(client);
    UNUSED(resource);
    UNUSED(parent_width);
    UNUSED(parent_height);
}

static void wayland_xdg_positioner_set_parent_configure_request(struct wl_client *client, struct wl_resource *resource, uint32_t serial) {
    UNUSED(client);
    UNUSED(resource);
    UNUSED(serial);
}

static const struct xdg_positioner_interface wayland_xdg_positioner_implementation = {
    .destroy                   = wayland_xdg_positioner_destroy_request,
    .set_size                  = wayland_xdg_positioner_set_size_request,
    .set_anchor_rect           = wayland_xdg_positioner_set_anchor_rect_request,
    .set_anchor                = wayland_xdg_positioner_set_anchor_request,
    .set_gravity               = wayland_xdg_positioner_set_gravity_request,
    .set_constraint_adjustment = wayland_xdg_positioner_set_constraint_adjustment_request,
    .set_offset                = wayland_xdg_positioner_set_offset_request,
    .set_reactive              = wayland_xdg_positioner_set_reactive_request,
    .set_parent_size           = wayland_xdg_positioner_set_parent_size_request,
    .set_parent_configure      = wayland_xdg_positioner_set_parent_configure_request,
};

static void wayland_xdg_toplevel_destroy_handler(struct wl_resource *resource) {
    Wayland_Xdg_Toplevel *toplevel = wl_resource_get_user_data(resource);

    if (toplevel == NULL) return;

    if (toplevel->decoration_resource != NULL) {
        wl_resource_set_user_data(toplevel->decoration_resource, NULL);
        toplevel->decoration_resource = NULL;
    }

    if (toplevel->window != NULL) {
        window_destroy(toplevel->window);
        toplevel->window = NULL;
    }

    if (toplevel->xdg_surface != NULL) {
        toplevel->xdg_surface->toplevel = NULL;
    }

    wl_list_remove(&toplevel->link);
    memory_free(default_allocator, toplevel);
}

static void wayland_xdg_toplevel_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_xdg_toplevel_set_parent_request(struct wl_client *client, struct wl_resource *resource, struct wl_resource *parent_resource) {
    UNUSED(client);
    UNUSED(resource);
    UNUSED(parent_resource);
}

static void wayland_xdg_toplevel_set_title_request(struct wl_client *client, struct wl_resource *resource, const char *title) {
    UNUSED(client);

    Wayland_Xdg_Toplevel *toplevel = wl_resource_get_user_data(resource);
    snprintf(toplevel->title, sizeof(toplevel->title), "%s", (title != NULL) ? title : "");
}

static void wayland_xdg_toplevel_set_app_id_request(struct wl_client *client, struct wl_resource *resource, const char *application_id) {
    UNUSED(client);

    Wayland_Xdg_Toplevel *toplevel = wl_resource_get_user_data(resource);
    snprintf(toplevel->application_id, sizeof(toplevel->application_id), "%s", (application_id != NULL) ? application_id : "");
}

static void wayland_xdg_toplevel_show_window_menu_request(struct wl_client *client, struct wl_resource *resource, struct wl_resource *seat_resource, uint32_t serial, int32_t x, int32_t y) {
    UNUSED(client);
    UNUSED(resource);
    UNUSED(seat_resource);
    UNUSED(serial);
    UNUSED(x);
    UNUSED(y);
}

static void wayland_xdg_toplevel_move_request(struct wl_client *client, struct wl_resource *resource, struct wl_resource *seat_resource, uint32_t serial) {
    UNUSED(client);
    UNUSED(seat_resource);
    UNUSED(serial);

    Wayland_Xdg_Toplevel *toplevel = wl_resource_get_user_data(resource);

    if (toplevel->window != NULL) {
        input_begin_interactive_move(toplevel->window);
    }
}

static void wayland_xdg_toplevel_resize_request(struct wl_client *client, struct wl_resource *resource, struct wl_resource *seat_resource, uint32_t serial, uint32_t edges) {
    UNUSED(client);
    UNUSED(seat_resource);
    UNUSED(serial);
    UNUSED(edges);

    Wayland_Xdg_Toplevel *toplevel = wl_resource_get_user_data(resource);

    if (toplevel->window != NULL) {
        input_begin_interactive_resize(toplevel->window);
    }
}

static void wayland_xdg_toplevel_set_max_size_request(struct wl_client *client, struct wl_resource *resource, int32_t width, int32_t height) {
    UNUSED(client);

    Wayland_Xdg_Toplevel *toplevel = wl_resource_get_user_data(resource);
    toplevel->maximum_width        = width;
    toplevel->maximum_height       = height;

    if (toplevel->window != NULL) {
        toplevel->window->maximum_width  = width;
        toplevel->window->maximum_height = height;
    }
}

static void wayland_xdg_toplevel_set_min_size_request(struct wl_client *client, struct wl_resource *resource, int32_t width, int32_t height) {
    UNUSED(client);

    Wayland_Xdg_Toplevel *toplevel = wl_resource_get_user_data(resource);
    toplevel->minimum_width        = width;
    toplevel->minimum_height       = height;

    if (toplevel->window != NULL) {
        toplevel->window->minimum_width  = width;
        toplevel->window->minimum_height = height;
    }
}

static void wayland_xdg_toplevel_set_maximized_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);

    Wayland_Xdg_Toplevel *toplevel = wl_resource_get_user_data(resource);
    toplevel->requested_maximized  = true;

    if (toplevel->window != NULL) {
        wayland_xdg_toplevel_send_configure_for_window(toplevel->window, toplevel->window->id == window_state->focused_window_id);
    }
}

static void wayland_xdg_toplevel_unset_maximized_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);

    Wayland_Xdg_Toplevel *toplevel = wl_resource_get_user_data(resource);
    toplevel->requested_maximized  = false;
}

static void wayland_xdg_toplevel_set_fullscreen_request(struct wl_client *client, struct wl_resource *resource, struct wl_resource *output_resource) {
    UNUSED(client);
    UNUSED(output_resource);

    Wayland_Xdg_Toplevel *toplevel = wl_resource_get_user_data(resource);
    toplevel->requested_fullscreen = true;

    if (toplevel->window != NULL && toplevel->window->mode != WINDOW_MODE_FULLSCREEN) {
        window_toggle_fullscreen(toplevel->window);
    }
}

static void wayland_xdg_toplevel_unset_fullscreen_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);

    Wayland_Xdg_Toplevel *toplevel = wl_resource_get_user_data(resource);
    toplevel->requested_fullscreen = false;

    if (toplevel->window != NULL && toplevel->window->mode == WINDOW_MODE_FULLSCREEN) {
        window_toggle_fullscreen(toplevel->window);
    }
}

static void wayland_xdg_toplevel_set_minimized_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    UNUSED(resource);
}

static const struct xdg_toplevel_interface wayland_xdg_toplevel_implementation = {
    .destroy          = wayland_xdg_toplevel_destroy_request,
    .set_parent       = wayland_xdg_toplevel_set_parent_request,
    .set_title        = wayland_xdg_toplevel_set_title_request,
    .set_app_id       = wayland_xdg_toplevel_set_app_id_request,
    .show_window_menu = wayland_xdg_toplevel_show_window_menu_request,
    .move             = wayland_xdg_toplevel_move_request,
    .resize           = wayland_xdg_toplevel_resize_request,
    .set_max_size     = wayland_xdg_toplevel_set_max_size_request,
    .set_min_size     = wayland_xdg_toplevel_set_min_size_request,
    .set_maximized    = wayland_xdg_toplevel_set_maximized_request,
    .unset_maximized  = wayland_xdg_toplevel_unset_maximized_request,
    .set_fullscreen   = wayland_xdg_toplevel_set_fullscreen_request,
    .unset_fullscreen = wayland_xdg_toplevel_unset_fullscreen_request,
    .set_minimized    = wayland_xdg_toplevel_set_minimized_request,
};

static void wayland_xdg_popup_destroy_handler(struct wl_resource *resource) {
    Wayland_Xdg_Popup *popup = wl_resource_get_user_data(resource);

    if (popup == NULL) return;

    if (popup->xdg_surface != NULL) {
        popup->xdg_surface->popup = NULL;
    }

    wl_list_remove(&popup->link);
    memory_free(default_allocator, popup);
}

static void wayland_xdg_popup_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_xdg_popup_grab_request(struct wl_client *client, struct wl_resource *resource, struct wl_resource *seat_resource, uint32_t serial) {
    UNUSED(client);
    UNUSED(seat_resource);
    UNUSED(serial);

    Wayland_Xdg_Popup *popup = wl_resource_get_user_data(resource);
    popup->grabbed           = true;
}

static void wayland_xdg_popup_reposition_request(struct wl_client *client, struct wl_resource *resource, struct wl_resource *positioner_resource, uint32_t token) {
    UNUSED(client);
    UNUSED(positioner_resource);

    Wayland_Xdg_Popup *popup = wl_resource_get_user_data(resource);
    xdg_popup_send_repositioned(resource, token);
    xdg_popup_send_configure(resource, popup->geometry.x, popup->geometry.y, popup->geometry.width, popup->geometry.height);

    if (popup->xdg_surface != NULL) {
        wayland_xdg_surface_send_configure_with_serial(popup->xdg_surface);
    }
}

static const struct xdg_popup_interface wayland_xdg_popup_implementation = {
    .destroy    = wayland_xdg_popup_destroy_request,
    .grab       = wayland_xdg_popup_grab_request,
    .reposition = wayland_xdg_popup_reposition_request,
};

static void wayland_xdg_surface_destroy_handler(struct wl_resource *resource) {
    Wayland_Xdg_Surface *xdg_surface = wl_resource_get_user_data(resource);

    if (xdg_surface == NULL) return;

    if (xdg_surface->toplevel != NULL) {
        xdg_surface->toplevel->xdg_surface = NULL;
    }

    if (xdg_surface->popup != NULL) {
        xdg_surface->popup->xdg_surface = NULL;
    }

    if (xdg_surface->surface != NULL && xdg_surface->surface->role_object == xdg_surface) {
        xdg_surface->surface->role        = WAYLAND_SURFACE_ROLE_NONE;
        xdg_surface->surface->role_object = NULL;
    }

    wl_list_remove(&xdg_surface->link);
    memory_free(default_allocator, xdg_surface);
}

static void wayland_xdg_surface_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_xdg_surface_get_toplevel_request(struct wl_client *client, struct wl_resource *resource, uint32_t toplevel_id) {
    Wayland_Xdg_Surface *xdg_surface = wl_resource_get_user_data(resource);
    uint32_t version                 = wl_resource_get_version(resource);

    struct wl_resource *toplevel_resource = wl_resource_create(client, &xdg_toplevel_interface, version, toplevel_id);

    if (toplevel_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Xdg_Toplevel *toplevel = memory_allocate(default_allocator, sizeof(Wayland_Xdg_Toplevel));
    toplevel->resource             = toplevel_resource;
    toplevel->xdg_surface          = xdg_surface;

    xdg_surface->toplevel = toplevel;

    if (xdg_surface->surface != NULL) {
        xdg_surface->surface->role        = WAYLAND_SURFACE_ROLE_XDG_TOPLEVEL;
        xdg_surface->surface->role_object = xdg_surface;
    }

    wl_list_insert(&wayland_state->xdg_toplevels, &toplevel->link);
    wl_resource_set_implementation(toplevel_resource, &wayland_xdg_toplevel_implementation, toplevel, wayland_xdg_toplevel_destroy_handler);
}

static void wayland_xdg_surface_get_popup_request(struct wl_client *client, struct wl_resource *resource, uint32_t popup_id, struct wl_resource *parent_resource, struct wl_resource *positioner_resource) {
    Wayland_Xdg_Surface *xdg_surface  = wl_resource_get_user_data(resource);
    Wayland_Xdg_Surface *parent       = (parent_resource != NULL) ? wl_resource_get_user_data(parent_resource) : NULL;
    Wayland_Xdg_Positioner *positioner = wl_resource_get_user_data(positioner_resource);
    uint32_t version                  = wl_resource_get_version(resource);

    struct wl_resource *popup_resource = wl_resource_create(client, &xdg_popup_interface, version, popup_id);

    if (popup_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Xdg_Popup *popup = memory_allocate(default_allocator, sizeof(Wayland_Xdg_Popup));
    popup->resource          = popup_resource;
    popup->xdg_surface       = xdg_surface;
    popup->parent_xdg_surface = parent;

    int popup_x = positioner->anchor_rectangle.x + positioner->offset_x;
    int popup_y = positioner->anchor_rectangle.y + positioner->offset_y + positioner->anchor_rectangle.height;

    if (parent != NULL && parent->toplevel != NULL && parent->toplevel->window != NULL) {
        popup_x += parent->toplevel->window->logical_geometry.x;
        popup_y += parent->toplevel->window->logical_geometry.y;
    }

    Output *output = backend_get_primary_output();
    int popup_width  = MAX(1, positioner->width);
    int popup_height = MAX(1, positioner->height);

    if (output != NULL) {
        popup_x = clamp_integer(popup_x, 0, MAX(0, output->width - popup_width));
        popup_y = clamp_integer(popup_y, 0, MAX(0, output->height - popup_height));
    }

    popup->geometry = (Rectangle_Integer) { popup_x, popup_y, popup_width, popup_height };

    xdg_surface->popup = popup;

    if (xdg_surface->surface != NULL) {
        xdg_surface->surface->role        = WAYLAND_SURFACE_ROLE_XDG_POPUP;
        xdg_surface->surface->role_object = xdg_surface;
    }

    wl_list_insert(&wayland_state->xdg_popups, &popup->link);
    wl_resource_set_implementation(popup_resource, &wayland_xdg_popup_implementation, popup, wayland_xdg_popup_destroy_handler);
}

static void wayland_xdg_surface_set_window_geometry_request(struct wl_client *client, struct wl_resource *resource, int32_t x, int32_t y, int32_t width, int32_t height) {
    UNUSED(client);

    Wayland_Xdg_Surface *xdg_surface = wl_resource_get_user_data(resource);
    xdg_surface->has_window_geometry = true;
    xdg_surface->window_geometry     = (Rectangle_Integer) { x, y, width, height };
}

static void wayland_xdg_surface_ack_configure_request(struct wl_client *client, struct wl_resource *resource, uint32_t serial) {
    UNUSED(client);

    Wayland_Xdg_Surface *xdg_surface   = wl_resource_get_user_data(resource);
    xdg_surface->last_configure_serial = serial;
}

static const struct xdg_surface_interface wayland_xdg_surface_implementation = {
    .destroy             = wayland_xdg_surface_destroy_request,
    .get_toplevel        = wayland_xdg_surface_get_toplevel_request,
    .get_popup           = wayland_xdg_surface_get_popup_request,
    .set_window_geometry = wayland_xdg_surface_set_window_geometry_request,
    .ack_configure       = wayland_xdg_surface_ack_configure_request,
};

static void wayland_xdg_wm_base_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_xdg_wm_base_create_positioner_request(struct wl_client *client, struct wl_resource *resource, uint32_t positioner_id) {
    uint32_t version                        = wl_resource_get_version(resource);
    struct wl_resource *positioner_resource = wl_resource_create(client, &xdg_positioner_interface, version, positioner_id);

    if (positioner_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Xdg_Positioner *positioner = memory_allocate(default_allocator, sizeof(Wayland_Xdg_Positioner));
    positioner->resource               = positioner_resource;

    wl_resource_set_implementation(positioner_resource, &wayland_xdg_positioner_implementation, positioner, wayland_xdg_positioner_destroy_handler);
}

static void wayland_xdg_wm_base_get_xdg_surface_request(struct wl_client *client, struct wl_resource *resource, uint32_t xdg_surface_id, struct wl_resource *surface_resource) {
    Wayland_Surface *surface = wl_resource_get_user_data(surface_resource);

    if (surface == NULL) {
        wl_resource_post_error(resource, XDG_WM_BASE_ERROR_INVALID_SURFACE_STATE, "invalid wl_surface");
        return;
    }

    uint32_t version                         = wl_resource_get_version(resource);
    struct wl_resource *xdg_surface_resource = wl_resource_create(client, &xdg_surface_interface, version, xdg_surface_id);

    if (xdg_surface_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Xdg_Surface *xdg_surface = memory_allocate(default_allocator, sizeof(Wayland_Xdg_Surface));
    xdg_surface->resource            = xdg_surface_resource;
    xdg_surface->wm_base_resource    = resource;
    xdg_surface->surface             = surface;

    wl_list_insert(&wayland_state->xdg_surfaces, &xdg_surface->link);
    wl_resource_set_implementation(xdg_surface_resource, &wayland_xdg_surface_implementation, xdg_surface, wayland_xdg_surface_destroy_handler);
}

static void wayland_xdg_wm_base_pong_request(struct wl_client *client, struct wl_resource *resource, uint32_t serial) {
    UNUSED(client);
    UNUSED(resource);
    UNUSED(serial);
}

static const struct xdg_wm_base_interface wayland_xdg_wm_base_implementation = {
    .destroy           = wayland_xdg_wm_base_destroy_request,
    .create_positioner = wayland_xdg_wm_base_create_positioner_request,
    .get_xdg_surface   = wayland_xdg_wm_base_get_xdg_surface_request,
    .pong              = wayland_xdg_wm_base_pong_request,
};

static void wayland_xdg_wm_base_bind(struct wl_client *client, void *data, uint32_t version, uint32_t id) {
    UNUSED(data);

    uint32_t bound_version       = MIN(version, 5U);
    struct wl_resource *resource = wl_resource_create(client, &xdg_wm_base_interface, bound_version, id);

    if (resource == NULL) {
        wl_client_post_no_memory(client);
        return;
    }

    wl_resource_set_implementation(resource, &wayland_xdg_wm_base_implementation, NULL, NULL);
}

static void wayland_xdg_decoration_destroy_handler(struct wl_resource *resource) {
    Wayland_Xdg_Toplevel *toplevel = wl_resource_get_user_data(resource);

    if (toplevel != NULL && toplevel->decoration_resource == resource) {
        toplevel->decoration_resource = NULL;
    }
}

static void wayland_xdg_decoration_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_xdg_decoration_set_mode_request(struct wl_client *client, struct wl_resource *resource, uint32_t mode) {
    UNUSED(client);
    UNUSED(mode);

    zxdg_toplevel_decoration_v1_send_configure(resource, ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
}

static void wayland_xdg_decoration_unset_mode_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);

    zxdg_toplevel_decoration_v1_send_configure(resource, ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
}

static const struct zxdg_toplevel_decoration_v1_interface wayland_xdg_toplevel_decoration_implementation = {
    .destroy    = wayland_xdg_decoration_destroy_request,
    .set_mode   = wayland_xdg_decoration_set_mode_request,
    .unset_mode = wayland_xdg_decoration_unset_mode_request,
};

static void wayland_xdg_decoration_manager_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_xdg_decoration_manager_get_toplevel_decoration_request(struct wl_client *client, struct wl_resource *resource, uint32_t decoration_id, struct wl_resource *toplevel_resource) {
    Wayland_Xdg_Toplevel *toplevel = wl_resource_get_user_data(toplevel_resource);
    uint32_t version               = wl_resource_get_version(resource);

    struct wl_resource *decoration_resource = wl_resource_create(client, &zxdg_toplevel_decoration_v1_interface, version, decoration_id);

    if (decoration_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    if (toplevel != NULL) {
        toplevel->decoration_resource = decoration_resource;
    }

    wl_resource_set_implementation(decoration_resource, &wayland_xdg_toplevel_decoration_implementation, toplevel, wayland_xdg_decoration_destroy_handler);
    zxdg_toplevel_decoration_v1_send_configure(decoration_resource, ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
}

static const struct zxdg_decoration_manager_v1_interface wayland_xdg_decoration_manager_implementation = {
    .destroy                 = wayland_xdg_decoration_manager_destroy_request,
    .get_toplevel_decoration = wayland_xdg_decoration_manager_get_toplevel_decoration_request,
};

static void wayland_xdg_decoration_manager_bind(struct wl_client *client, void *data, uint32_t version, uint32_t id) {
    UNUSED(data);

    uint32_t bound_version       = MIN(version, 1U);
    struct wl_resource *resource = wl_resource_create(client, &zxdg_decoration_manager_v1_interface, bound_version, id);

    if (resource == NULL) {
        wl_client_post_no_memory(client);
        return;
    }

    wl_resource_set_implementation(resource, &wayland_xdg_decoration_manager_implementation, NULL, NULL);
}

bool wayland_xdg_shell_initialize(void) {
    wayland_state->xdg_wm_base_global    = wl_global_create(wayland_state->display, &xdg_wm_base_interface, 5, NULL, wayland_xdg_wm_base_bind);
    wayland_state->xdg_decoration_global = wl_global_create(wayland_state->display, &zxdg_decoration_manager_v1_interface, 1, NULL, wayland_xdg_decoration_manager_bind);

    return wayland_state->xdg_wm_base_global != NULL;
}

void wayland_xdg_shell_shutdown(void) {
    if (wayland_state->xdg_decoration_global != NULL) {
        wl_global_destroy(wayland_state->xdg_decoration_global);
        wayland_state->xdg_decoration_global = NULL;
    }

    if (wayland_state->xdg_wm_base_global != NULL) {
        wl_global_destroy(wayland_state->xdg_wm_base_global);
        wayland_state->xdg_wm_base_global = NULL;
    }
}
