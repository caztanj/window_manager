void wayland_seat_record_input_serial(struct wl_client *client, u32 serial, bool is_pointer_button);
void input_clear_active_tablet_cursor(Wayland_Tablet_Tool *tool);

static uint32_t wayland_tablet_manager_supported_version(void) {
    return 2U;
}

static bool wayland_tablet_tool_has_button_pressed(const Wayland_Tablet_Tool *tool, u32 button_code) {
    if (tool == NULL) return false;

    for (int i = 0; i < tool->pressed_button_count; i++) {
        if (tool->pressed_buttons[i] == button_code) {
            return true;
        }
    }

    return false;
}

static void wayland_tablet_tool_set_button_pressed(Wayland_Tablet_Tool *tool, u32 button_code, bool pressed) {
    if (tool == NULL) return;

    if (pressed) {
        if (wayland_tablet_tool_has_button_pressed(tool, button_code)) return;

        if (tool->pressed_button_count < MAXIMUM_TABLET_TOOL_BUTTONS) {
            tool->pressed_buttons[tool->pressed_button_count++] = button_code;
        }

        return;
    }

    for (int i = 0; i < tool->pressed_button_count; i++) {
        if (tool->pressed_buttons[i] == button_code) {
            for (int shift_index = i + 1; shift_index < tool->pressed_button_count; shift_index++) {
                tool->pressed_buttons[shift_index - 1] = tool->pressed_buttons[shift_index];
            }

            tool->pressed_button_count -= 1;
            return;
        }
    }
}

static bool wayland_tablet_serial_is_valid_for_client(struct wl_client *client, const Wayland_Tablet_Tool *tool, u32 serial) {
    if (client == NULL || tool == NULL) return false;

    if (tool->last_proximity_in_client == client && tool->last_proximity_in_serial == serial) {
        return true;
    }

    if (tool->focus_surface != NULL && tool->focus_surface->resource != NULL &&
        wl_resource_get_client(tool->focus_surface->resource) == client) {
        for (int i = 0; i < wayland_state->recent_input_serial_count; i++) {
            Wayland_Input_Serial_Entry entry = wayland_state->recent_input_serials[i];

            if (entry.client == client && entry.serial == serial) {
                return true;
            }
        }
    }

    return false;
}

static Wayland_Tablet_Resource *wayland_tablet_find_resource_for_client(Wayland_Tablet *tablet, struct wl_client *client) {
    if (tablet == NULL || client == NULL) return NULL;

    Wayland_Tablet_Resource *tablet_resource = NULL;

    wl_list_for_each(tablet_resource, &tablet->resources, link) {
        if (tablet_resource->resource != NULL && wl_resource_get_client(tablet_resource->resource) == client) {
            return tablet_resource;
        }
    }

    return NULL;
}

static Wayland_Tablet_Resource *wayland_tablet_find_resource_for_seat(Wayland_Tablet *tablet, Wayland_Tablet_Seat_Client *seat_client) {
    if (tablet == NULL || seat_client == NULL) return NULL;

    Wayland_Tablet_Resource *tablet_resource = NULL;

    wl_list_for_each(tablet_resource, &tablet->resources, link) {
        if (tablet_resource->seat_client == seat_client) {
            return tablet_resource;
        }
    }

    return NULL;
}

static Wayland_Tablet *wayland_tablet_resolve_for_pad(Wayland_Tablet_Pad *pad) {
    if (pad == NULL) return NULL;

    if (pad->attached_tablet != NULL && !pad->attached_tablet->removed) {
        return pad->attached_tablet;
    }

    if (pad->device_group != NULL) {
        Wayland_Tablet *tablet = NULL;

        wl_list_for_each(tablet, &wayland_state->tablets, link) {
            if (!tablet->removed && tablet->device_group == pad->device_group) {
                return tablet;
            }
        }
    }

    Wayland_Tablet *single_tablet = NULL;
    int tablet_count              = 0;
    Wayland_Tablet *tablet        = NULL;

    wl_list_for_each(tablet, &wayland_state->tablets, link) {
        if (!tablet->removed) {
            single_tablet = tablet;
            tablet_count += 1;
        }
    }

    return (tablet_count == 1) ? single_tablet : NULL;
}

bool wayland_tablet_client_has_tool_resource(struct wl_client *client, Wayland_Tablet_Tool *tool) {
    if (client == NULL || tool == NULL) return false;

    Wayland_Tablet_Tool_Resource *tool_resource = NULL;

    wl_list_for_each(tool_resource, &tool->resources, link) {
        if (tool_resource->resource != NULL && wl_resource_get_client(tool_resource->resource) == client) {
            return true;
        }
    }

    return false;
}

bool wayland_tablet_surface_is_active_cursor(const Wayland_Surface *surface) {
    if (surface == NULL || wayland_state == NULL) return false;

    Wayland_Tablet_Tool *tool = NULL;

    wl_list_for_each(tool, &wayland_state->tablet_tools, link) {
        if (!tool->removed && tool->cursor_surface == surface) {
            return true;
        }
    }

    return false;
}

void wayland_tablet_handle_cursor_surface_offset(Wayland_Surface *surface, int offset_x, int offset_y) {
    if (surface == NULL || wayland_state == NULL) return;

    Wayland_Tablet_Tool *tool = NULL;

    wl_list_for_each(tool, &wayland_state->tablet_tools, link) {
        if (!tool->removed && tool->cursor_surface == surface) {
            tool->cursor_hotspot_x -= offset_x;
            tool->cursor_hotspot_y -= offset_y;
        }
    }
}

static void wayland_tablet_resource_destroy_handler(struct wl_resource *resource) {
    Wayland_Tablet_Resource *tablet_resource = wl_resource_get_user_data(resource);

    if (tablet_resource == NULL) return;

    wl_list_remove(&tablet_resource->link);
    memory_free(default_allocator, tablet_resource);
}

static void wayland_tablet_resource_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static const struct zwp_tablet_v2_interface wayland_tablet_implementation = {
    .destroy = wayland_tablet_resource_destroy_request,
};

static void wayland_tablet_tool_resource_destroy_handler(struct wl_resource *resource) {
    Wayland_Tablet_Tool_Resource *tool_resource = wl_resource_get_user_data(resource);

    if (tool_resource == NULL) return;

    wl_list_remove(&tool_resource->link);
    memory_free(default_allocator, tool_resource);
}

static void wayland_tablet_tool_set_cursor_request(struct wl_client *client, struct wl_resource *resource, uint32_t serial, struct wl_resource *surface_resource, int32_t hotspot_x, int32_t hotspot_y) {
    Wayland_Tablet_Tool_Resource *tool_resource = wl_resource_get_user_data(resource);

    if (tool_resource == NULL || tool_resource->tool == NULL || tool_resource->tool->removed) return;

    Wayland_Tablet_Tool *tool = tool_resource->tool;
    Wayland_Surface *surface  = (surface_resource != NULL) ? wl_resource_get_user_data(surface_resource) : NULL;

    if (surface != NULL) {
        if ((surface->role != WAYLAND_SURFACE_ROLE_NONE && surface->role != WAYLAND_SURFACE_ROLE_TABLET_TOOL_CURSOR) ||
            surface->xdg_surface != NULL ||
            (surface->role == WAYLAND_SURFACE_ROLE_TABLET_TOOL_CURSOR && surface->role_object != tool)) {
            wl_resource_post_error(resource, ZWP_TABLET_TOOL_V2_ERROR_ROLE, "surface already has a different role");
            return;
        }
    }

    if (!wayland_tablet_serial_is_valid_for_client(client, tool, serial)) return;

    bool client_has_focus = (tool->in_proximity && tool->focus_surface != NULL && tool->focus_surface->resource != NULL &&
                             wl_resource_get_client(tool->focus_surface->resource) == client);
    bool is_same_cursor   = (surface != NULL && surface == tool->cursor_surface);

    if (!client_has_focus && !is_same_cursor) return;

    if (lock_screen_is_locked() || (wayland_session_lock_is_locked() && !wayland_session_lock_is_lock_client(client))) {
        return;
    }

    if (surface == NULL) {
        tool->cursor_surface   = NULL;
        tool->cursor_hidden    = true;
        tool->cursor_hotspot_x = 0;
        tool->cursor_hotspot_y = 0;
        tool->has_cursor_shape = false;
        tool->cursor_shape     = 0;
        backend_schedule_all_outputs();
        return;
    }

    surface->role                             = WAYLAND_SURFACE_ROLE_TABLET_TOOL_CURSOR;
    surface->role_object                      = tool;
    surface->has_input_region                 = true;
    surface->input_region.rectangle_count     = 0;
    surface->pending.has_input_region_update  = false;
    surface->pending.has_input_region         = true;
    surface->pending.input_region.rectangle_count = 0;

    tool->cursor_surface   = surface;
    tool->cursor_hidden    = false;
    tool->cursor_hotspot_x = hotspot_x;
    tool->cursor_hotspot_y = hotspot_y;
    tool->has_cursor_shape = false;
    tool->cursor_shape     = 0;

    backend_schedule_all_outputs();
}

