#define XDG_PING_TIMEOUT_MILLISECONDS 5000

void input_begin_interactive_move(Managed_Window *window);
void input_begin_interactive_resize_with_edges(Managed_Window *window, u32 edges);
void input_cancel_interactive_grab(void);
bool input_is_window_resizing(const Managed_Window *window);
bool wayland_seat_validate_input_serial(struct wl_client *client, struct wl_resource *seat_resource, u32 serial);
void wayland_seat_set_keyboard_focus(Wayland_Surface *surface);
void wayland_seat_clear_surface_focus(Wayland_Surface *surface);
bool window_is_suspended(const Managed_Window *window);
void window_set_maximized(Managed_Window *window, bool maximized);
void window_set_fullscreen(Managed_Window *window, bool fullscreen, Output *preferred_output);

static bool wayland_xdg_surface_get_global_origin(Wayland_Xdg_Surface *xdg_surface, int *output_x, int *output_y, Managed_Window **output_window, int depth);
static Rectangle_Integer wayland_xdg_popup_compute_relative_geometry(Wayland_Xdg_Popup *popup);
static void wayland_xdg_popup_restore_keyboard_focus(void);

static int wayland_xdg_client_ping_timer_callback(void *user_data) {
    Wayland_Xdg_Client *xdg_client = user_data;

    if (xdg_client == NULL) return 0;

    if (xdg_client->ping_pending) {
        xdg_client->unresponsive = true;
    }

    return 0;
}

static void wayland_xdg_client_stop_ping_timer(Wayland_Xdg_Client *xdg_client) {
    if (xdg_client->ping_timer_source != NULL) {
        wl_event_source_timer_update(xdg_client->ping_timer_source, 0);
    }
}

static void wayland_xdg_client_destroy_handler(struct wl_resource *resource) {
    Wayland_Xdg_Client *xdg_client = wl_resource_get_user_data(resource);

    if (xdg_client == NULL) return;

    Wayland_Xdg_Surface *xdg_surface = NULL;

    wl_list_for_each(xdg_surface, &wayland_state->xdg_surfaces, link) {
        if (xdg_surface->xdg_client == xdg_client) {
            xdg_surface->xdg_client       = NULL;
            xdg_surface->wm_base_resource = NULL;
        }
    }

    if (xdg_client->ping_timer_source != NULL) {
        wl_event_source_remove(xdg_client->ping_timer_source);
        xdg_client->ping_timer_source = NULL;
    }

    wl_list_remove(&xdg_client->link);
    memory_free(default_allocator, xdg_client);
}

void wayland_xdg_client_ping_for_toplevel(Wayland_Xdg_Toplevel *toplevel, bool disconnect_if_unresponsive) {
    if (toplevel == NULL || toplevel->xdg_surface == NULL || toplevel->xdg_surface->xdg_client == NULL) return;

    Wayland_Xdg_Client *xdg_client = toplevel->xdg_surface->xdg_client;

    if (xdg_client->resource == NULL) return;

    if (xdg_client->unresponsive && disconnect_if_unresponsive) {
        wl_resource_post_error(xdg_client->resource, XDG_WM_BASE_ERROR_UNRESPONSIVE, "client did not respond to ping");
        return;
    }

    if (xdg_client->ping_pending) return;

    u32 serial                      = wayland_next_serial();
    xdg_client->pending_ping_serial = serial;
    xdg_client->ping_pending        = true;

    if (wayland_state->event_loop != NULL) {
        if (xdg_client->ping_timer_source == NULL) {
            xdg_client->ping_timer_source = wl_event_loop_add_timer(wayland_state->event_loop, wayland_xdg_client_ping_timer_callback, xdg_client);
        }

        if (xdg_client->ping_timer_source != NULL) {
            wl_event_source_timer_update(xdg_client->ping_timer_source, XDG_PING_TIMEOUT_MILLISECONDS);
        }
    }

    xdg_wm_base_send_ping(xdg_client->resource, serial);
}

static void wayland_xdg_surface_reset_configure_state(Wayland_Xdg_Surface *xdg_surface) {
    xdg_surface->configured                         = false;
    xdg_surface->initial_commit_done                = false;
    xdg_surface->pending_configure_serial           = 0;
    xdg_surface->sent_configure_serial_count        = 0;
    xdg_surface->has_acknowledged_configure         = false;
    xdg_surface->last_acknowledged_configure_serial = 0;
    xdg_surface->has_pending_window_geometry        = false;
    xdg_surface->has_window_geometry                = false;

    if (xdg_surface->surface != NULL) {
        xdg_surface->surface->has_window_geometry = false;
    }
}

static void wayland_xdg_surface_record_configure_serial(Wayland_Xdg_Surface *xdg_surface, u32 serial) {
    if (xdg_surface->sent_configure_serial_count >= MAXIMUM_PENDING_XDG_CONFIGURES) {
        for (int i = 1; i < MAXIMUM_PENDING_XDG_CONFIGURES; i++) {
            xdg_surface->sent_configure_serials[i - 1] = xdg_surface->sent_configure_serials[i];
        }

        xdg_surface->sent_configure_serial_count = MAXIMUM_PENDING_XDG_CONFIGURES - 1;
    }

    xdg_surface->sent_configure_serials[xdg_surface->sent_configure_serial_count++] = serial;
}

static void wayland_xdg_surface_send_configure_with_serial(Wayland_Xdg_Surface *xdg_surface) {
    if (xdg_surface == NULL || xdg_surface->resource == NULL) return;

    u32 serial                            = wayland_next_serial();
    xdg_surface->pending_configure_serial = serial;
    xdg_surface->configured               = true;
    wayland_xdg_surface_record_configure_serial(xdg_surface, serial);
    xdg_surface_send_configure(xdg_surface->resource, serial);
}

static void wayland_xdg_toplevel_send_wm_capabilities_if_needed(Wayland_Xdg_Toplevel *toplevel) {
    if (toplevel == NULL || toplevel->resource == NULL || toplevel->wm_capabilities_sent) return;

    if (wl_resource_get_version(toplevel->resource) < XDG_TOPLEVEL_WM_CAPABILITIES_SINCE_VERSION) return;

    struct wl_array capabilities;
    wl_array_init(&capabilities);

    u32 *maximize_entry = wl_array_add(&capabilities, sizeof(u32));
    if (maximize_entry != NULL) *maximize_entry = XDG_TOPLEVEL_WM_CAPABILITIES_MAXIMIZE;

    u32 *fullscreen_entry = wl_array_add(&capabilities, sizeof(u32));
    if (fullscreen_entry != NULL) *fullscreen_entry = XDG_TOPLEVEL_WM_CAPABILITIES_FULLSCREEN;

    xdg_toplevel_send_wm_capabilities(toplevel->resource, &capabilities);
    wl_array_release(&capabilities);

    toplevel->wm_capabilities_sent = true;
}

static void wayland_xdg_toplevel_send_configure_bounds_if_changed(Wayland_Xdg_Toplevel *toplevel, bool force) {
    if (toplevel == NULL || toplevel->resource == NULL) return;

    if (wl_resource_get_version(toplevel->resource) < XDG_TOPLEVEL_CONFIGURE_BOUNDS_SINCE_VERSION) return;

    Output *output              = backend_get_primary_output();
    Rectangle_Integer work_area = layout_get_usable_work_area(output);

    if (!force &&
        toplevel->last_configure_bounds_width == work_area.width &&
        toplevel->last_configure_bounds_height == work_area.height) {
        return;
    }

    xdg_toplevel_send_configure_bounds(toplevel->resource, work_area.width, work_area.height);
    toplevel->last_configure_bounds_width  = work_area.width;
    toplevel->last_configure_bounds_height = work_area.height;
}