bool wayland_tablet_tool_apply_cursor_shape(struct wl_client *client, Wayland_Tablet_Tool *tool, u32 serial, u32 shape) {
    if (client == NULL || tool == NULL || tool->removed) return false;

    if (!wayland_tablet_serial_is_valid_for_client(client, tool, serial)) return false;

    bool client_has_focus = (tool->in_proximity && tool->focus_surface != NULL && tool->focus_surface->resource != NULL &&
                             wl_resource_get_client(tool->focus_surface->resource) == client);

    if (!client_has_focus) return false;

    if (lock_screen_is_locked() || (wayland_session_lock_is_locked() && !wayland_session_lock_is_lock_client(client))) {
        return false;
    }

    tool->cursor_surface   = NULL;
    tool->cursor_hidden    = false;
    tool->cursor_hotspot_x = 0;
    tool->cursor_hotspot_y = 0;
    tool->has_cursor_shape = true;
    tool->cursor_shape     = shape;

    backend_schedule_all_outputs();
    return true;
}

static void wayland_tablet_tool_resource_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static const struct zwp_tablet_tool_v2_interface wayland_tablet_tool_implementation = {
    .set_cursor = wayland_tablet_tool_set_cursor_request,
    .destroy    = wayland_tablet_tool_resource_destroy_request,
};

static bool wayland_tablet_pad_group_matches_serial(const Wayland_Tablet_Pad_Group *group, struct wl_client *client, u32 serial) {
    if (group == NULL || client == NULL || group->last_mode_switch_client == NULL) return false;

    return group->last_mode_switch_client == client && group->last_mode_switch_serial == serial;
}

static Wayland_Tablet_Pad_Group *wayland_tablet_pad_find_group_for_button(Wayland_Tablet_Pad *pad, u32 button_index) {
    if (pad == NULL) return NULL;

    for (int i = 0; i < pad->group_count; i++) {
        Wayland_Tablet_Pad_Group *group = &pad->groups[i];

        for (int button_position = 0; button_position < group->button_count; button_position++) {
            if (group->buttons[button_position] == button_index) {
                return group;
            }
        }
    }

    return NULL;
}

static Wayland_Tablet_Pad_Group *wayland_tablet_pad_find_group_for_ring(Wayland_Tablet_Pad *pad, u32 ring_index) {
    if (pad == NULL) return NULL;

    for (int i = 0; i < pad->group_count; i++) {
        Wayland_Tablet_Pad_Group *group = &pad->groups[i];

        for (int ring_position = 0; ring_position < group->ring_count; ring_position++) {
            if (group->rings[ring_position] == ring_index) {
                return group;
            }
        }
    }

    return NULL;
}

static Wayland_Tablet_Pad_Group *wayland_tablet_pad_find_group_for_strip(Wayland_Tablet_Pad *pad, u32 strip_index) {
    if (pad == NULL) return NULL;

    for (int i = 0; i < pad->group_count; i++) {
        Wayland_Tablet_Pad_Group *group = &pad->groups[i];

        for (int strip_position = 0; strip_position < group->strip_count; strip_position++) {
            if (group->strips[strip_position] == strip_index) {
                return group;
            }
        }
    }

    return NULL;
}

static Wayland_Tablet_Pad_Group *wayland_tablet_pad_find_group_for_dial(Wayland_Tablet_Pad *pad, u32 dial_index) {
    if (pad == NULL) return NULL;

    for (int i = 0; i < pad->group_count; i++) {
        Wayland_Tablet_Pad_Group *group = &pad->groups[i];

        for (int dial_position = 0; dial_position < group->dial_count; dial_position++) {
            if (group->dials[dial_position] == dial_index) {
                return group;
            }
        }
    }

    return NULL;
}

static void wayland_tablet_pad_ring_destroy_handler(struct wl_resource *resource) {
    Wayland_Tablet_Pad_Ring_Resource *ring_resource = wl_resource_get_user_data(resource);

    if (ring_resource == NULL) return;

    wl_list_remove(&ring_resource->link);
    memory_free(default_allocator, ring_resource);
}

static void wayland_tablet_pad_ring_set_feedback_request(struct wl_client *client, struct wl_resource *resource, const char *description, uint32_t serial) {
    Wayland_Tablet_Pad_Ring_Resource *ring_resource = wl_resource_get_user_data(resource);

    if (ring_resource == NULL || ring_resource->group == NULL || ring_resource->group->pad == NULL) return;

    if (!wayland_tablet_pad_group_matches_serial(ring_resource->group, client, serial)) return;

    if (ring_resource->ring_index < MAXIMUM_TABLET_PAD_CONTROLS) {
        snprintf(ring_resource->group->pad->ring_feedback[ring_resource->ring_index],
                 sizeof(ring_resource->group->pad->ring_feedback[0]),
                 "%s",
                 (description != NULL) ? description : "");
    }
}

static void wayland_tablet_pad_ring_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static const struct zwp_tablet_pad_ring_v2_interface wayland_tablet_pad_ring_implementation = {
    .set_feedback = wayland_tablet_pad_ring_set_feedback_request,
    .destroy      = wayland_tablet_pad_ring_destroy_request,
};

static void wayland_tablet_pad_strip_destroy_handler(struct wl_resource *resource) {
    Wayland_Tablet_Pad_Strip_Resource *strip_resource = wl_resource_get_user_data(resource);

    if (strip_resource == NULL) return;

    wl_list_remove(&strip_resource->link);
    memory_free(default_allocator, strip_resource);
}

static void wayland_tablet_pad_strip_set_feedback_request(struct wl_client *client, struct wl_resource *resource, const char *description, uint32_t serial) {
    Wayland_Tablet_Pad_Strip_Resource *strip_resource = wl_resource_get_user_data(resource);

    if (strip_resource == NULL || strip_resource->group == NULL || strip_resource->group->pad == NULL) return;

    if (!wayland_tablet_pad_group_matches_serial(strip_resource->group, client, serial)) return;

    if (strip_resource->strip_index < MAXIMUM_TABLET_PAD_CONTROLS) {
        snprintf(strip_resource->group->pad->strip_feedback[strip_resource->strip_index],
                 sizeof(strip_resource->group->pad->strip_feedback[0]),
                 "%s",
                 (description != NULL) ? description : "");
    }
}

static void wayland_tablet_pad_strip_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static const struct zwp_tablet_pad_strip_v2_interface wayland_tablet_pad_strip_implementation = {
    .set_feedback = wayland_tablet_pad_strip_set_feedback_request,
    .destroy      = wayland_tablet_pad_strip_destroy_request,
};

static void wayland_tablet_pad_dial_destroy_handler(struct wl_resource *resource) {
    Wayland_Tablet_Pad_Dial_Resource *dial_resource = wl_resource_get_user_data(resource);

    if (dial_resource == NULL) return;

    wl_list_remove(&dial_resource->link);
    memory_free(default_allocator, dial_resource);
}

static void wayland_tablet_pad_dial_set_feedback_request(struct wl_client *client, struct wl_resource *resource, const char *description, uint32_t serial) {
    Wayland_Tablet_Pad_Dial_Resource *dial_resource = wl_resource_get_user_data(resource);

    if (dial_resource == NULL || dial_resource->group == NULL || dial_resource->group->pad == NULL) return;

    if (!wayland_tablet_pad_group_matches_serial(dial_resource->group, client, serial)) return;

    if (dial_resource->dial_index < MAXIMUM_TABLET_PAD_CONTROLS) {
        snprintf(dial_resource->group->pad->dial_feedback[dial_resource->dial_index],
                 sizeof(dial_resource->group->pad->dial_feedback[0]),
                 "%s",
                 (description != NULL) ? description : "");
    }
}

static void wayland_tablet_pad_dial_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static const struct zwp_tablet_pad_dial_v2_interface wayland_tablet_pad_dial_implementation = {
    .set_feedback = wayland_tablet_pad_dial_set_feedback_request,
    .destroy      = wayland_tablet_pad_dial_destroy_request,
};

static void wayland_tablet_pad_group_destroy_handler(struct wl_resource *resource) {
    Wayland_Tablet_Pad_Group_Resource *group_resource = wl_resource_get_user_data(resource);

    if (group_resource == NULL) return;

    Wayland_Tablet_Pad_Ring_Resource *ring_resource               = NULL;
    Wayland_Tablet_Pad_Ring_Resource *temporary_ring_resource     = NULL;
    wl_list_for_each_safe(ring_resource, temporary_ring_resource, &group_resource->ring_resources, link) {
        ring_resource->group = NULL;
        wl_list_remove(&ring_resource->link);
        wl_list_init(&ring_resource->link);
    }

    Wayland_Tablet_Pad_Strip_Resource *strip_resource             = NULL;
    Wayland_Tablet_Pad_Strip_Resource *temporary_strip_resource   = NULL;
    wl_list_for_each_safe(strip_resource, temporary_strip_resource, &group_resource->strip_resources, link) {
        strip_resource->group = NULL;
        wl_list_remove(&strip_resource->link);
        wl_list_init(&strip_resource->link);
    }

    Wayland_Tablet_Pad_Dial_Resource *dial_resource               = NULL;
    Wayland_Tablet_Pad_Dial_Resource *temporary_dial_resource     = NULL;
    wl_list_for_each_safe(dial_resource, temporary_dial_resource, &group_resource->dial_resources, link) {
        dial_resource->group = NULL;
        wl_list_remove(&dial_resource->link);
        wl_list_init(&dial_resource->link);
    }

    wl_list_remove(&group_resource->link);
    wl_list_remove(&group_resource->pad_link);
    memory_free(default_allocator, group_resource);
}