static void wayland_xdg_toplevel_send_configure_for_window_internal(Managed_Window *window, bool activated, bool force) {
    if (window == NULL || window->toplevel == NULL || window->toplevel->xdg_surface == NULL) return;

    Wayland_Xdg_Toplevel *toplevel   = window->toplevel;
    Wayland_Xdg_Surface *xdg_surface = toplevel->xdg_surface;

    if (toplevel->resource == NULL || xdg_surface->resource == NULL) return;

    uint32_t version   = wl_resource_get_version(toplevel->resource);
    int border_width   = (window->mode == WINDOW_MODE_FULLSCREEN || window->mode == WINDOW_MODE_MAXIMIZED) ? 0 : settings.border_width;
    int content_width  = MAX(0, window->logical_geometry.width - border_width * 2);
    int content_height = MAX(0, window->logical_geometry.height - border_width * 2);
    bool resizing      = input_is_window_resizing(window);
    bool suspended     = window_is_suspended(window);

    u32 state_mask = 0;

    if (activated) state_mask |= (1U << XDG_TOPLEVEL_STATE_ACTIVATED);
    if (window->mode == WINDOW_MODE_FULLSCREEN) state_mask |= (1U << XDG_TOPLEVEL_STATE_FULLSCREEN);
    if (window->mode == WINDOW_MODE_MAXIMIZED) state_mask |= (1U << XDG_TOPLEVEL_STATE_MAXIMIZED);
    if (resizing) state_mask |= (1U << XDG_TOPLEVEL_STATE_RESIZING);

    if (window->mode == WINDOW_MODE_TILED && version >= XDG_TOPLEVEL_STATE_TILED_LEFT_SINCE_VERSION) {
        state_mask |= (1U << XDG_TOPLEVEL_STATE_TILED_LEFT);
        state_mask |= (1U << XDG_TOPLEVEL_STATE_TILED_RIGHT);
        state_mask |= (1U << XDG_TOPLEVEL_STATE_TILED_TOP);
        state_mask |= (1U << XDG_TOPLEVEL_STATE_TILED_BOTTOM);
    }

    if (suspended && version >= XDG_TOPLEVEL_STATE_SUSPENDED_SINCE_VERSION) {
        state_mask |= (1U << XDG_TOPLEVEL_STATE_SUSPENDED);
    }

    if (!force &&
        xdg_surface->configured &&
        toplevel->last_configured_width == content_width &&
        toplevel->last_configured_height == content_height &&
        toplevel->last_configured_states == state_mask) {
        return;
    }

    wayland_xdg_toplevel_send_wm_capabilities_if_needed(toplevel);
    wayland_xdg_toplevel_send_configure_bounds_if_changed(toplevel, !xdg_surface->configured);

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

    if (window->mode == WINDOW_MODE_MAXIMIZED) {
        u32 *entry = wl_array_add(&states, sizeof(u32));
        if (entry != NULL) *entry = XDG_TOPLEVEL_STATE_MAXIMIZED;
    }

    if (resizing) {
        u32 *entry = wl_array_add(&states, sizeof(u32));
        if (entry != NULL) *entry = XDG_TOPLEVEL_STATE_RESIZING;
    }

    if (window->mode == WINDOW_MODE_TILED && version >= XDG_TOPLEVEL_STATE_TILED_LEFT_SINCE_VERSION) {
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

    if (suspended && version >= XDG_TOPLEVEL_STATE_SUSPENDED_SINCE_VERSION) {
        u32 *entry = wl_array_add(&states, sizeof(u32));
        if (entry != NULL) *entry = XDG_TOPLEVEL_STATE_SUSPENDED;
    }

    xdg_toplevel_send_configure(toplevel->resource, content_width, content_height, &states);
    wl_array_release(&states);

    toplevel->last_configured_width  = content_width;
    toplevel->last_configured_height = content_height;
    toplevel->last_configured_states = state_mask;

    wayland_xdg_surface_send_configure_with_serial(xdg_surface);
}

void wayland_xdg_toplevel_send_configure_for_window(Managed_Window *window, bool activated) {
    wayland_xdg_toplevel_send_configure_for_window_internal(window, activated, false);
}

void wayland_xdg_toplevel_send_configure_for_window_forced(Managed_Window *window, bool activated) {
    wayland_xdg_toplevel_send_configure_for_window_internal(window, activated, true);
}

void wayland_xdg_toplevel_send_close(Wayland_Xdg_Toplevel *toplevel) {
    if (toplevel == NULL || toplevel->resource == NULL) return;

    xdg_toplevel_send_close(toplevel->resource);
}

static void wayland_xdg_toplevel_reparent_children(Wayland_Xdg_Toplevel *toplevel, Wayland_Xdg_Toplevel *new_parent) {
    if (toplevel == NULL) return;

    Wayland_Xdg_Toplevel *child = NULL;
    Wayland_Xdg_Toplevel *temporary_child = NULL;

    wl_list_for_each_safe(child, temporary_child, &toplevel->children, parent_link) {
        wl_list_remove(&child->parent_link);

        if (new_parent != NULL && new_parent != child) {
            child->parent = new_parent;
            wl_list_insert(&new_parent->children, &child->parent_link);
        } else {
            child->parent = NULL;
            wl_list_init(&child->parent_link);
        }
    }
}

static void wayland_xdg_toplevel_set_parent_internal(Wayland_Xdg_Toplevel *toplevel, Wayland_Xdg_Toplevel *parent) {
    if (toplevel->parent == parent) return;

    if (toplevel->parent != NULL) {
        wl_list_remove(&toplevel->parent_link);
        wl_list_init(&toplevel->parent_link);
        toplevel->parent = NULL;
    }

    if (parent != NULL) {
        toplevel->parent = parent;
        wl_list_insert(&parent->children, &toplevel->parent_link);
    }
}

static void wayland_xdg_toplevel_handle_unmap(Wayland_Xdg_Toplevel *toplevel) {
    if (toplevel == NULL) return;

    if (toplevel->window != NULL && input_is_window_resizing(toplevel->window)) {
        input_cancel_interactive_grab();
    }

    wayland_toplevel_drag_handle_toplevel_destroyed(toplevel);
    wayland_toplevel_icon_clear_for_toplevel(toplevel);
    wayland_xdg_toplevel_reparent_children(toplevel, toplevel->parent);
    wayland_xdg_toplevel_set_parent_internal(toplevel, NULL);

    wayland_toplevel_icon_clear_for_toplevel(toplevel);
    toplevel->title[0]                  = '\0';
    toplevel->application_id[0]         = '\0';
    toplevel->has_title                 = false;
    toplevel->has_application_id        = false;
    toplevel->minimum_width             = 0;
    toplevel->minimum_height            = 0;
    toplevel->maximum_width             = 0;
    toplevel->maximum_height            = 0;
    toplevel->pending_minimum_width     = 0;
    toplevel->pending_minimum_height    = 0;
    toplevel->pending_maximum_width     = 0;
    toplevel->pending_maximum_height    = 0;
    toplevel->has_pending_minimum_size  = false;
    toplevel->has_pending_maximum_size  = false;
    toplevel->requested_fullscreen      = false;
    toplevel->requested_fullscreen_output = NULL;
    toplevel->requested_maximized       = false;
    toplevel->wm_capabilities_sent      = false;
    toplevel->last_configure_bounds_width  = 0;
    toplevel->last_configure_bounds_height = 0;
    toplevel->last_configured_width     = 0;
    toplevel->last_configured_height    = 0;
    toplevel->last_configured_states    = 0;

    if (toplevel->window != NULL) {
        toplevel->window->minimum_width     = 0;
        toplevel->window->minimum_height    = 0;
        toplevel->window->maximum_width     = 0;
        toplevel->window->maximum_height    = 0;
        toplevel->window->fullscreen_output = NULL;
    }

    if (toplevel->xdg_surface != NULL) {
        wayland_xdg_surface_reset_configure_state(toplevel->xdg_surface);
    }
}

static void wayland_xdg_popup_remove_from_grab_stack(Wayland_Xdg_Popup *popup) {
    if (popup == NULL || !popup->grabbed) return;

    wl_list_remove(&popup->grab_link);
    wl_list_init(&popup->grab_link);
    popup->grabbed = false;
}

static void wayland_xdg_popup_dismiss_single(Wayland_Xdg_Popup *popup) {
    if (popup == NULL || popup->dismissed) return;

    wayland_xdg_popup_remove_from_grab_stack(popup);
    popup->mapped    = false;
    popup->dismissed = true;

    if (popup->resource != NULL) {
        xdg_popup_send_popup_done(popup->resource);
    }
}

static void wayland_xdg_popup_restore_keyboard_focus(void) {
    if (session_is_locked() || launcher_is_open()) return;

    if (!wl_list_empty(&wayland_state->grabbed_popups)) {
        Wayland_Xdg_Popup *topmost = wl_container_of(wayland_state->grabbed_popups.prev, topmost, grab_link);

        if (topmost->xdg_surface != NULL && topmost->xdg_surface->surface != NULL) {
            wayland_seat_set_keyboard_focus(topmost->xdg_surface->surface);
            return;
        }
    }

    Managed_Window *focused = window_get_focused();

    if (focused != NULL && focused->mapped && focused->workspace_index == window_state->active_workspace_index && focused->surface != NULL) {
        wayland_seat_set_keyboard_focus(focused->surface);
    } else {
        wayland_seat_set_keyboard_focus(NULL);
    }
}

bool wayland_xdg_has_active_popup_grab(void) {
    return wayland_state != NULL && !wl_list_empty(&wayland_state->grabbed_popups);
}

struct wl_client *wayland_xdg_get_popup_grab_client(void) {
    if (!wayland_xdg_has_active_popup_grab()) return NULL;

    Wayland_Xdg_Popup *topmost = wl_container_of(wayland_state->grabbed_popups.prev, topmost, grab_link);

    if (topmost->resource == NULL) return NULL;

    return wl_resource_get_client(topmost->resource);
}

void wayland_xdg_dismiss_grabbed_popups(void) {
    while (!wl_list_empty(&wayland_state->grabbed_popups)) {
        Wayland_Xdg_Popup *topmost = wl_container_of(wayland_state->grabbed_popups.prev, topmost, grab_link);
        wayland_xdg_popup_dismiss_single(topmost);
    }

    wayland_xdg_popup_restore_keyboard_focus();
}

void wayland_xdg_dismiss_popups(void) {
    wayland_xdg_dismiss_grabbed_popups();

    Wayland_Xdg_Popup *popup = NULL;
    Wayland_Xdg_Popup *temporary_popup = NULL;

    wl_list_for_each_reverse_safe(popup, temporary_popup, &wayland_state->xdg_popups, link) {
        if (!popup->dismissed) {
            wayland_xdg_popup_dismiss_single(popup);
        }
    }
}

static bool wayland_xdg_positioner_is_valid_anchor(u32 anchor) {
    return anchor <= XDG_POSITIONER_ANCHOR_BOTTOM_RIGHT;
}

static bool wayland_xdg_positioner_is_valid_gravity(u32 gravity) {
    return gravity <= XDG_POSITIONER_GRAVITY_BOTTOM_RIGHT;
}

static int wayland_positioner_horizontal_direction(u32 value) {
    switch (value) {
        case XDG_POSITIONER_ANCHOR_LEFT:
        case XDG_POSITIONER_ANCHOR_TOP_LEFT:
        case XDG_POSITIONER_ANCHOR_BOTTOM_LEFT:
            return -1;
        case XDG_POSITIONER_ANCHOR_RIGHT:
        case XDG_POSITIONER_ANCHOR_TOP_RIGHT:
        case XDG_POSITIONER_ANCHOR_BOTTOM_RIGHT:
            return 1;
        default:
            return 0;
    }
}

static int wayland_positioner_vertical_direction(u32 value) {
    switch (value) {
        case XDG_POSITIONER_ANCHOR_TOP:
        case XDG_POSITIONER_ANCHOR_TOP_LEFT:
        case XDG_POSITIONER_ANCHOR_TOP_RIGHT:
            return -1;
        case XDG_POSITIONER_ANCHOR_BOTTOM:
        case XDG_POSITIONER_ANCHOR_BOTTOM_LEFT:
        case XDG_POSITIONER_ANCHOR_BOTTOM_RIGHT:
            return 1;
        default:
            return 0;
    }
}

static u32 wayland_positioner_flip_horizontal(u32 value) {
    switch (value) {
        case XDG_POSITIONER_ANCHOR_LEFT:         return XDG_POSITIONER_ANCHOR_RIGHT;
        case XDG_POSITIONER_ANCHOR_RIGHT:        return XDG_POSITIONER_ANCHOR_LEFT;
        case XDG_POSITIONER_ANCHOR_TOP_LEFT:     return XDG_POSITIONER_ANCHOR_TOP_RIGHT;
        case XDG_POSITIONER_ANCHOR_TOP_RIGHT:    return XDG_POSITIONER_ANCHOR_TOP_LEFT;
        case XDG_POSITIONER_ANCHOR_BOTTOM_LEFT:  return XDG_POSITIONER_ANCHOR_BOTTOM_RIGHT;
        case XDG_POSITIONER_ANCHOR_BOTTOM_RIGHT: return XDG_POSITIONER_ANCHOR_BOTTOM_LEFT;
        default:                                 return value;
    }
}

static u32 wayland_positioner_flip_vertical(u32 value) {
    switch (value) {
        case XDG_POSITIONER_ANCHOR_TOP:          return XDG_POSITIONER_ANCHOR_BOTTOM;
        case XDG_POSITIONER_ANCHOR_BOTTOM:       return XDG_POSITIONER_ANCHOR_TOP;
        case XDG_POSITIONER_ANCHOR_TOP_LEFT:     return XDG_POSITIONER_ANCHOR_BOTTOM_LEFT;
        case XDG_POSITIONER_ANCHOR_BOTTOM_LEFT:  return XDG_POSITIONER_ANCHOR_TOP_LEFT;
        case XDG_POSITIONER_ANCHOR_TOP_RIGHT:    return XDG_POSITIONER_ANCHOR_BOTTOM_RIGHT;
        case XDG_POSITIONER_ANCHOR_BOTTOM_RIGHT: return XDG_POSITIONER_ANCHOR_TOP_RIGHT;
        default:                                 return value;
    }
}

static Rectangle_Integer wayland_positioner_compute_unadjusted(const Wayland_Xdg_Positioner_Rules *rules, u32 anchor, u32 gravity) {
    int anchor_horizontal = wayland_positioner_horizontal_direction(anchor);
    int anchor_vertical   = wayland_positioner_vertical_direction(anchor);
    int anchor_x          = rules->anchor_rectangle.x;
    int anchor_y          = rules->anchor_rectangle.y;

    if (anchor_horizontal > 0) {
        anchor_x += rules->anchor_rectangle.width;
    } else if (anchor_horizontal == 0) {
        anchor_x += rules->anchor_rectangle.width / 2;
    }

    if (anchor_vertical > 0) {
        anchor_y += rules->anchor_rectangle.height;
    } else if (anchor_vertical == 0) {
        anchor_y += rules->anchor_rectangle.height / 2;
    }

    int gravity_horizontal = wayland_positioner_horizontal_direction(gravity);
    int gravity_vertical   = wayland_positioner_vertical_direction(gravity);
    int popup_x            = anchor_x;
    int popup_y            = anchor_y;

    if (gravity_horizontal < 0) {
        popup_x -= rules->width;
    } else if (gravity_horizontal == 0) {
        popup_x -= rules->width / 2;
    }

    if (gravity_vertical < 0) {
        popup_y -= rules->height;
    } else if (gravity_vertical == 0) {
        popup_y -= rules->height / 2;
    }

    return (Rectangle_Integer) {
        .x      = popup_x + rules->offset_x,
        .y      = popup_y + rules->offset_y,
        .width  = MAX(1, rules->width),
        .height = MAX(1, rules->height),
    };
}

static Rectangle_Integer wayland_xdg_positioner_compute_geometry(const Wayland_Xdg_Positioner_Rules *rules, Rectangle_Integer constraint_area) {
    u32 anchor      = rules->anchor;
    u32 gravity     = rules->gravity;
    u32 adjustments = rules->constraint_adjustment;

    Rectangle_Integer result = wayland_positioner_compute_unadjusted(rules, anchor, gravity);

    int area_left   = constraint_area.x;
    int area_top    = constraint_area.y;
    int area_right  = constraint_area.x + constraint_area.width;
    int area_bottom = constraint_area.y + constraint_area.height;

    /* 1. Flip */
    if ((adjustments & XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_FLIP_X) != 0 &&
        (result.x < area_left || result.x + result.width > area_right)) {
        u32 flipped_anchor  = wayland_positioner_flip_horizontal(anchor);
        u32 flipped_gravity = wayland_positioner_flip_horizontal(gravity);
        Rectangle_Integer flipped = wayland_positioner_compute_unadjusted(rules, flipped_anchor, flipped_gravity);

        if (flipped.x >= area_left && flipped.x + flipped.width <= area_right) {
            anchor   = flipped_anchor;
            gravity  = flipped_gravity;
            result.x = flipped.x;
        }
    }

    if ((adjustments & XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_FLIP_Y) != 0 &&
        (result.y < area_top || result.y + result.height > area_bottom)) {
        u32 flipped_anchor  = wayland_positioner_flip_vertical(anchor);
        u32 flipped_gravity = wayland_positioner_flip_vertical(gravity);
        Rectangle_Integer flipped = wayland_positioner_compute_unadjusted(rules, flipped_anchor, flipped_gravity);

        if (flipped.y >= area_top && flipped.y + flipped.height <= area_bottom) {
            anchor   = flipped_anchor;
            gravity  = flipped_gravity;
            result.y = flipped.y;
        }
    }

    /* 2. Slide */
    if ((adjustments & XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_X) != 0 &&
        (result.x < area_left || result.x + result.width > area_right)) {
        int gravity_horizontal = wayland_positioner_horizontal_direction(gravity);

        if (gravity_horizontal < 0) {
            if (result.x + result.width > area_right) {
                result.x = area_right - result.width;
            }

            if (result.x < area_left) {
                result.x = area_left;
            }
        } else {
            if (result.x < area_left) {
                result.x = area_left;
            }

            if (result.x + result.width > area_right) {
                result.x = MAX(area_left, area_right - result.width);
            }
        }
    }

    if ((adjustments & XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_Y) != 0 &&
        (result.y < area_top || result.y + result.height > area_bottom)) {
        int gravity_vertical = wayland_positioner_vertical_direction(gravity);

        if (gravity_vertical < 0) {
            if (result.y + result.height > area_bottom) {
                result.y = area_bottom - result.height;
            }

            if (result.y < area_top) {
                result.y = area_top;
            }
        } else {
            if (result.y < area_top) {
                result.y = area_top;
            }

            if (result.y + result.height > area_bottom) {
                result.y = MAX(area_top, area_bottom - result.height);
            }
        }
    }

    /* 3. Resize */
    if ((adjustments & XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_RESIZE_X) != 0) {
        if (result.x < area_left) {
            int overflow = area_left - result.x;
            result.x     = area_left;
            result.width = MAX(1, result.width - overflow);
        }

        if (result.x + result.width > area_right) {
            result.width = MAX(1, area_right - result.x);
        }
    }

    if ((adjustments & XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_RESIZE_Y) != 0) {
        if (result.y < area_top) {
            int overflow  = area_top - result.y;
            result.y      = area_top;
            result.height = MAX(1, result.height - overflow);
        }

        if (result.y + result.height > area_bottom) {
            result.height = MAX(1, area_bottom - result.y);
        }
    }

    return result;
}

static bool wayland_xdg_surface_get_global_origin(Wayland_Xdg_Surface *xdg_surface, int *output_x, int *output_y, Managed_Window **output_window, int depth) {
    if (xdg_surface == NULL || depth > 32) return false;

    if (xdg_surface->toplevel != NULL && xdg_surface->toplevel->window != NULL) {
        Managed_Window *window    = xdg_surface->toplevel->window;
        int border_width          = (window->mode == WINDOW_MODE_FULLSCREEN || window->mode == WINDOW_MODE_MAXIMIZED) ? 0 : settings.border_width;
        Rectangle_Integer content = rectangle_integer_inset(window->logical_geometry, border_width);
        int origin_x              = content.x;
        int origin_y              = content.y;

        if (window->mode == WINDOW_MODE_FULLSCREEN && xdg_surface->surface != NULL) {
            int effective_width  = xdg_surface->surface->has_window_geometry ? xdg_surface->surface->window_geometry.width : xdg_surface->surface->width;
            int effective_height = xdg_surface->surface->has_window_geometry ? xdg_surface->surface->window_geometry.height : xdg_surface->surface->height;

            if (effective_width > 0 && effective_width < content.width) {
                origin_x += (content.width - effective_width) / 2;
            }

            if (effective_height > 0 && effective_height < content.height) {
                origin_y += (content.height - effective_height) / 2;
            }
        }

        if (output_x != NULL) *output_x = origin_x;
        if (output_y != NULL) *output_y = origin_y;
        if (output_window != NULL) *output_window = window;

        return true;
    }

    if (xdg_surface->popup != NULL && xdg_surface->popup->parent_xdg_surface != NULL) {
        int parent_x = 0;
        int parent_y = 0;

        if (!wayland_xdg_surface_get_global_origin(xdg_surface->popup->parent_xdg_surface, &parent_x, &parent_y, output_window, depth + 1)) {
            return false;
        }

        if (output_x != NULL) *output_x = parent_x + xdg_surface->popup->relative_geometry.x;
        if (output_y != NULL) *output_y = parent_y + xdg_surface->popup->relative_geometry.y;

        return true;
    }

    return false;
}

bool wayland_xdg_popup_get_global_geometry(Wayland_Xdg_Popup *popup, Rectangle_Integer *output_geometry) {
    if (popup == NULL || popup->parent_xdg_surface == NULL) return false;

    int parent_x = 0;
    int parent_y = 0;

    if (!wayland_xdg_surface_get_global_origin(popup->parent_xdg_surface, &parent_x, &parent_y, NULL, 0)) {
        return false;
    }

    if (output_geometry != NULL) {
        *output_geometry = (Rectangle_Integer) {
            .x      = parent_x + popup->relative_geometry.x,
            .y      = parent_y + popup->relative_geometry.y,
            .width  = popup->relative_geometry.width,
            .height = popup->relative_geometry.height,
        };
    }

    return true;
}

bool wayland_xdg_popup_is_on_active_workspace(Wayland_Xdg_Popup *popup) {
    if (popup == NULL || popup->parent_xdg_surface == NULL) return false;

    Managed_Window *root_window = NULL;

    if (!wayland_xdg_surface_get_global_origin(popup->parent_xdg_surface, NULL, NULL, &root_window, 0)) {
        return false;
    }

    if (root_window == NULL || !root_window->mapped) return false;

    if (session_is_locked()) return false;

    return root_window->workspace_index == window_state->active_workspace_index;
}

static Rectangle_Integer wayland_xdg_popup_compute_relative_geometry(Wayland_Xdg_Popup *popup) {
    Output *output              = backend_get_primary_output();
    Rectangle_Integer global_area = { 0, 0, 1280, 720 };
    int parent_x                = 0;
    int parent_y                = 0;
    Managed_Window *root_window = NULL;

    if (output != NULL) {
        global_area = layout_get_usable_work_area(output);
    }

    if (popup->parent_xdg_surface != NULL &&
        wayland_xdg_surface_get_global_origin(popup->parent_xdg_surface, &parent_x, &parent_y, &root_window, 0)) {
        if (output != NULL && root_window != NULL && root_window->mode == WINDOW_MODE_FULLSCREEN) {
            Output *target_output = (root_window->fullscreen_output != NULL) ? root_window->fullscreen_output : output;
            global_area = (Rectangle_Integer) {
                .x      = 0,
                .y      = 0,
                .width  = MAX(1, target_output->width),
                .height = MAX(1, target_output->height),
            };
        }
    }

    Rectangle_Integer constraint_area = {
        .x      = global_area.x - parent_x,
        .y      = global_area.y - parent_y,
        .width  = global_area.width,
        .height = global_area.height,
    };

    return wayland_xdg_positioner_compute_geometry(&popup->positioner_rules, constraint_area);
}

void wayland_xdg_reconstrain_reactive_popups_for_toplevel(Wayland_Xdg_Toplevel *toplevel) {
    if (toplevel == NULL) return;

    Wayland_Xdg_Popup *popup = NULL;

    wl_list_for_each(popup, &wayland_state->xdg_popups, link) {
        if (popup->dismissed || !popup->positioner_rules.reactive || popup->xdg_surface == NULL || popup->resource == NULL) continue;

        if (!popup->xdg_surface->initial_commit_done) continue;

        Managed_Window *root_window = NULL;

        if (popup->parent_xdg_surface == NULL ||
            !wayland_xdg_surface_get_global_origin(popup->parent_xdg_surface, NULL, NULL, &root_window, 0)) {
            continue;
        }

        if (root_window == NULL || root_window->toplevel != toplevel) continue;

        Rectangle_Integer updated = wayland_xdg_popup_compute_relative_geometry(popup);

        if (updated.x == popup->relative_geometry.x &&
            updated.y == popup->relative_geometry.y &&
            updated.width == popup->relative_geometry.width &&
            updated.height == popup->relative_geometry.height) {
            continue;
        }

        popup->relative_geometry = updated;
        xdg_popup_send_configure(popup->resource, updated.x, updated.y, updated.width, updated.height);
        wayland_xdg_surface_send_configure_with_serial(popup->xdg_surface);
    }
}

static void wayland_xdg_surface_apply_clamped_window_geometry(Wayland_Xdg_Surface *xdg_surface) {
    if (xdg_surface == NULL || xdg_surface->surface == NULL) return;

    if (xdg_surface->has_pending_window_geometry) {
        xdg_surface->has_window_geometry         = true;
        xdg_surface->window_geometry             = xdg_surface->pending_window_geometry;
        xdg_surface->has_pending_window_geometry = false;
    }

    if (!xdg_surface->has_window_geometry) return;

    Wayland_Surface *surface   = xdg_surface->surface;
    Rectangle_Integer geometry = xdg_surface->window_geometry;

    if (surface->width > 0 && surface->height > 0) {
        int left   = 0;
        int top    = 0;
        int right  = surface->width;
        int bottom = surface->height;

        Wayland_Subsurface *subsurface = NULL;

        wl_list_for_each(subsurface, &surface->subsurfaces_below, link) {
            if (subsurface->surface == NULL || subsurface->surface->width <= 0 || subsurface->surface->height <= 0) continue;

            left   = MIN(left, subsurface->position_x);
            top    = MIN(top, subsurface->position_y);
            right  = MAX(right, subsurface->position_x + subsurface->surface->width);
            bottom = MAX(bottom, subsurface->position_y + subsurface->surface->height);
        }

        wl_list_for_each(subsurface, &surface->subsurfaces_above, link) {
            if (subsurface->surface == NULL || subsurface->surface->width <= 0 || subsurface->surface->height <= 0) continue;

            left   = MIN(left, subsurface->position_x);
            top    = MIN(top, subsurface->position_y);
            right  = MAX(right, subsurface->position_x + subsurface->surface->width);
            bottom = MAX(bottom, subsurface->position_y + subsurface->surface->height);
        }

        int clamped_left   = clamp_integer(geometry.x, left, right);
        int clamped_top    = clamp_integer(geometry.y, top, bottom);
        int clamped_right  = clamp_integer(geometry.x + geometry.width, left, right);
        int clamped_bottom = clamp_integer(geometry.y + geometry.height, top, bottom);

        if (clamped_right > clamped_left && clamped_bottom > clamped_top) {
            geometry = (Rectangle_Integer) {
                .x      = clamped_left,
                .y      = clamped_top,
                .width  = clamped_right - clamped_left,
                .height = clamped_bottom - clamped_top,
            };
        }
    }

    surface->has_window_geometry = true;
    surface->window_geometry     = geometry;
}

bool wayland_xdg_surface_validate_commit(Wayland_Xdg_Surface *xdg_surface, bool attaching_non_null_buffer) {
    if (xdg_surface == NULL || xdg_surface->resource == NULL) return true;

    if (attaching_non_null_buffer) {
        if (xdg_surface->toplevel == NULL && xdg_surface->popup == NULL) {
            wl_resource_post_error(xdg_surface->resource, XDG_SURFACE_ERROR_NOT_CONSTRUCTED, "xdg_surface has no role assigned");
            return false;
        }

        if (!xdg_surface->configured) {
            wl_resource_post_error(xdg_surface->resource, XDG_SURFACE_ERROR_UNCONFIGURED_BUFFER, "buffer attached before initial configure");
            return false;
        }
    }

    if (xdg_surface->toplevel != NULL && xdg_surface->toplevel->resource != NULL) {
        Wayland_Xdg_Toplevel *toplevel = xdg_surface->toplevel;
        int minimum_width  = toplevel->has_pending_minimum_size ? toplevel->pending_minimum_width : toplevel->minimum_width;
        int minimum_height = toplevel->has_pending_minimum_size ? toplevel->pending_minimum_height : toplevel->minimum_height;
        int maximum_width  = toplevel->has_pending_maximum_size ? toplevel->pending_maximum_width : toplevel->maximum_width;
        int maximum_height = toplevel->has_pending_maximum_size ? toplevel->pending_maximum_height : toplevel->maximum_height;

        if ((maximum_width > 0 && minimum_width > maximum_width) ||
            (maximum_height > 0 && minimum_height > maximum_height)) {
            wl_resource_post_error(toplevel->resource, XDG_TOPLEVEL_ERROR_INVALID_SIZE, "minimum size exceeds maximum size");
            return false;
        }
    }

    return true;
}

void wayland_xdg_surface_handle_commit(Wayland_Xdg_Surface *xdg_surface) {
    if (xdg_surface == NULL || xdg_surface->surface == NULL) return;

    Wayland_Surface *surface = xdg_surface->surface;

    if (xdg_surface->toplevel != NULL) {
        Wayland_Xdg_Toplevel *toplevel = xdg_surface->toplevel;

        if (toplevel->has_pending_minimum_size) {
            toplevel->minimum_width            = toplevel->pending_minimum_width;
            toplevel->minimum_height           = toplevel->pending_minimum_height;
            toplevel->has_pending_minimum_size = false;

            if (toplevel->window != NULL) {
                toplevel->window->minimum_width  = toplevel->minimum_width;
                toplevel->window->minimum_height = toplevel->minimum_height;
            }
        }

        if (toplevel->has_pending_maximum_size) {
            toplevel->maximum_width            = toplevel->pending_maximum_width;
            toplevel->maximum_height           = toplevel->pending_maximum_height;
            toplevel->has_pending_maximum_size = false;

            if (toplevel->window != NULL) {
                toplevel->window->maximum_width  = toplevel->maximum_width;
                toplevel->window->maximum_height = toplevel->maximum_height;
            }
        }

        wayland_toplevel_icon_commit_for_toplevel(toplevel);
    }

    wayland_xdg_surface_apply_clamped_window_geometry(xdg_surface);

    if (xdg_surface->toplevel != NULL) {
        Wayland_Xdg_Toplevel *toplevel = xdg_surface->toplevel;

        if (!surface->mapped && toplevel->window != NULL && toplevel->window->mapped) {
            window_unmap(toplevel->window);
            wayland_xdg_toplevel_handle_unmap(toplevel);
            return;
        }

        if (!xdg_surface->initial_commit_done) {
            xdg_surface->initial_commit_done = true;

            if (toplevel->window == NULL) {
                window_create(toplevel, surface);
            }

            Output *output = backend_get_primary_output();

            if (toplevel->active_drag != NULL && wayland_toplevel_drag_is_active(toplevel->active_drag)) {
                toplevel->window->mode             = WINDOW_MODE_FLOATING;
                toplevel->window->logical_geometry = (Rectangle_Integer) { 0, 0, 0, 0 };
            } else if (output != NULL) {
                if (toplevel->requested_fullscreen) {
                    Output *target_output               = (toplevel->requested_fullscreen_output != NULL) ? toplevel->requested_fullscreen_output : output;
                    toplevel->window->mode              = WINDOW_MODE_FULLSCREEN;
                    toplevel->window->fullscreen_output = toplevel->requested_fullscreen_output;
                    toplevel->window->logical_geometry  = (Rectangle_Integer) {
                        .x      = 0,
                        .y      = 0,
                        .width  = MAX(1, target_output->width),
                        .height = MAX(1, target_output->height),
                    };
                } else if (toplevel->requested_maximized) {
                    toplevel->window->mode             = WINDOW_MODE_MAXIMIZED;
                    toplevel->window->logical_geometry = layout_get_usable_work_area(output);
                } else if (toplevel->parent != NULL && toplevel->parent->window != NULL && toplevel->parent->window->mapped) {
                    Rectangle_Integer work_area       = layout_get_usable_work_area(output);
                    Rectangle_Integer parent_geometry = toplevel->parent->window->logical_geometry;
                    int initial_width                 = clamp_integer(parent_geometry.width / 2, 200, work_area.width);
                    int initial_height                = clamp_integer(parent_geometry.height / 2, 150, work_area.height);
                    int initial_x                     = clamp_integer(parent_geometry.x + (parent_geometry.width - initial_width) / 2, work_area.x, work_area.x + work_area.width - initial_width);
                    int initial_y                     = clamp_integer(parent_geometry.y + (parent_geometry.height - initial_height) / 2, work_area.y, work_area.y + work_area.height - initial_height);

                    toplevel->window->mode                          = WINDOW_MODE_FLOATING;
                    toplevel->window->saved_floating_geometry       = (Rectangle_Integer) { initial_x, initial_y, initial_width, initial_height };
                    toplevel->window->floating_geometry_initialized = true;
                    toplevel->window->logical_geometry              = toplevel->window->saved_floating_geometry;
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
            } else if (toplevel->requested_maximized) {
                toplevel->window->mode = WINDOW_MODE_MAXIMIZED;
            }

            wayland_xdg_toplevel_send_configure_for_window_internal(toplevel->window, true, true);
            return;
        }

        if (surface->mapped && toplevel->window != NULL && !toplevel->window->mapped) {
            window_map(toplevel->window);
        }
    } else if (xdg_surface->popup != NULL) {
        Wayland_Xdg_Popup *popup = xdg_surface->popup;

        if (!surface->mapped && popup->mapped) {
            bool was_grabbed = popup->grabbed;
            wayland_xdg_popup_remove_from_grab_stack(popup);
            popup->mapped = false;
            wayland_xdg_surface_reset_configure_state(xdg_surface);

            if (was_grabbed) {
                wayland_xdg_popup_restore_keyboard_focus();
            }

            return;
        }

        if (!xdg_surface->initial_commit_done) {
            if (popup->parent_xdg_surface == NULL ||
                popup->parent_xdg_surface->surface == NULL ||
                !popup->parent_xdg_surface->surface->mapped) {
                if (xdg_surface->wm_base_resource != NULL) {
                    wl_resource_post_error(xdg_surface->wm_base_resource, XDG_WM_BASE_ERROR_INVALID_POPUP_PARENT, "popup parent is not mapped");
                }
                return;
            }

            xdg_surface->initial_commit_done = true;
            popup->relative_geometry         = wayland_xdg_popup_compute_relative_geometry(popup);

            xdg_popup_send_configure(popup->resource,
                                     popup->relative_geometry.x,
                                     popup->relative_geometry.y,
                                     popup->relative_geometry.width,
                                     popup->relative_geometry.height);
            wayland_xdg_surface_send_configure_with_serial(xdg_surface);
            return;
        }

        bool was_mapped = popup->mapped;
        popup->mapped   = surface->mapped;

        if (!was_mapped && popup->mapped && popup->grabbed) {
            wayland_xdg_popup_restore_keyboard_focus();
        }
    }
}

void wayland_xdg_surface_handle_surface_destroy(Wayland_Surface *surface) {
    Wayland_Xdg_Surface *xdg_surface = surface->xdg_surface;

    if (xdg_surface == NULL) return;

    if (xdg_surface->toplevel != NULL && xdg_surface->toplevel->window != NULL) {
        window_destroy(xdg_surface->toplevel->window);
    }

    if (xdg_surface->popup != NULL) {
        wayland_xdg_popup_remove_from_grab_stack(xdg_surface->popup);
        xdg_surface->popup->mapped = false;
    }

    xdg_surface->surface = NULL;
    surface->xdg_surface = NULL;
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

    if (width <= 0 || height <= 0) {
        wl_resource_post_error(resource, XDG_POSITIONER_ERROR_INVALID_INPUT, "positioner size must be positive");
        return;
    }

    Wayland_Xdg_Positioner *positioner = wl_resource_get_user_data(resource);
    positioner->rules.width            = width;
    positioner->rules.height           = height;
    positioner->rules.has_size         = true;
}

static void wayland_xdg_positioner_set_anchor_rect_request(struct wl_client *client, struct wl_resource *resource, int32_t x, int32_t y, int32_t width, int32_t height) {
    UNUSED(client);

    if (width < 0 || height < 0) {
        wl_resource_post_error(resource, XDG_POSITIONER_ERROR_INVALID_INPUT, "anchor rect size must be non-negative");
        return;
    }

    Wayland_Xdg_Positioner *positioner   = wl_resource_get_user_data(resource);
    positioner->rules.anchor_rectangle   = (Rectangle_Integer) { x, y, width, height };
    positioner->rules.has_anchor_rectangle = true;
}

static void wayland_xdg_positioner_set_anchor_request(struct wl_client *client, struct wl_resource *resource, uint32_t anchor) {
    UNUSED(client);

    if (!wayland_xdg_positioner_is_valid_anchor(anchor)) {
        wl_resource_post_error(resource, XDG_POSITIONER_ERROR_INVALID_INPUT, "invalid anchor enum value");
        return;
    }

    Wayland_Xdg_Positioner *positioner = wl_resource_get_user_data(resource);
    positioner->rules.anchor           = anchor;
}

static void wayland_xdg_positioner_set_gravity_request(struct wl_client *client, struct wl_resource *resource, uint32_t gravity) {
    UNUSED(client);

    if (!wayland_xdg_positioner_is_valid_gravity(gravity)) {
        wl_resource_post_error(resource, XDG_POSITIONER_ERROR_INVALID_INPUT, "invalid gravity enum value");
        return;
    }

    Wayland_Xdg_Positioner *positioner = wl_resource_get_user_data(resource);
    positioner->rules.gravity          = gravity;
}

static void wayland_xdg_positioner_set_constraint_adjustment_request(struct wl_client *client, struct wl_resource *resource, uint32_t constraint_adjustment) {
    UNUSED(client);

    Wayland_Xdg_Positioner *positioner      = wl_resource_get_user_data(resource);
    positioner->rules.constraint_adjustment = constraint_adjustment;
}

static void wayland_xdg_positioner_set_offset_request(struct wl_client *client, struct wl_resource *resource, int32_t x, int32_t y) {
    UNUSED(client);

    Wayland_Xdg_Positioner *positioner = wl_resource_get_user_data(resource);
    positioner->rules.offset_x         = x;
    positioner->rules.offset_y         = y;
}

static void wayland_xdg_positioner_set_reactive_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);

    Wayland_Xdg_Positioner *positioner = wl_resource_get_user_data(resource);
    positioner->rules.reactive         = true;
}

static void wayland_xdg_positioner_set_parent_size_request(struct wl_client *client, struct wl_resource *resource, int32_t parent_width, int32_t parent_height) {
    UNUSED(client);

    Wayland_Xdg_Positioner *positioner = wl_resource_get_user_data(resource);
    positioner->rules.parent_width     = parent_width;
    positioner->rules.parent_height    = parent_height;
    positioner->rules.has_parent_size  = true;
}

static void wayland_xdg_positioner_set_parent_configure_request(struct wl_client *client, struct wl_resource *resource, uint32_t serial) {
    UNUSED(client);

    Wayland_Xdg_Positioner *positioner        = wl_resource_get_user_data(resource);
    positioner->rules.parent_configure_serial = serial;
    positioner->rules.has_parent_configure    = true;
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

static bool wayland_xdg_positioner_is_complete(const Wayland_Xdg_Positioner *positioner) {
    if (positioner == NULL) return false;

    return positioner->rules.has_size &&
           positioner->rules.has_anchor_rectangle &&
           positioner->rules.width > 0 &&
           positioner->rules.height > 0;
}

static void wayland_xdg_toplevel_destroy_handler(struct wl_resource *resource) {
    Wayland_Xdg_Toplevel *toplevel = wl_resource_get_user_data(resource);

    if (toplevel == NULL) return;

    if (toplevel->decoration_resource != NULL) {
        wl_resource_set_user_data(toplevel->decoration_resource, NULL);
        toplevel->decoration_resource = NULL;
    }

    wayland_toplevel_drag_handle_toplevel_destroyed(toplevel);
    wayland_toplevel_icon_clear_for_toplevel(toplevel);
    wayland_xdg_toplevel_reparent_children(toplevel, toplevel->parent);
    wayland_xdg_toplevel_set_parent_internal(toplevel, NULL);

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

    Wayland_Xdg_Toplevel *toplevel = wl_resource_get_user_data(resource);

    if (parent_resource == NULL) {
        wayland_xdg_toplevel_set_parent_internal(toplevel, NULL);
        return;
    }

    Wayland_Xdg_Toplevel *parent_toplevel = wl_resource_get_user_data(parent_resource);

    if (parent_toplevel == NULL) {
        wayland_xdg_toplevel_set_parent_internal(toplevel, NULL);
        return;
    }

    if (parent_toplevel == toplevel) {
        wl_resource_post_error(resource, XDG_TOPLEVEL_ERROR_INVALID_PARENT, "toplevel cannot be its own parent");
        return;
    }

    Wayland_Xdg_Toplevel *ancestor = parent_toplevel->parent;
    int depth                      = 0;

    while (ancestor != NULL && depth < 128) {
        if (ancestor == toplevel) {
            wl_resource_post_error(resource, XDG_TOPLEVEL_ERROR_INVALID_PARENT, "parent relationship creates a cycle");
            return;
        }

        ancestor = ancestor->parent;
        depth += 1;
    }

    if (parent_toplevel->window == NULL || !parent_toplevel->window->mapped) {
        wayland_xdg_toplevel_set_parent_internal(toplevel, NULL);
        return;
    }

    wayland_xdg_toplevel_set_parent_internal(toplevel, parent_toplevel);
}

static void wayland_xdg_toplevel_set_title_request(struct wl_client *client, struct wl_resource *resource, const char *title) {
    UNUSED(client);

    Wayland_Xdg_Toplevel *toplevel = wl_resource_get_user_data(resource);
    const char *safe_title         = (title != NULL) ? title : "";
    char sanitized_title[sizeof(toplevel->title)];

    cstring_copy_sanitized_utf8(sanitized_title, sizeof(sanitized_title), safe_title, strlen(safe_title));

    bool changed = (!toplevel->has_title || strcmp(toplevel->title, sanitized_title) != 0);

    memcpy(toplevel->title, sanitized_title, sizeof(toplevel->title));
    toplevel->has_title = true;

    if (changed && toplevel->window != NULL && toplevel->window->mapped) {
        wayland_foreign_toplevel_notify_title_changed(toplevel->window);
    }
}

static void wayland_xdg_toplevel_set_app_id_request(struct wl_client *client, struct wl_resource *resource, const char *application_id) {
    UNUSED(client);

    Wayland_Xdg_Toplevel *toplevel      = wl_resource_get_user_data(resource);
    const char *safe_application_id     = (application_id != NULL) ? application_id : "";
    char sanitized_application_id[sizeof(toplevel->application_id)];

    cstring_copy_sanitized_utf8(sanitized_application_id, sizeof(sanitized_application_id), safe_application_id, strlen(safe_application_id));

    bool changed = (!toplevel->has_application_id || strcmp(toplevel->application_id, sanitized_application_id) != 0);

    memcpy(toplevel->application_id, sanitized_application_id, sizeof(toplevel->application_id));
    toplevel->has_application_id = true;

    if (changed && toplevel->window != NULL && toplevel->window->mapped) {
        wayland_foreign_toplevel_notify_application_id_changed(toplevel->window);
    }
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
    if (!wayland_seat_validate_input_serial(client, seat_resource, serial)) return;

    Wayland_Xdg_Toplevel *toplevel = wl_resource_get_user_data(resource);

    if (toplevel->window != NULL) {
        input_begin_interactive_move(toplevel->window);
    }
}

static bool wayland_xdg_toplevel_is_valid_resize_edge(uint32_t edges) {
    switch (edges) {
        case XDG_TOPLEVEL_RESIZE_EDGE_NONE:
        case XDG_TOPLEVEL_RESIZE_EDGE_TOP:
        case XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM:
        case XDG_TOPLEVEL_RESIZE_EDGE_LEFT:
        case XDG_TOPLEVEL_RESIZE_EDGE_TOP_LEFT:
        case XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM_LEFT:
        case XDG_TOPLEVEL_RESIZE_EDGE_RIGHT:
        case XDG_TOPLEVEL_RESIZE_EDGE_TOP_RIGHT:
        case XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM_RIGHT:
            return true;
        default:
            return false;
    }
}

static void wayland_xdg_toplevel_resize_request(struct wl_client *client, struct wl_resource *resource, struct wl_resource *seat_resource, uint32_t serial, uint32_t edges) {
    if (!wayland_xdg_toplevel_is_valid_resize_edge(edges)) {
        wl_resource_post_error(resource, XDG_TOPLEVEL_ERROR_INVALID_RESIZE_EDGE, "invalid resize edge value");
        return;
    }

    if (!wayland_seat_validate_input_serial(client, seat_resource, serial)) return;

    Wayland_Xdg_Toplevel *toplevel = wl_resource_get_user_data(resource);

    if (toplevel->window != NULL) {
        input_begin_interactive_resize_with_edges(toplevel->window, edges);
    }
}

static void wayland_xdg_toplevel_set_max_size_request(struct wl_client *client, struct wl_resource *resource, int32_t width, int32_t height) {
    UNUSED(client);

    if (width < 0 || height < 0) {
        wl_resource_post_error(resource, XDG_TOPLEVEL_ERROR_INVALID_SIZE, "maximum size must be non-negative");
        return;
    }

    Wayland_Xdg_Toplevel *toplevel     = wl_resource_get_user_data(resource);
    toplevel->pending_maximum_width    = width;
    toplevel->pending_maximum_height   = height;
    toplevel->has_pending_maximum_size = true;
}

static void wayland_xdg_toplevel_set_min_size_request(struct wl_client *client, struct wl_resource *resource, int32_t width, int32_t height) {
    UNUSED(client);

    if (width < 0 || height < 0) {
        wl_resource_post_error(resource, XDG_TOPLEVEL_ERROR_INVALID_SIZE, "minimum size must be non-negative");
        return;
    }

    Wayland_Xdg_Toplevel *toplevel     = wl_resource_get_user_data(resource);
    toplevel->pending_minimum_width    = width;
    toplevel->pending_minimum_height   = height;
    toplevel->has_pending_minimum_size = true;
}

static void wayland_xdg_toplevel_set_maximized_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);

    Wayland_Xdg_Toplevel *toplevel = wl_resource_get_user_data(resource);
    toplevel->requested_maximized  = true;

    if (toplevel->window != NULL) {
        window_set_maximized(toplevel->window, true);
    }
}