static void wayland_tablet_pad_group_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static const struct zwp_tablet_pad_group_v2_interface wayland_tablet_pad_group_implementation = {
    .destroy = wayland_tablet_pad_group_destroy_request,
};

static void wayland_tablet_pad_resource_destroy_handler(struct wl_resource *resource) {
    Wayland_Tablet_Pad_Resource *pad_resource = wl_resource_get_user_data(resource);

    if (pad_resource == NULL) return;

    Wayland_Tablet_Pad_Group_Resource *group_resource           = NULL;
    Wayland_Tablet_Pad_Group_Resource *temporary_group_resource = NULL;
    wl_list_for_each_safe(group_resource, temporary_group_resource, &pad_resource->group_resources, pad_link) {
        group_resource->pad_resource = NULL;
        wl_list_remove(&group_resource->pad_link);
        wl_list_init(&group_resource->pad_link);
    }

    wl_list_remove(&pad_resource->link);
    memory_free(default_allocator, pad_resource);
}

static void wayland_tablet_pad_set_feedback_request(struct wl_client *client, struct wl_resource *resource, uint32_t button, const char *description, uint32_t serial) {
    Wayland_Tablet_Pad_Resource *pad_resource = wl_resource_get_user_data(resource);

    if (pad_resource == NULL || pad_resource->pad == NULL || pad_resource->pad->removed) return;

    Wayland_Tablet_Pad_Group *group = wayland_tablet_pad_find_group_for_button(pad_resource->pad, button);

    if (group == NULL || !wayland_tablet_pad_group_matches_serial(group, client, serial)) return;

    if (button < MAXIMUM_TABLET_PAD_BUTTONS) {
        snprintf(pad_resource->pad->button_feedback[button],
                 sizeof(pad_resource->pad->button_feedback[0]),
                 "%s",
                 (description != NULL) ? description : "");
    }
}

static void wayland_tablet_pad_resource_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static const struct zwp_tablet_pad_v2_interface wayland_tablet_pad_implementation = {
    .set_feedback = wayland_tablet_pad_set_feedback_request,
    .destroy      = wayland_tablet_pad_resource_destroy_request,
};

static void wayland_tablet_advertise_to_seat(Wayland_Tablet *tablet, Wayland_Tablet_Seat_Client *seat_client) {
    if (tablet == NULL || tablet->removed || seat_client == NULL || seat_client->resource == NULL) return;

    struct wl_client *client          = wl_resource_get_client(seat_client->resource);
    uint32_t version                  = wl_resource_get_version(seat_client->resource);
    struct wl_resource *wl_resource_item = wl_resource_create(client, &zwp_tablet_v2_interface, version, 0);

    if (wl_resource_item == NULL) return;

    Wayland_Tablet_Resource *tablet_resource = memory_allocate(default_allocator, sizeof(Wayland_Tablet_Resource));
    tablet_resource->resource                = wl_resource_item;
    tablet_resource->tablet                  = tablet;
    tablet_resource->seat_client             = seat_client;

    wl_list_insert(&tablet->resources, &tablet_resource->link);
    wl_resource_set_implementation(wl_resource_item, &wayland_tablet_implementation, tablet_resource, wayland_tablet_resource_destroy_handler);

    zwp_tablet_seat_v2_send_tablet_added(seat_client->resource, wl_resource_item);

    if (tablet->name[0] != '\0') {
        zwp_tablet_v2_send_name(wl_resource_item, tablet->name);
    }

    if (tablet->has_vendor_product_identifier) {
        zwp_tablet_v2_send_id(wl_resource_item, tablet->vendor_identifier, tablet->product_identifier);
    }

    for (int i = 0; i < tablet->path_count; i++) {
        if (tablet->paths[i][0] != '\0') {
            zwp_tablet_v2_send_path(wl_resource_item, tablet->paths[i]);
        }
    }

    if (tablet->has_bus_type && version >= ZWP_TABLET_V2_BUSTYPE_SINCE_VERSION) {
        zwp_tablet_v2_send_bustype(wl_resource_item, tablet->bus_type);
    }

    zwp_tablet_v2_send_done(wl_resource_item);
}

static void wayland_tablet_tool_advertise_to_seat(Wayland_Tablet_Tool *tool, Wayland_Tablet_Seat_Client *seat_client) {
    if (tool == NULL || tool->removed || seat_client == NULL || seat_client->resource == NULL) return;

    struct wl_client *client          = wl_resource_get_client(seat_client->resource);
    uint32_t version                  = wl_resource_get_version(seat_client->resource);
    struct wl_resource *wl_resource_item = wl_resource_create(client, &zwp_tablet_tool_v2_interface, version, 0);

    if (wl_resource_item == NULL) return;

    Wayland_Tablet_Tool_Resource *tool_resource = memory_allocate(default_allocator, sizeof(Wayland_Tablet_Tool_Resource));
    tool_resource->resource                     = wl_resource_item;
    tool_resource->tool                         = tool;
    tool_resource->seat_client                  = seat_client;

    wl_list_insert(&tool->resources, &tool_resource->link);
    wl_resource_set_implementation(wl_resource_item, &wayland_tablet_tool_implementation, tool_resource, wayland_tablet_tool_resource_destroy_handler);

    zwp_tablet_seat_v2_send_tool_added(seat_client->resource, wl_resource_item);
    zwp_tablet_tool_v2_send_type(wl_resource_item, tool->tool_type);

    if (tool->has_hardware_serial) {
        u32 serial_high = (u32)(tool->hardware_serial >> 32);
        u32 serial_low  = (u32)(tool->hardware_serial & 0xFFFFFFFFULL);
        zwp_tablet_tool_v2_send_hardware_serial(wl_resource_item, serial_high, serial_low);
    }

    if (tool->has_hardware_identifier_wacom) {
        u32 identifier_high = (u32)(tool->hardware_identifier_wacom >> 32);
        u32 identifier_low  = (u32)(tool->hardware_identifier_wacom & 0xFFFFFFFFULL);
        zwp_tablet_tool_v2_send_hardware_id_wacom(wl_resource_item, identifier_high, identifier_low);
    }

    static const u32 capabilities[] = {
        ZWP_TABLET_TOOL_V2_CAPABILITY_TILT,
        ZWP_TABLET_TOOL_V2_CAPABILITY_PRESSURE,
        ZWP_TABLET_TOOL_V2_CAPABILITY_DISTANCE,
        ZWP_TABLET_TOOL_V2_CAPABILITY_ROTATION,
        ZWP_TABLET_TOOL_V2_CAPABILITY_SLIDER,
        ZWP_TABLET_TOOL_V2_CAPABILITY_WHEEL,
    };

    for (int i = 0; i < (int)(sizeof(capabilities) / sizeof(capabilities[0])); i++) {
        if ((tool->capability_mask & (1U << capabilities[i])) != 0) {
            zwp_tablet_tool_v2_send_capability(wl_resource_item, capabilities[i]);
        }
    }

    zwp_tablet_tool_v2_send_done(wl_resource_item);
}