static void wayland_xdg_toplevel_unset_maximized_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);

    Wayland_Xdg_Toplevel *toplevel = wl_resource_get_user_data(resource);
    toplevel->requested_maximized  = false;

    if (toplevel->window != NULL) {
        window_set_maximized(toplevel->window, false);
    }
}

static void wayland_xdg_toplevel_set_fullscreen_request(struct wl_client *client, struct wl_resource *resource, struct wl_resource *output_resource) {
    UNUSED(client);

    Wayland_Xdg_Toplevel *toplevel = wl_resource_get_user_data(resource);
    Output *preferred_output       = (output_resource != NULL) ? wl_resource_get_user_data(output_resource) : NULL;

    toplevel->requested_fullscreen        = true;
    toplevel->requested_fullscreen_output = preferred_output;

    if (toplevel->window != NULL) {
        window_set_fullscreen(toplevel->window, true, preferred_output);
    }
}

static void wayland_xdg_toplevel_unset_fullscreen_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);

    Wayland_Xdg_Toplevel *toplevel        = wl_resource_get_user_data(resource);
    toplevel->requested_fullscreen        = false;
    toplevel->requested_fullscreen_output = NULL;

    if (toplevel->window != NULL) {
        window_set_fullscreen(toplevel->window, false, NULL);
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

    bool was_grabbed = popup->grabbed;
    wayland_xdg_popup_remove_from_grab_stack(popup);

    if (popup->xdg_surface != NULL) {
        popup->xdg_surface->popup = NULL;
    }

    wl_list_remove(&popup->link);
    memory_free(default_allocator, popup);

    if (was_grabbed) {
        wayland_xdg_popup_restore_keyboard_focus();
    }
}

static void wayland_xdg_popup_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);

    Wayland_Xdg_Popup *popup = wl_resource_get_user_data(resource);

    if (popup != NULL && popup->grabbed && !popup->dismissed && !wl_list_empty(&wayland_state->grabbed_popups)) {
        Wayland_Xdg_Popup *topmost = wl_container_of(wayland_state->grabbed_popups.prev, topmost, grab_link);

        if (topmost != popup && popup->xdg_surface != NULL && popup->xdg_surface->wm_base_resource != NULL) {
            wl_resource_post_error(popup->xdg_surface->wm_base_resource, XDG_WM_BASE_ERROR_NOT_THE_TOPMOST_POPUP, "cannot destroy non-topmost grabbed popup");
            return;
        }
    }

    wl_resource_destroy(resource);
}

static void wayland_xdg_popup_grab_request(struct wl_client *client, struct wl_resource *resource, struct wl_resource *seat_resource, uint32_t serial) {
    Wayland_Xdg_Popup *popup = wl_resource_get_user_data(resource);

    if (popup == NULL || popup->xdg_surface == NULL) return;

    if (popup->mapped || popup->xdg_surface->initial_commit_done) {
        wl_resource_post_error(resource, XDG_POPUP_ERROR_INVALID_GRAB, "cannot grab popup after initial commit");
        return;
    }

    Wayland_Xdg_Surface *parent = popup->parent_xdg_surface;

    if (parent == NULL) {
        wl_resource_post_error(resource, XDG_POPUP_ERROR_INVALID_GRAB, "popup has no parent surface");
        return;
    }

    if (parent->popup != NULL) {
        if (parent->popup->dismissed) {
            wayland_xdg_popup_dismiss_single(popup);
            return;
        }

        if (!parent->popup->grabbed) {
            wl_resource_post_error(resource, XDG_POPUP_ERROR_INVALID_GRAB, "parent popup does not have an explicit grab");
            return;
        }
    }

    if (!wayland_seat_validate_input_serial(client, seat_resource, serial)) {
        wayland_xdg_popup_dismiss_single(popup);
        return;
    }

    if (!popup->grabbed) {
        popup->grabbed = true;
        wl_list_insert(wayland_state->grabbed_popups.prev, &popup->grab_link);
    }
}