static void wayland_tablet_pad_advertise_to_seat(Wayland_Tablet_Pad *pad, Wayland_Tablet_Seat_Client *seat_client) {
    if (pad == NULL || pad->removed || seat_client == NULL || seat_client->resource == NULL) return;

    struct wl_client *client          = wl_resource_get_client(seat_client->resource);
    uint32_t version                  = wl_resource_get_version(seat_client->resource);
    struct wl_resource *wl_resource_item = wl_resource_create(client, &zwp_tablet_pad_v2_interface, version, 0);

    if (wl_resource_item == NULL) return;

    Wayland_Tablet_Pad_Resource *pad_resource = memory_allocate(default_allocator, sizeof(Wayland_Tablet_Pad_Resource));
    pad_resource->resource                    = wl_resource_item;
    pad_resource->pad                         = pad;
    pad_resource->seat_client                 = seat_client;
    wl_list_init(&pad_resource->group_resources);

    wl_list_insert(&pad->resources, &pad_resource->link);
    wl_resource_set_implementation(wl_resource_item, &wayland_tablet_pad_implementation, pad_resource, wayland_tablet_pad_resource_destroy_handler);

    zwp_tablet_seat_v2_send_pad_added(seat_client->resource, wl_resource_item);

    for (int i = 0; i < pad->group_count; i++) {
        Wayland_Tablet_Pad_Group *group              = &pad->groups[i];
        struct wl_resource *group_wl_resource        = wl_resource_create(client, &zwp_tablet_pad_group_v2_interface, version, 0);

        if (group_wl_resource == NULL) continue;

        Wayland_Tablet_Pad_Group_Resource *group_resource = memory_allocate(default_allocator, sizeof(Wayland_Tablet_Pad_Group_Resource));
        group_resource->resource                          = group_wl_resource;
        group_resource->group                             = group;
        group_resource->pad_resource                      = pad_resource;
        wl_list_init(&group_resource->ring_resources);
        wl_list_init(&group_resource->strip_resources);
        wl_list_init(&group_resource->dial_resources);

        wl_list_insert(&group->resources, &group_resource->link);
        wl_list_insert(&pad_resource->group_resources, &group_resource->pad_link);
        wl_resource_set_implementation(group_wl_resource, &wayland_tablet_pad_group_implementation, group_resource, wayland_tablet_pad_group_destroy_handler);

        zwp_tablet_pad_v2_send_group(wl_resource_item, group_wl_resource);

        struct wl_array button_array;
        wl_array_init(&button_array);

        for (int button_position = 0; button_position < group->button_count; button_position++) {
            u32 *entry = wl_array_add(&button_array, sizeof(u32));

            if (entry != NULL) {
                *entry = group->buttons[button_position];
            }
        }

        zwp_tablet_pad_group_v2_send_buttons(group_wl_resource, &button_array);
        wl_array_release(&button_array);

        for (int ring_position = 0; ring_position < group->ring_count; ring_position++) {
            struct wl_resource *ring_wl_resource = wl_resource_create(client, &zwp_tablet_pad_ring_v2_interface, version, 0);

            if (ring_wl_resource == NULL) continue;

            Wayland_Tablet_Pad_Ring_Resource *ring_resource = memory_allocate(default_allocator, sizeof(Wayland_Tablet_Pad_Ring_Resource));
            ring_resource->resource                         = ring_wl_resource;
            ring_resource->group                            = group;
            ring_resource->ring_index                       = group->rings[ring_position];

            wl_list_insert(&group_resource->ring_resources, &ring_resource->link);
            wl_resource_set_implementation(ring_wl_resource, &wayland_tablet_pad_ring_implementation, ring_resource, wayland_tablet_pad_ring_destroy_handler);
            zwp_tablet_pad_group_v2_send_ring(group_wl_resource, ring_wl_resource);
        }

        for (int strip_position = 0; strip_position < group->strip_count; strip_position++) {
            struct wl_resource *strip_wl_resource = wl_resource_create(client, &zwp_tablet_pad_strip_v2_interface, version, 0);

            if (strip_wl_resource == NULL) continue;

            Wayland_Tablet_Pad_Strip_Resource *strip_resource = memory_allocate(default_allocator, sizeof(Wayland_Tablet_Pad_Strip_Resource));
            strip_resource->resource                          = strip_wl_resource;
            strip_resource->group                             = group;
            strip_resource->strip_index                       = group->strips[strip_position];

            wl_list_insert(&group_resource->strip_resources, &strip_resource->link);
            wl_resource_set_implementation(strip_wl_resource, &wayland_tablet_pad_strip_implementation, strip_resource, wayland_tablet_pad_strip_destroy_handler);
            zwp_tablet_pad_group_v2_send_strip(group_wl_resource, strip_wl_resource);
        }

        if (version >= ZWP_TABLET_PAD_GROUP_V2_DIAL_SINCE_VERSION) {
            for (int dial_position = 0; dial_position < group->dial_count; dial_position++) {
                struct wl_resource *dial_wl_resource = wl_resource_create(client, &zwp_tablet_pad_dial_v2_interface, version, 0);

                if (dial_wl_resource == NULL) continue;

                Wayland_Tablet_Pad_Dial_Resource *dial_resource = memory_allocate(default_allocator, sizeof(Wayland_Tablet_Pad_Dial_Resource));
                dial_resource->resource                         = dial_wl_resource;
                dial_resource->group                            = group;
                dial_resource->dial_index                       = group->dials[dial_position];

                wl_list_insert(&group_resource->dial_resources, &dial_resource->link);
                wl_resource_set_implementation(dial_wl_resource, &wayland_tablet_pad_dial_implementation, dial_resource, wayland_tablet_pad_dial_destroy_handler);
                zwp_tablet_pad_group_v2_send_dial(group_wl_resource, dial_wl_resource);
            }
        }

        if (group->mode_count > 1) {
            zwp_tablet_pad_group_v2_send_modes(group_wl_resource, group->mode_count);
        }

        zwp_tablet_pad_group_v2_send_done(group_wl_resource);
    }

    if (pad->path[0] != '\0') {
        zwp_tablet_pad_v2_send_path(wl_resource_item, pad->path);
    }

    if (pad->button_count > 0) {
        zwp_tablet_pad_v2_send_buttons(wl_resource_item, pad->button_count);
    }

    zwp_tablet_pad_v2_send_done(wl_resource_item);
}

static void wayland_tablet_pad_send_enter_to_resource(Wayland_Tablet_Pad *pad, Wayland_Tablet_Pad_Resource *pad_resource, Wayland_Tablet *tablet, Wayland_Surface *surface) {
    if (pad == NULL || pad_resource == NULL || pad_resource->resource == NULL || tablet == NULL || surface == NULL || surface->resource == NULL) return;

    struct wl_client *client                 = wl_resource_get_client(pad_resource->resource);
    Wayland_Tablet_Resource *tablet_resource = wayland_tablet_find_resource_for_seat(tablet, pad_resource->seat_client);

    if (tablet_resource == NULL || tablet_resource->resource == NULL) {
        tablet_resource = wayland_tablet_find_resource_for_client(tablet, client);
    }

    if (tablet_resource == NULL || tablet_resource->resource == NULL) return;

    u32 enter_serial      = wayland_next_serial();
    u32 time_milliseconds = (u32)(platform_get_time_nanoseconds() / 1000000ULL);

    zwp_tablet_pad_v2_send_enter(pad_resource->resource, enter_serial, tablet_resource->resource, surface->resource);

    Wayland_Tablet_Pad_Group_Resource *group_resource = NULL;

    wl_list_for_each(group_resource, &pad_resource->group_resources, pad_link) {
        if (group_resource->resource == NULL || group_resource->group == NULL) continue;

        u32 mode_serial                                 = wayland_next_serial();
        group_resource->group->last_mode_switch_serial  = mode_serial;
        group_resource->group->last_mode_switch_client  = client;

        zwp_tablet_pad_group_v2_send_mode_switch(group_resource->resource, time_milliseconds, mode_serial, group_resource->group->current_mode);
    }
}

static void wayland_tablet_pad_send_leave_internal(Wayland_Tablet_Pad *pad) {
    if (pad == NULL || pad->focus_surface == NULL) return;

    Wayland_Surface *previous_surface = pad->focus_surface;
    pad->focus_surface                = NULL;
    pad->focus_tablet                 = NULL;

    if (previous_surface->resource == NULL) return;

    struct wl_client *previous_client         = wl_resource_get_client(previous_surface->resource);
    Wayland_Tablet_Pad_Resource *pad_resource = NULL;

    wl_list_for_each(pad_resource, &pad->resources, link) {
        if (pad_resource->resource != NULL && wl_resource_get_client(pad_resource->resource) == previous_client) {
            zwp_tablet_pad_v2_send_leave(pad_resource->resource, wayland_next_serial(), previous_surface->resource);
        }
    }
}

void wayland_tablet_update_pad_focus(Wayland_Surface *surface) {
    if (wayland_state == NULL) return;

    Wayland_Tablet_Pad *pad = NULL;

    wl_list_for_each(pad, &wayland_state->tablet_pads, link) {
        if (pad->removed) continue;

        Wayland_Tablet *target_tablet = (surface != NULL) ? wayland_tablet_resolve_for_pad(pad) : NULL;

        if (pad->focus_surface == surface && pad->focus_tablet == target_tablet) {
            continue;
        }

        if (pad->focus_surface != NULL) {
            wayland_tablet_pad_send_leave_internal(pad);
        }

        if (surface == NULL || surface->resource == NULL || target_tablet == NULL) {
            continue;
        }

        struct wl_client *target_client           = wl_resource_get_client(surface->resource);
        bool sent_to_client                       = false;
        Wayland_Tablet_Pad_Resource *pad_resource = NULL;

        wl_list_for_each(pad_resource, &pad->resources, link) {
            if (pad_resource->resource != NULL && wl_resource_get_client(pad_resource->resource) == target_client) {
                wayland_tablet_pad_send_enter_to_resource(pad, pad_resource, target_tablet, surface);
                sent_to_client = true;
            }
        }

        if (sent_to_client) {
            pad->focus_surface = surface;
            pad->focus_tablet  = target_tablet;
        }
    }
}

static void wayland_tablet_seat_destroy_handler(struct wl_resource *resource) {
    Wayland_Tablet_Seat_Client *seat_client = wl_resource_get_user_data(resource);

    if (seat_client == NULL) return;

    Wayland_Tablet *tablet = NULL;
    wl_list_for_each(tablet, &wayland_state->tablets, link) {
        Wayland_Tablet_Resource *tablet_resource = NULL;

        wl_list_for_each(tablet_resource, &tablet->resources, link) {
            if (tablet_resource->seat_client == seat_client) {
                tablet_resource->seat_client = NULL;
            }
        }
    }

    Wayland_Tablet_Tool *tool = NULL;
    wl_list_for_each(tool, &wayland_state->tablet_tools, link) {
        Wayland_Tablet_Tool_Resource *tool_resource = NULL;

        wl_list_for_each(tool_resource, &tool->resources, link) {
            if (tool_resource->seat_client == seat_client) {
                tool_resource->seat_client = NULL;
            }
        }
    }

    Wayland_Tablet_Pad *pad = NULL;
    wl_list_for_each(pad, &wayland_state->tablet_pads, link) {
        Wayland_Tablet_Pad_Resource *pad_resource = NULL;

        wl_list_for_each(pad_resource, &pad->resources, link) {
            if (pad_resource->seat_client == seat_client) {
                pad_resource->seat_client = NULL;
            }
        }
    }

    wl_list_remove(&seat_client->link);
    memory_free(default_allocator, seat_client);
}

static void wayland_tablet_seat_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static const struct zwp_tablet_seat_v2_interface wayland_tablet_seat_implementation = {
    .destroy = wayland_tablet_seat_destroy_request,
};