static void wayland_xdg_popup_reposition_request(struct wl_client *client, struct wl_resource *resource, struct wl_resource *positioner_resource, uint32_t token) {
    UNUSED(client);

    Wayland_Xdg_Popup *popup           = wl_resource_get_user_data(resource);
    Wayland_Xdg_Positioner *positioner = wl_resource_get_user_data(positioner_resource);

    if (popup == NULL || popup->xdg_surface == NULL) return;

    if (!wayland_xdg_positioner_is_complete(positioner)) {
        if (popup->xdg_surface->wm_base_resource != NULL) {
            wl_resource_post_error(popup->xdg_surface->wm_base_resource, XDG_WM_BASE_ERROR_INVALID_POSITIONER, "positioner is incomplete");
        }
        return;
    }

    popup->positioner_rules  = positioner->rules;
    popup->relative_geometry = wayland_xdg_popup_compute_relative_geometry(popup);

    xdg_popup_send_repositioned(resource, token);
    xdg_popup_send_configure(resource,
                             popup->relative_geometry.x,
                             popup->relative_geometry.y,
                             popup->relative_geometry.width,
                             popup->relative_geometry.height);
    wayland_xdg_surface_send_configure_with_serial(popup->xdg_surface);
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

    if (xdg_surface->surface != NULL) {
        if (xdg_surface->surface->xdg_surface == xdg_surface) {
            xdg_surface->surface->xdg_surface = NULL;
        }

        if (xdg_surface->surface->role_object == xdg_surface) {
            xdg_surface->surface->role        = WAYLAND_SURFACE_ROLE_NONE;
            xdg_surface->surface->role_object = NULL;
        }
    }

    if (xdg_surface->xdg_client != NULL && xdg_surface->xdg_client->surface_count > 0) {
        xdg_surface->xdg_client->surface_count -= 1;
    }

    wl_list_remove(&xdg_surface->link);
    memory_free(default_allocator, xdg_surface);
}