static void wayland_tablet_manager_get_tablet_seat_request(struct wl_client *client, struct wl_resource *resource, uint32_t tablet_seat_identifier, struct wl_resource *seat_resource) {
    Wayland_Seat_Client *transient_check = (seat_resource != NULL) ? wl_resource_get_user_data(seat_resource) : NULL;

    uint32_t version                     = wl_resource_get_version(resource);
    struct wl_resource *wl_resource_item = wl_resource_create(client, &zwp_tablet_seat_v2_interface, version, tablet_seat_identifier);

    if (wl_resource_item == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Tablet_Seat_Client *seat_client = memory_allocate(default_allocator, sizeof(Wayland_Tablet_Seat_Client));
    seat_client->resource                   = wl_resource_item;

    if (transient_check != NULL && transient_check->is_transient_seat) {
        wl_list_init(&seat_client->link);
        wl_resource_set_implementation(wl_resource_item, &wayland_tablet_seat_implementation, seat_client, wayland_tablet_seat_destroy_handler);
        return;
    }

    wl_list_insert(&wayland_state->tablet_seats, &seat_client->link);
    wl_resource_set_implementation(wl_resource_item, &wayland_tablet_seat_implementation, seat_client, wayland_tablet_seat_destroy_handler);

    Wayland_Tablet *tablet = NULL;
    wl_list_for_each(tablet, &wayland_state->tablets, link) {
        wayland_tablet_advertise_to_seat(tablet, seat_client);
    }

    Wayland_Tablet_Tool *tool = NULL;
    wl_list_for_each(tool, &wayland_state->tablet_tools, link) {
        wayland_tablet_tool_advertise_to_seat(tool, seat_client);
    }

    Wayland_Tablet_Pad *pad = NULL;
    wl_list_for_each(pad, &wayland_state->tablet_pads, link) {
        wayland_tablet_pad_advertise_to_seat(pad, seat_client);
    }

    Wayland_Surface *keyboard_focus = wayland_state->keyboard_focus;

    if (!lock_screen_is_locked() && !launcher_is_open() &&
        (!wayland_session_lock_is_locked() || wayland_session_lock_surface_belongs_to_active_lock(keyboard_focus)) &&
        keyboard_focus != NULL && keyboard_focus->resource != NULL &&
        wl_resource_get_client(keyboard_focus->resource) == client) {
        wl_list_for_each(pad, &wayland_state->tablet_pads, link) {
            if (pad->removed) continue;

            Wayland_Tablet *target_tablet = wayland_tablet_resolve_for_pad(pad);

            if (target_tablet == NULL) continue;

            Wayland_Tablet_Pad_Resource *pad_resource = NULL;

            wl_list_for_each(pad_resource, &pad->resources, link) {
                if (pad_resource->seat_client == seat_client) {
                    wayland_tablet_pad_send_enter_to_resource(pad, pad_resource, target_tablet, keyboard_focus);
                    pad->focus_surface = keyboard_focus;
                    pad->focus_tablet  = target_tablet;
                }
            }
        }
    }
}

static void wayland_tablet_manager_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static const struct zwp_tablet_manager_v2_interface wayland_tablet_manager_implementation = {
    .get_tablet_seat = wayland_tablet_manager_get_tablet_seat_request,
    .destroy         = wayland_tablet_manager_destroy_request,
};

static void wayland_tablet_manager_bind(struct wl_client *client, void *data, uint32_t version, uint32_t identifier) {
    UNUSED(data);

    uint32_t bound_version       = MIN(version, wayland_tablet_manager_supported_version());
    struct wl_resource *resource = wl_resource_create(client, &zwp_tablet_manager_v2_interface, bound_version, identifier);

    if (resource == NULL) {
        wl_client_post_no_memory(client);
        return;
    }

    wl_resource_set_implementation(resource, &wayland_tablet_manager_implementation, NULL, NULL);
}

Wayland_Tablet *wayland_tablet_add_device(const Tablet_Device_Description *description) {
    if (wayland_state == NULL || description == NULL) return NULL;

    Wayland_Tablet *tablet              = memory_allocate(default_allocator, sizeof(Wayland_Tablet));
    tablet->backend_device              = description->backend_device;
    tablet->device_group                = description->device_group;
    tablet->vendor_identifier           = description->vendor_identifier;
    tablet->product_identifier          = description->product_identifier;
    tablet->has_vendor_product_identifier = description->has_vendor_product_identifier;
    tablet->bus_type                    = description->bus_type;
    tablet->has_bus_type                = description->has_bus_type;
    wl_list_init(&tablet->resources);

    if (description->name != NULL) {
        snprintf(tablet->name, sizeof(tablet->name), "%s", description->name);
    }

    int path_limit     = MIN(description->path_count, MAXIMUM_TABLET_PATHS);
    tablet->path_count = 0;

    for (int i = 0; i < path_limit; i++) {
        if (description->paths[i] != NULL && description->paths[i][0] != '\0') {
            snprintf(tablet->paths[tablet->path_count], sizeof(tablet->paths[0]), "%s", description->paths[i]);
            tablet->path_count += 1;
        }
    }

    wl_list_insert(&wayland_state->tablets, &tablet->link);

    Wayland_Tablet_Seat_Client *seat_client = NULL;

    wl_list_for_each(seat_client, &wayland_state->tablet_seats, link) {
        wayland_tablet_advertise_to_seat(tablet, seat_client);
    }

    Wayland_Tablet_Pad *pad = NULL;

    wl_list_for_each(pad, &wayland_state->tablet_pads, link) {
        if (pad->attached_tablet == NULL && pad->device_group != NULL && tablet->device_group == pad->device_group) {
            pad->attached_tablet = tablet;
        }
    }

    return tablet;
}

Wayland_Tablet *wayland_tablet_find_by_backend_device(void *backend_device) {
    if (wayland_state == NULL || backend_device == NULL) return NULL;

    Wayland_Tablet *tablet = NULL;

    wl_list_for_each(tablet, &wayland_state->tablets, link) {
        if (!tablet->removed && tablet->backend_device == backend_device) {
            return tablet;
        }
    }

    return NULL;
}

Wayland_Tablet_Tool *wayland_tablet_add_tool(const Tablet_Tool_Description *description) {
    if (wayland_state == NULL || description == NULL) return NULL;

    Wayland_Tablet_Tool *tool            = memory_allocate(default_allocator, sizeof(Wayland_Tablet_Tool));
    tool->backend_tool                   = description->backend_tool;
    tool->owner_tablet                   = description->owner_tablet;
    tool->tool_type                      = description->tool_type;
    tool->hardware_serial                = description->hardware_serial;
    tool->has_hardware_serial            = description->has_hardware_serial;
    tool->hardware_identifier_wacom      = description->hardware_identifier_wacom;
    tool->has_hardware_identifier_wacom  = description->has_hardware_identifier_wacom;
    tool->capability_mask                = description->capability_mask;
    wl_list_init(&tool->resources);

    wl_list_insert(&wayland_state->tablet_tools, &tool->link);

    Wayland_Tablet_Seat_Client *seat_client = NULL;

    wl_list_for_each(seat_client, &wayland_state->tablet_seats, link) {
        wayland_tablet_tool_advertise_to_seat(tool, seat_client);
    }

    return tool;
}

Wayland_Tablet_Tool *wayland_tablet_find_tool(void *backend_tool, Wayland_Tablet *owner_tablet) {
    if (wayland_state == NULL || backend_tool == NULL) return NULL;

    Wayland_Tablet_Tool *tool = NULL;

    wl_list_for_each(tool, &wayland_state->tablet_tools, link) {
        if (tool->removed || tool->backend_tool != backend_tool) continue;

        if (tool->owner_tablet == NULL || tool->owner_tablet == owner_tablet) {
            return tool;
        }
    }

    return NULL;
}

Wayland_Tablet_Pad *wayland_tablet_add_pad(const Tablet_Pad_Description *description) {
    if (wayland_state == NULL || description == NULL) return NULL;

    Wayland_Tablet_Pad *pad = memory_allocate(default_allocator, sizeof(Wayland_Tablet_Pad));
    pad->backend_device     = description->backend_device;
    pad->device_group       = description->device_group;
    pad->attached_tablet    = description->attached_tablet;
    pad->button_count       = description->button_count;
    pad->ring_count         = description->ring_count;
    pad->strip_count        = description->strip_count;
    pad->dial_count         = description->dial_count;
    wl_list_init(&pad->resources);

    if (description->path != NULL) {
        snprintf(pad->path, sizeof(pad->path), "%s", description->path);
    }

    if (pad->attached_tablet == NULL && pad->device_group != NULL) {
        Wayland_Tablet *tablet = NULL;

        wl_list_for_each(tablet, &wayland_state->tablets, link) {
            if (!tablet->removed && tablet->device_group == pad->device_group) {
                pad->attached_tablet = tablet;
                break;
            }
        }
    }

    int group_limit  = MIN(description->group_count, MAXIMUM_TABLET_PAD_GROUPS);
    pad->group_count = group_limit;

    for (int i = 0; i < group_limit; i++) {
        const Tablet_Pad_Group_Description *source_group = &description->groups[i];
        Wayland_Tablet_Pad_Group *destination_group      = &pad->groups[i];

        destination_group->pad          = pad;
        destination_group->index        = (u32)i;
        destination_group->mode_count   = MAX(1U, source_group->mode_count);
        destination_group->current_mode = (source_group->current_mode < destination_group->mode_count) ? source_group->current_mode : 0U;
        destination_group->button_count = MIN(source_group->button_count, MAXIMUM_TABLET_PAD_BUTTONS);
        destination_group->ring_count   = MIN(source_group->ring_count, MAXIMUM_TABLET_PAD_CONTROLS);
        destination_group->strip_count  = MIN(source_group->strip_count, MAXIMUM_TABLET_PAD_CONTROLS);
        destination_group->dial_count   = MIN(source_group->dial_count, MAXIMUM_TABLET_PAD_CONTROLS);
        wl_list_init(&destination_group->resources);

        for (int button_position = 0; button_position < destination_group->button_count; button_position++) {
            destination_group->buttons[button_position] = source_group->buttons[button_position];
        }

        for (int ring_position = 0; ring_position < destination_group->ring_count; ring_position++) {
            destination_group->rings[ring_position] = source_group->rings[ring_position];
        }

        for (int strip_position = 0; strip_position < destination_group->strip_count; strip_position++) {
            destination_group->strips[strip_position] = source_group->strips[strip_position];
        }

        for (int dial_position = 0; dial_position < destination_group->dial_count; dial_position++) {
            destination_group->dials[dial_position] = source_group->dials[dial_position];
        }
    }

    if (pad->group_count == 0) {
        pad->group_count             = 1;
        pad->groups[0].pad           = pad;
        pad->groups[0].index         = 0U;
        pad->groups[0].mode_count    = 1U;
        pad->groups[0].current_mode  = 0U;
        wl_list_init(&pad->groups[0].resources);
    }

    wl_list_insert(&wayland_state->tablet_pads, &pad->link);

    Wayland_Tablet_Seat_Client *seat_client = NULL;

    wl_list_for_each(seat_client, &wayland_state->tablet_seats, link) {
        wayland_tablet_pad_advertise_to_seat(pad, seat_client);
    }

    if (!lock_screen_is_locked() && !launcher_is_open() &&
        (!wayland_session_lock_is_locked() || wayland_session_lock_surface_belongs_to_active_lock(wayland_state->keyboard_focus)) &&
        wayland_state->keyboard_focus != NULL) {
        wayland_tablet_update_pad_focus(wayland_state->keyboard_focus);
    }

    return pad;
}

Wayland_Tablet_Pad *wayland_tablet_find_pad_by_backend_device(void *backend_device) {
    if (wayland_state == NULL || backend_device == NULL) return NULL;

    Wayland_Tablet_Pad *pad = NULL;

    wl_list_for_each(pad, &wayland_state->tablet_pads, link) {
        if (!pad->removed && pad->backend_device == backend_device) {
            return pad;
        }
    }

    return NULL;
}

void wayland_tablet_tool_leave_focus(Wayland_Tablet_Tool *tool, u32 time_milliseconds, bool release_buttons) {
    if (tool == NULL) return;

    Wayland_Surface *focus_surface = tool->focus_surface;
    bool was_tip_down              = tool->tip_down;

    if (focus_surface != NULL && focus_surface->resource != NULL) {
        struct wl_client *client                    = wl_resource_get_client(focus_surface->resource);
        Wayland_Tablet_Tool_Resource *tool_resource = NULL;

        wl_list_for_each(tool_resource, &tool->resources, link) {
            if (tool_resource->resource == NULL || wl_resource_get_client(tool_resource->resource) != client) continue;

            if (was_tip_down) {
                zwp_tablet_tool_v2_send_up(tool_resource->resource);
            }

            if (release_buttons) {
                for (int i = 0; i < tool->pressed_button_count; i++) {
                    zwp_tablet_tool_v2_send_button(tool_resource->resource, wayland_next_serial(), tool->pressed_buttons[i], ZWP_TABLET_TOOL_V2_BUTTON_STATE_RELEASED);
                }
            }

            zwp_tablet_tool_v2_send_proximity_out(tool_resource->resource);
            zwp_tablet_tool_v2_send_frame(tool_resource->resource, time_milliseconds);
        }
    }

    if (was_tip_down) {
        tool->tip_down = false;
    }

    if (release_buttons) {
        tool->pressed_button_count = 0;
    }

    tool->focus_surface            = NULL;
    tool->grab_surface             = NULL;
    tool->last_proximity_in_client = NULL;
    tool->last_proximity_in_serial = 0;
    tool->cursor_surface           = NULL;
    tool->cursor_hidden            = false;
    tool->cursor_hotspot_x         = 0;
    tool->cursor_hotspot_y         = 0;
    tool->has_cursor_shape         = false;
    tool->cursor_shape             = 0;
}

void wayland_tablet_tool_send_frame(Wayland_Tablet *tablet, Wayland_Tablet_Tool *tool, Wayland_Surface *target_surface, float64 surface_x, float64 surface_y, const Tablet_Tool_Frame_Event *frame_event) {
    if (tool == NULL || tool->removed || frame_event == NULL) return;

    bool leaving_proximity = (frame_event->has_proximity_change && !frame_event->proximity_in);

    if (leaving_proximity) {
        if (frame_event->has_button && !frame_event->button_pressed) {
            wayland_tablet_tool_set_button_pressed(tool, frame_event->button_code, false);

            if (tool->focus_surface != NULL && tool->focus_surface->resource != NULL) {
                struct wl_client *client                    = wl_resource_get_client(tool->focus_surface->resource);
                Wayland_Tablet_Tool_Resource *tool_resource = NULL;

                wl_list_for_each(tool_resource, &tool->resources, link) {
                    if (tool_resource->resource != NULL && wl_resource_get_client(tool_resource->resource) == client) {
                        zwp_tablet_tool_v2_send_button(tool_resource->resource, wayland_next_serial(), frame_event->button_code, ZWP_TABLET_TOOL_V2_BUTTON_STATE_RELEASED);
                    }
                }
            }
        }

        wayland_tablet_tool_leave_focus(tool, frame_event->time_milliseconds, true);
        tool->in_proximity   = false;
        tool->current_tablet = NULL;
        input_clear_active_tablet_cursor(tool);
        return;
    }

    if (target_surface == NULL || target_surface->resource == NULL || tablet == NULL) {
        if (tool->focus_surface != NULL) {
            wayland_tablet_tool_leave_focus(tool, frame_event->time_milliseconds, false);
        }

        if (frame_event->has_tip_change) {
            tool->tip_down = frame_event->tip_down;
        }

        if (frame_event->has_button) {
            wayland_tablet_tool_set_button_pressed(tool, frame_event->button_code, frame_event->button_pressed);
        }

        return;
    }

    struct wl_client *target_client          = wl_resource_get_client(target_surface->resource);
    Wayland_Tablet_Resource *tablet_resource = wayland_tablet_find_resource_for_client(tablet, target_client);

    if (tablet_resource == NULL || tablet_resource->resource == NULL) {
        if (tool->focus_surface != NULL) {
            wayland_tablet_tool_leave_focus(tool, frame_event->time_milliseconds, false);
        }

        return;
    }

    bool entering_surface = (tool->focus_surface != target_surface || tool->current_tablet != tablet);

    if (entering_surface && tool->focus_surface != NULL) {
        wayland_tablet_tool_leave_focus(tool, frame_event->time_milliseconds, false);
    }

    tool->current_tablet = tablet;
    tool->focus_surface  = target_surface;
    tool->surface_x      = surface_x;
    tool->surface_y      = surface_y;

    bool sent_event                             = false;
    u32 proximity_serial                        = entering_surface ? wayland_next_serial() : 0;
    Wayland_Tablet_Tool_Resource *tool_resource = NULL;

    if (entering_surface) {
        tool->last_proximity_in_serial = proximity_serial;
        tool->last_proximity_in_client = target_client;
    }

    wl_list_for_each(tool_resource, &tool->resources, link) {
        if (tool_resource->resource == NULL || wl_resource_get_client(tool_resource->resource) != target_client) continue;

        Wayland_Tablet_Resource *matched_tablet = (tool_resource->seat_client != NULL)
            ? wayland_tablet_find_resource_for_seat(tablet, tool_resource->seat_client)
            : tablet_resource;

        if (matched_tablet == NULL || matched_tablet->resource == NULL) {
            matched_tablet = tablet_resource;
        }

        if (entering_surface) {
            zwp_tablet_tool_v2_send_proximity_in(tool_resource->resource, proximity_serial, matched_tablet->resource, target_surface->resource);
            zwp_tablet_tool_v2_send_motion(tool_resource->resource, wl_fixed_from_double(surface_x), wl_fixed_from_double(surface_y));

            for (int i = 0; i < tool->pressed_button_count; i++) {
                if (frame_event->has_button && frame_event->button_code == tool->pressed_buttons[i]) continue;

                zwp_tablet_tool_v2_send_button(tool_resource->resource, wayland_next_serial(), tool->pressed_buttons[i], ZWP_TABLET_TOOL_V2_BUTTON_STATE_PRESSED);
            }

            sent_event = true;
        } else if (frame_event->has_position) {
            zwp_tablet_tool_v2_send_motion(tool_resource->resource, wl_fixed_from_double(surface_x), wl_fixed_from_double(surface_y));
            sent_event = true;
        }

        if (frame_event->has_pressure) {
            zwp_tablet_tool_v2_send_pressure(tool_resource->resource, MIN(frame_event->pressure_value, 65535U));
            sent_event = true;
        }

        if (frame_event->has_distance) {
            zwp_tablet_tool_v2_send_distance(tool_resource->resource, MIN(frame_event->distance_value, 65535U));
            sent_event = true;
        }

        if (frame_event->has_tilt) {
            zwp_tablet_tool_v2_send_tilt(tool_resource->resource,
                                         wl_fixed_from_double(frame_event->tilt_x),
                                         wl_fixed_from_double(frame_event->tilt_y));
            sent_event = true;
        }

        if (frame_event->has_rotation) {
            zwp_tablet_tool_v2_send_rotation(tool_resource->resource, wl_fixed_from_double(frame_event->rotation_degrees));
            sent_event = true;
        }

        if (frame_event->has_slider) {
            s32 clamped_slider = frame_event->slider_value;

            if (clamped_slider < -65535) clamped_slider = -65535;
            if (clamped_slider > 65535) clamped_slider = 65535;

            zwp_tablet_tool_v2_send_slider(tool_resource->resource, clamped_slider);
            sent_event = true;
        }

        if (frame_event->has_wheel) {
            zwp_tablet_tool_v2_send_wheel(tool_resource->resource,
                                          wl_fixed_from_double(frame_event->wheel_degrees),
                                          frame_event->wheel_clicks);
            sent_event = true;
        }

        if (frame_event->has_tip_change) {
            if (frame_event->tip_down) {
                u32 down_serial = wayland_next_serial();
                wayland_seat_record_input_serial(target_client, down_serial, true);
                zwp_tablet_tool_v2_send_down(tool_resource->resource, down_serial);
            } else {
                zwp_tablet_tool_v2_send_up(tool_resource->resource);
            }

            sent_event = true;
        }

        if (frame_event->has_button) {
            u32 button_serial = wayland_next_serial();
            u32 button_state  = frame_event->button_pressed
                ? ZWP_TABLET_TOOL_V2_BUTTON_STATE_PRESSED
                : ZWP_TABLET_TOOL_V2_BUTTON_STATE_RELEASED;

            if (frame_event->button_pressed) {
                wayland_seat_record_input_serial(target_client, button_serial, true);
            }

            zwp_tablet_tool_v2_send_button(tool_resource->resource, button_serial, frame_event->button_code, button_state);
            sent_event = true;
        }

        if (sent_event) {
            zwp_tablet_tool_v2_send_frame(tool_resource->resource, frame_event->time_milliseconds);
        }
    }

    if (frame_event->has_tip_change) {
        tool->tip_down = frame_event->tip_down;
    }

    if (frame_event->has_button) {
        wayland_tablet_tool_set_button_pressed(tool, frame_event->button_code, frame_event->button_pressed);
    }
}

void wayland_tablet_pad_send_mode_switch(Wayland_Tablet_Pad *pad, u32 time_milliseconds, u32 group_index, u32 mode) {
    if (pad == NULL || pad->removed || group_index >= (u32)pad->group_count) return;

    Wayland_Tablet_Pad_Group *group = &pad->groups[group_index];

    if (mode >= group->mode_count) {
        mode = 0;
    }

    group->current_mode = mode;

    if (pad->focus_surface == NULL || pad->focus_surface->resource == NULL) return;

    struct wl_client *target_client                   = wl_resource_get_client(pad->focus_surface->resource);
    u32 serial                                        = wayland_next_serial();
    group->last_mode_switch_serial                    = serial;
    group->last_mode_switch_client                    = target_client;
    Wayland_Tablet_Pad_Group_Resource *group_resource = NULL;

    wl_list_for_each(group_resource, &group->resources, link) {
        if (group_resource->resource != NULL && wl_resource_get_client(group_resource->resource) == target_client) {
            zwp_tablet_pad_group_v2_send_mode_switch(group_resource->resource, time_milliseconds, serial, mode);
        }
    }
}

void wayland_tablet_pad_send_button(Wayland_Tablet_Pad *pad, u32 time_milliseconds, u32 group_index, u32 mode, u32 button_index, bool pressed, bool is_mode_toggle) {
    if (pad == NULL || pad->removed) return;

    if (is_mode_toggle && pressed) {
        wayland_tablet_pad_send_mode_switch(pad, time_milliseconds, group_index, mode);
        return;
    }

    if (group_index < (u32)pad->group_count && mode != pad->groups[group_index].current_mode) {
        wayland_tablet_pad_send_mode_switch(pad, time_milliseconds, group_index, mode);
    }

    if (pad->focus_surface == NULL || pad->focus_surface->resource == NULL) return;

    struct wl_client *target_client           = wl_resource_get_client(pad->focus_surface->resource);
    u32 button_state                          = pressed ? ZWP_TABLET_PAD_V2_BUTTON_STATE_PRESSED : ZWP_TABLET_PAD_V2_BUTTON_STATE_RELEASED;
    Wayland_Tablet_Pad_Resource *pad_resource = NULL;

    wl_list_for_each(pad_resource, &pad->resources, link) {
        if (pad_resource->resource != NULL && wl_resource_get_client(pad_resource->resource) == target_client) {
            zwp_tablet_pad_v2_send_button(pad_resource->resource, time_milliseconds, button_index, button_state);
        }
    }
}

void wayland_tablet_pad_send_ring(Wayland_Tablet_Pad *pad, u32 time_milliseconds, u32 ring_index, bool has_angle, float64 angle_degrees, bool is_stop, bool is_finger_source) {
    if (pad == NULL || pad->removed || pad->focus_surface == NULL || pad->focus_surface->resource == NULL) return;

    Wayland_Tablet_Pad_Group *group = wayland_tablet_pad_find_group_for_ring(pad, ring_index);

    if (group == NULL) return;

    struct wl_client *target_client                   = wl_resource_get_client(pad->focus_surface->resource);
    Wayland_Tablet_Pad_Group_Resource *group_resource = NULL;

    wl_list_for_each(group_resource, &group->resources, link) {
        if (group_resource->resource == NULL || wl_resource_get_client(group_resource->resource) != target_client) continue;

        Wayland_Tablet_Pad_Ring_Resource *ring_resource = NULL;

        wl_list_for_each(ring_resource, &group_resource->ring_resources, link) {
            if (ring_resource->resource == NULL || ring_resource->ring_index != ring_index) continue;

            if (is_finger_source) {
                zwp_tablet_pad_ring_v2_send_source(ring_resource->resource, ZWP_TABLET_PAD_RING_V2_SOURCE_FINGER);
            }

            if (has_angle) {
                zwp_tablet_pad_ring_v2_send_angle(ring_resource->resource, wl_fixed_from_double(angle_degrees));
            }

            if (is_stop) {
                zwp_tablet_pad_ring_v2_send_stop(ring_resource->resource);
            }

            zwp_tablet_pad_ring_v2_send_frame(ring_resource->resource, time_milliseconds);
        }
    }
}

void wayland_tablet_pad_send_strip(Wayland_Tablet_Pad *pad, u32 time_milliseconds, u32 strip_index, bool has_position, u32 position_value, bool is_stop, bool is_finger_source) {
    if (pad == NULL || pad->removed || pad->focus_surface == NULL || pad->focus_surface->resource == NULL) return;

    Wayland_Tablet_Pad_Group *group = wayland_tablet_pad_find_group_for_strip(pad, strip_index);

    if (group == NULL) return;

    struct wl_client *target_client                   = wl_resource_get_client(pad->focus_surface->resource);
    Wayland_Tablet_Pad_Group_Resource *group_resource = NULL;

    wl_list_for_each(group_resource, &group->resources, link) {
        if (group_resource->resource == NULL || wl_resource_get_client(group_resource->resource) != target_client) continue;

        Wayland_Tablet_Pad_Strip_Resource *strip_resource = NULL;

        wl_list_for_each(strip_resource, &group_resource->strip_resources, link) {
            if (strip_resource->resource == NULL || strip_resource->strip_index != strip_index) continue;

            if (is_finger_source) {
                zwp_tablet_pad_strip_v2_send_source(strip_resource->resource, ZWP_TABLET_PAD_STRIP_V2_SOURCE_FINGER);
            }

            if (has_position) {
                zwp_tablet_pad_strip_v2_send_position(strip_resource->resource, MIN(position_value, 65535U));
            }

            if (is_stop) {
                zwp_tablet_pad_strip_v2_send_stop(strip_resource->resource);
            }

            zwp_tablet_pad_strip_v2_send_frame(strip_resource->resource, time_milliseconds);
        }
    }
}

void wayland_tablet_pad_send_dial(Wayland_Tablet_Pad *pad, u32 time_milliseconds, u32 dial_index, s32 delta_value120) {
    if (pad == NULL || pad->removed || pad->focus_surface == NULL || pad->focus_surface->resource == NULL) return;

    Wayland_Tablet_Pad_Group *group = wayland_tablet_pad_find_group_for_dial(pad, dial_index);

    if (group == NULL) return;

    struct wl_client *target_client                   = wl_resource_get_client(pad->focus_surface->resource);
    Wayland_Tablet_Pad_Group_Resource *group_resource = NULL;

    wl_list_for_each(group_resource, &group->resources, link) {
        if (group_resource->resource == NULL || wl_resource_get_client(group_resource->resource) != target_client) continue;

        Wayland_Tablet_Pad_Dial_Resource *dial_resource = NULL;

        wl_list_for_each(dial_resource, &group_resource->dial_resources, link) {
            if (dial_resource->resource == NULL || dial_resource->dial_index != dial_index) continue;

            zwp_tablet_pad_dial_v2_send_delta(dial_resource->resource, delta_value120);
            zwp_tablet_pad_dial_v2_send_frame(dial_resource->resource, time_milliseconds);
        }
    }
}

void wayland_tablet_remove_tool(Wayland_Tablet_Tool *tool) {
    if (tool == NULL || tool->removed) return;

    tool->removed = true;

    u32 time_milliseconds = (u32)(platform_get_time_nanoseconds() / 1000000ULL);

    if (tool->in_proximity || tool->focus_surface != NULL) {
        wayland_tablet_tool_leave_focus(tool, time_milliseconds, true);
        tool->in_proximity   = false;
        tool->current_tablet = NULL;
    }

    input_clear_active_tablet_cursor(tool);

    if (wayland_state != NULL) {
        Wayland_Surface *surface = NULL;

        wl_list_for_each(surface, &wayland_state->surfaces, link) {
            if (surface->role == WAYLAND_SURFACE_ROLE_TABLET_TOOL_CURSOR && surface->role_object == tool) {
                surface->role_object = NULL;
            }
        }
    }

    Wayland_Tablet_Tool_Resource *tool_resource           = NULL;
    Wayland_Tablet_Tool_Resource *temporary_tool_resource = NULL;

    wl_list_for_each_safe(tool_resource, temporary_tool_resource, &tool->resources, link) {
        if (tool_resource->resource != NULL) {
            zwp_tablet_tool_v2_send_removed(tool_resource->resource);
        }

        tool_resource->tool = NULL;
        wl_list_remove(&tool_resource->link);
        wl_list_init(&tool_resource->link);
    }

    wl_list_remove(&tool->link);
    memory_free(default_allocator, tool);
}

void wayland_tablet_remove_pad(Wayland_Tablet_Pad *pad) {
    if (pad == NULL || pad->removed) return;

    pad->removed = true;

    if (pad->focus_surface != NULL) {
        wayland_tablet_pad_send_leave_internal(pad);
    }

    for (int i = 0; i < pad->group_count; i++) {
        Wayland_Tablet_Pad_Group *group                     = &pad->groups[i];
        Wayland_Tablet_Pad_Group_Resource *group_resource   = NULL;
        Wayland_Tablet_Pad_Group_Resource *temporary_group  = NULL;

        wl_list_for_each_safe(group_resource, temporary_group, &group->resources, link) {
            Wayland_Tablet_Pad_Ring_Resource *ring_resource           = NULL;
            Wayland_Tablet_Pad_Ring_Resource *temporary_ring          = NULL;
            wl_list_for_each_safe(ring_resource, temporary_ring, &group_resource->ring_resources, link) {
                ring_resource->group = NULL;
                wl_list_remove(&ring_resource->link);
                wl_list_init(&ring_resource->link);
            }

            Wayland_Tablet_Pad_Strip_Resource *strip_resource         = NULL;
            Wayland_Tablet_Pad_Strip_Resource *temporary_strip        = NULL;
            wl_list_for_each_safe(strip_resource, temporary_strip, &group_resource->strip_resources, link) {
                strip_resource->group = NULL;
                wl_list_remove(&strip_resource->link);
                wl_list_init(&strip_resource->link);
            }

            Wayland_Tablet_Pad_Dial_Resource *dial_resource           = NULL;
            Wayland_Tablet_Pad_Dial_Resource *temporary_dial          = NULL;
            wl_list_for_each_safe(dial_resource, temporary_dial, &group_resource->dial_resources, link) {
                dial_resource->group = NULL;
                wl_list_remove(&dial_resource->link);
                wl_list_init(&dial_resource->link);
            }

            group_resource->group = NULL;
            wl_list_remove(&group_resource->link);
            wl_list_init(&group_resource->link);
        }
    }

    Wayland_Tablet_Pad_Resource *pad_resource           = NULL;
    Wayland_Tablet_Pad_Resource *temporary_pad_resource = NULL;

    wl_list_for_each_safe(pad_resource, temporary_pad_resource, &pad->resources, link) {
        if (pad_resource->resource != NULL) {
            zwp_tablet_pad_v2_send_removed(pad_resource->resource);
        }

        pad_resource->pad = NULL;
        wl_list_remove(&pad_resource->link);
        wl_list_init(&pad_resource->link);
    }

    wl_list_remove(&pad->link);
    memory_free(default_allocator, pad);
}

void wayland_tablet_remove_device(Wayland_Tablet *tablet) {
    if (tablet == NULL || tablet->removed) return;

    tablet->removed = true;

    u32 time_milliseconds = (u32)(platform_get_time_nanoseconds() / 1000000ULL);

    Wayland_Tablet_Tool *tool           = NULL;
    Wayland_Tablet_Tool *temporary_tool = NULL;

    wl_list_for_each_safe(tool, temporary_tool, &wayland_state->tablet_tools, link) {
        if (tool->current_tablet == tablet) {
            wayland_tablet_tool_leave_focus(tool, time_milliseconds, true);
            tool->in_proximity   = false;
            tool->current_tablet = NULL;
            input_clear_active_tablet_cursor(tool);
        }

        if (tool->owner_tablet == tablet) {
            wayland_tablet_remove_tool(tool);
        }
    }

    Wayland_Tablet_Pad *pad = NULL;

    wl_list_for_each(pad, &wayland_state->tablet_pads, link) {
        if (pad->focus_tablet == tablet) {
            wayland_tablet_pad_send_leave_internal(pad);
        }

        if (pad->attached_tablet == tablet) {
            pad->attached_tablet = NULL;
        }
    }

    Wayland_Tablet_Resource *tablet_resource           = NULL;
    Wayland_Tablet_Resource *temporary_tablet_resource = NULL;

    wl_list_for_each_safe(tablet_resource, temporary_tablet_resource, &tablet->resources, link) {
        if (tablet_resource->resource != NULL) {
            zwp_tablet_v2_send_removed(tablet_resource->resource);
        }

        tablet_resource->tablet = NULL;
        wl_list_remove(&tablet_resource->link);
        wl_list_init(&tablet_resource->link);
    }

    wl_list_remove(&tablet->link);
    memory_free(default_allocator, tablet);
}

void wayland_tablet_clear_surface_focus(Wayland_Surface *surface) {
    if (surface == NULL || wayland_state == NULL) return;

    u32 time_milliseconds     = (u32)(platform_get_time_nanoseconds() / 1000000ULL);
    Wayland_Tablet_Tool *tool = NULL;

    wl_list_for_each(tool, &wayland_state->tablet_tools, link) {
        if (tool->cursor_surface == surface) {
            tool->cursor_surface = NULL;
            tool->cursor_hidden  = false;
        }

        if (tool->grab_surface == surface) {
            tool->grab_surface = NULL;
        }

        if (tool->focus_surface == surface) {
            wayland_tablet_tool_leave_focus(tool, time_milliseconds, true);
        }
    }

    Wayland_Tablet_Pad *pad = NULL;

    wl_list_for_each(pad, &wayland_state->tablet_pads, link) {
        if (pad->focus_surface == surface) {
            pad->focus_surface = NULL;
            pad->focus_tablet  = NULL;
        }
    }
}

void wayland_tablet_clear_all_tool_focus(void) {
    if (wayland_state == NULL) return;

    u32 time_milliseconds     = (u32)(platform_get_time_nanoseconds() / 1000000ULL);
    Wayland_Tablet_Tool *tool = NULL;

    wl_list_for_each(tool, &wayland_state->tablet_tools, link) {
        if (tool->focus_surface != NULL) {
            wayland_tablet_tool_leave_focus(tool, time_milliseconds, true);
        }

        tool->grab_surface = NULL;
        input_clear_active_tablet_cursor(tool);
    }
}

bool wayland_tablet_initialize(void) {
    if (wayland_state->display == NULL) return false;

    uint32_t version                     = wayland_tablet_manager_supported_version();
    wayland_state->tablet_manager_global = wl_global_create(wayland_state->display, &zwp_tablet_manager_v2_interface, version, NULL, wayland_tablet_manager_bind);
    return wayland_state->tablet_manager_global != NULL;
}

void wayland_tablet_shutdown(void) {
    if (wayland_state == NULL) return;

    Wayland_Tablet_Pad *pad           = NULL;
    Wayland_Tablet_Pad *temporary_pad = NULL;
    wl_list_for_each_safe(pad, temporary_pad, &wayland_state->tablet_pads, link) {
        wayland_tablet_remove_pad(pad);
    }

    Wayland_Tablet_Tool *tool           = NULL;
    Wayland_Tablet_Tool *temporary_tool = NULL;
    wl_list_for_each_safe(tool, temporary_tool, &wayland_state->tablet_tools, link) {
        wayland_tablet_remove_tool(tool);
    }

    Wayland_Tablet *tablet           = NULL;
    Wayland_Tablet *temporary_tablet = NULL;
    wl_list_for_each_safe(tablet, temporary_tablet, &wayland_state->tablets, link) {
        wayland_tablet_remove_device(tablet);
    }

    if (wayland_state->tablet_manager_global != NULL) {
        wl_global_destroy(wayland_state->tablet_manager_global);
        wayland_state->tablet_manager_global = NULL;
    }
}