static void wayland_xdg_surface_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);

    Wayland_Xdg_Surface *xdg_surface = wl_resource_get_user_data(resource);

    if (xdg_surface != NULL && (xdg_surface->toplevel != NULL || xdg_surface->popup != NULL)) {
        wl_resource_post_error(resource, XDG_SURFACE_ERROR_DEFUNCT_ROLE_OBJECT, "xdg_surface destroyed before its role object");
        return;
    }

    wl_resource_destroy(resource);
}

static void wayland_xdg_surface_get_toplevel_request(struct wl_client *client, struct wl_resource *resource, uint32_t toplevel_id) {
    Wayland_Xdg_Surface *xdg_surface = wl_resource_get_user_data(resource);

    if (xdg_surface->toplevel != NULL || xdg_surface->popup != NULL) {
        wl_resource_post_error(resource, XDG_SURFACE_ERROR_ALREADY_CONSTRUCTED, "xdg_surface already has a role object");
        return;
    }

    if (xdg_surface->surface != NULL && xdg_surface->surface->role != WAYLAND_SURFACE_ROLE_NONE) {
        if (xdg_surface->wm_base_resource != NULL) {
            wl_resource_post_error(xdg_surface->wm_base_resource, XDG_WM_BASE_ERROR_ROLE, "wl_surface already has another role");
        }
        return;
    }

    uint32_t version                      = wl_resource_get_version(resource);
    struct wl_resource *toplevel_resource = wl_resource_create(client, &xdg_toplevel_interface, version, toplevel_id);

    if (toplevel_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Xdg_Toplevel *toplevel = memory_allocate(default_allocator, sizeof(Wayland_Xdg_Toplevel));
    toplevel->resource             = toplevel_resource;
    toplevel->xdg_surface          = xdg_surface;

    wl_list_init(&toplevel->children);
    wl_list_init(&toplevel->parent_link);

    xdg_surface->toplevel = toplevel;

    if (xdg_surface->surface != NULL) {
        xdg_surface->surface->role        = WAYLAND_SURFACE_ROLE_XDG_TOPLEVEL;
        xdg_surface->surface->role_object = xdg_surface;
    }

    wl_list_insert(&wayland_state->xdg_toplevels, &toplevel->link);
    wl_resource_set_implementation(toplevel_resource, &wayland_xdg_toplevel_implementation, toplevel, wayland_xdg_toplevel_destroy_handler);
}

static void wayland_xdg_surface_get_popup_request(struct wl_client *client, struct wl_resource *resource, uint32_t popup_id, struct wl_resource *parent_resource, struct wl_resource *positioner_resource) {
    Wayland_Xdg_Surface *xdg_surface   = wl_resource_get_user_data(resource);
    Wayland_Xdg_Surface *parent        = (parent_resource != NULL) ? wl_resource_get_user_data(parent_resource) : NULL;
    Wayland_Xdg_Positioner *positioner = wl_resource_get_user_data(positioner_resource);

    if (xdg_surface->toplevel != NULL || xdg_surface->popup != NULL) {
        wl_resource_post_error(resource, XDG_SURFACE_ERROR_ALREADY_CONSTRUCTED, "xdg_surface already has a role object");
        return;
    }

    if (xdg_surface->surface != NULL && xdg_surface->surface->role != WAYLAND_SURFACE_ROLE_NONE) {
        if (xdg_surface->wm_base_resource != NULL) {
            wl_resource_post_error(xdg_surface->wm_base_resource, XDG_WM_BASE_ERROR_ROLE, "wl_surface already has another role");
        }
        return;
    }

    if (!wayland_xdg_positioner_is_complete(positioner)) {
        if (xdg_surface->wm_base_resource != NULL) {
            wl_resource_post_error(xdg_surface->wm_base_resource, XDG_WM_BASE_ERROR_INVALID_POSITIONER, "positioner is incomplete");
        }
        return;
    }

    uint32_t version                   = wl_resource_get_version(resource);
    struct wl_resource *popup_resource = wl_resource_create(client, &xdg_popup_interface, version, popup_id);

    if (popup_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Xdg_Popup *popup  = memory_allocate(default_allocator, sizeof(Wayland_Xdg_Popup));
    popup->resource           = popup_resource;
    popup->xdg_surface        = xdg_surface;
    popup->parent_xdg_surface = parent;
    popup->positioner_rules   = positioner->rules;
    popup->relative_geometry  = wayland_xdg_popup_compute_relative_geometry(popup);

    wl_list_init(&popup->grab_link);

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

    if (xdg_surface->toplevel == NULL && xdg_surface->popup == NULL) {
        wl_resource_post_error(resource, XDG_SURFACE_ERROR_NOT_CONSTRUCTED, "xdg_surface has no role assigned");
        return;
    }

    if (width <= 0 || height <= 0) {
        wl_resource_post_error(resource, XDG_SURFACE_ERROR_INVALID_SIZE, "window geometry size must be positive");
        return;
    }

    xdg_surface->has_pending_window_geometry = true;
    xdg_surface->pending_window_geometry     = (Rectangle_Integer) { x, y, width, height };
}

static void wayland_xdg_surface_ack_configure_request(struct wl_client *client, struct wl_resource *resource, uint32_t serial) {
    UNUSED(client);

    Wayland_Xdg_Surface *xdg_surface = wl_resource_get_user_data(resource);

    if (xdg_surface->toplevel == NULL && xdg_surface->popup == NULL) {
        wl_resource_post_error(resource, XDG_SURFACE_ERROR_NOT_CONSTRUCTED, "xdg_surface has no role assigned");
        return;
    }

    int found_index = -1;

    for (int i = 0; i < xdg_surface->sent_configure_serial_count; i++) {
        if (xdg_surface->sent_configure_serials[i] == serial) {
            found_index = i;
            break;
        }
    }

    if (found_index < 0) {
        wl_resource_post_error(resource, XDG_SURFACE_ERROR_INVALID_SERIAL, "invalid or already acknowledged configure serial");
        return;
    }

    int remaining = xdg_surface->sent_configure_serial_count - (found_index + 1);

    for (int i = 0; i < remaining; i++) {
        xdg_surface->sent_configure_serials[i] = xdg_surface->sent_configure_serials[found_index + 1 + i];
    }

    xdg_surface->sent_configure_serial_count        = remaining;
    xdg_surface->has_acknowledged_configure         = true;
    xdg_surface->last_acknowledged_configure_serial = serial;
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

    Wayland_Xdg_Client *xdg_client = wl_resource_get_user_data(resource);

    if (xdg_client != NULL && xdg_client->surface_count > 0) {
        wl_resource_post_error(resource, XDG_WM_BASE_ERROR_DEFUNCT_SURFACES, "xdg_wm_base destroyed before its surfaces");
        return;
    }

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
    Wayland_Xdg_Client *xdg_client = wl_resource_get_user_data(resource);
    Wayland_Surface *surface       = wl_resource_get_user_data(surface_resource);

    if (surface == NULL) {
        wl_resource_post_error(resource, XDG_WM_BASE_ERROR_INVALID_SURFACE_STATE, "invalid wl_surface");
        return;
    }

    if (surface->role != WAYLAND_SURFACE_ROLE_NONE || surface->xdg_surface != NULL) {
        wl_resource_post_error(resource, XDG_WM_BASE_ERROR_ROLE, "wl_surface already has a role or xdg_surface");
        return;
    }

    if (surface->current_buffer_resource != NULL || surface->pending.buffer_resource != NULL || surface->mapped) {
        wl_resource_post_error(resource, XDG_WM_BASE_ERROR_INVALID_SURFACE_STATE, "wl_surface already has a buffer attached");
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
    xdg_surface->xdg_client          = xdg_client;
    xdg_surface->surface             = surface;

    surface->xdg_surface = xdg_surface;

    if (xdg_client != NULL) {
        xdg_client->surface_count += 1;
    }

    wl_list_insert(&wayland_state->xdg_surfaces, &xdg_surface->link);
    wl_resource_set_implementation(xdg_surface_resource, &wayland_xdg_surface_implementation, xdg_surface, wayland_xdg_surface_destroy_handler);
}

static void wayland_xdg_wm_base_pong_request(struct wl_client *client, struct wl_resource *resource, uint32_t serial) {
    UNUSED(client);

    Wayland_Xdg_Client *xdg_client = wl_resource_get_user_data(resource);

    if (xdg_client == NULL) return;

    if (xdg_client->ping_pending && serial == xdg_client->pending_ping_serial) {
        wayland_xdg_client_stop_ping_timer(xdg_client);
        xdg_client->ping_pending = false;
        xdg_client->unresponsive = false;
    }
}

static const struct xdg_wm_base_interface wayland_xdg_wm_base_implementation = {
    .destroy           = wayland_xdg_wm_base_destroy_request,
    .create_positioner = wayland_xdg_wm_base_create_positioner_request,
    .get_xdg_surface   = wayland_xdg_wm_base_get_xdg_surface_request,
    .pong              = wayland_xdg_wm_base_pong_request,
};

static void wayland_xdg_wm_base_bind(struct wl_client *client, void *data, uint32_t version, uint32_t id) {
    UNUSED(data);

    uint32_t bound_version       = MIN(version, 6U);
    struct wl_resource *resource = wl_resource_create(client, &xdg_wm_base_interface, bound_version, id);

    if (resource == NULL) {
        wl_client_post_no_memory(client);
        return;
    }

    Wayland_Xdg_Client *xdg_client = memory_allocate(default_allocator, sizeof(Wayland_Xdg_Client));
    xdg_client->resource           = resource;

    wl_list_insert(&wayland_state->xdg_clients, &xdg_client->link);
    wl_resource_set_implementation(resource, &wayland_xdg_wm_base_implementation, xdg_client, wayland_xdg_client_destroy_handler);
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
    wayland_state->xdg_wm_base_global    = wl_global_create(wayland_state->display, &xdg_wm_base_interface, 6, NULL, wayland_xdg_wm_base_bind);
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
