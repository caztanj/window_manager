#define WAYLAND_ALL_DND_ACTIONS (WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY | WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE | WL_DATA_DEVICE_MANAGER_DND_ACTION_ASK)

void wayland_seat_cancel_drag(void);
void wayland_tablet_update_pad_focus(Wayland_Surface *surface);

static bool wayland_seat_initialize_xkb(void) {
    wayland_state->keymap_file_descriptor = -1;
    wayland_state->xkb_context            = xkb_context_new(XKB_CONTEXT_NO_FLAGS);

    if (wayland_state->xkb_context == NULL) return false;

    struct xkb_rule_names rules = {
        .layout  = getenv("XKB_DEFAULT_LAYOUT"),
        .variant = getenv("XKB_DEFAULT_VARIANT"),
        .options = getenv("XKB_DEFAULT_OPTIONS"),
        .model   = getenv("XKB_DEFAULT_MODEL"),
        .rules   = getenv("XKB_DEFAULT_RULES"),
    };

    wayland_state->xkb_keymap = xkb_keymap_new_from_names(wayland_state->xkb_context, &rules, XKB_KEYMAP_COMPILE_NO_FLAGS);

    if (wayland_state->xkb_keymap == NULL) {
        struct xkb_rule_names fallback_rules = { .layout = "us" };
        wayland_state->xkb_keymap = xkb_keymap_new_from_names(wayland_state->xkb_context, &fallback_rules, XKB_KEYMAP_COMPILE_NO_FLAGS);
    }

    if (wayland_state->xkb_keymap == NULL) return false;

    wayland_state->xkb_state = xkb_state_new(wayland_state->xkb_keymap);

    if (wayland_state->xkb_state == NULL) return false;

    char *keymap_string = xkb_keymap_get_as_string(wayland_state->xkb_keymap, XKB_KEYMAP_FORMAT_TEXT_V1);

    if (keymap_string == NULL) return false;

    size_t keymap_size  = strlen(keymap_string) + 1;
    int file_descriptor = platform_create_anonymous_file((s64)keymap_size);

    if (file_descriptor < 0) {
        free(keymap_string);
        return false;
    }

    void *mapped = mmap(NULL, keymap_size, PROT_READ | PROT_WRITE, MAP_SHARED, file_descriptor, 0);

    if (mapped == MAP_FAILED) {
        close(file_descriptor);
        free(keymap_string);
        return false;
    }

    memcpy(mapped, keymap_string, keymap_size);
    munmap(mapped, keymap_size);
    free(keymap_string);

    wayland_state->keymap_file_descriptor = file_descriptor;
    wayland_state->keymap_size            = keymap_size;

    return true;
}

uint32_t wayland_seat_supported_version(void) {
#ifdef WL_POINTER_AXIS_RELATIVE_DIRECTION_SINCE_VERSION
    return 9U;
#elif defined(WL_POINTER_AXIS_VALUE120_SINCE_VERSION)
    return 8U;
#else
    return 7U;
#endif
}

static uint32_t wayland_data_device_manager_supported_version(void) {
#ifdef WL_DATA_DEVICE_MANAGER_RELEASE_SINCE_VERSION
    return 4U;
#else
    return 3U;
#endif
}

void wayland_seat_record_input_serial(struct wl_client *client, u32 serial, bool is_pointer_button) {
    if (client == NULL) return;

    int write_index = wayland_state->recent_input_serial_write_index;

    wayland_state->recent_input_serials[write_index] = (Wayland_Input_Serial_Entry) {
        .serial            = serial,
        .client            = client,
        .is_pointer_button = is_pointer_button,
    };

    wayland_state->recent_input_serial_write_index = (write_index + 1) % MAXIMUM_RECENT_INPUT_SERIALS;

    if (wayland_state->recent_input_serial_count < MAXIMUM_RECENT_INPUT_SERIALS) {
        wayland_state->recent_input_serial_count += 1;
    }
}

bool wayland_seat_validate_input_serial(struct wl_client *client, struct wl_resource *seat_resource, u32 serial) {
    if (client == NULL || seat_resource == NULL) return false;

    if (wl_resource_get_client(seat_resource) != client) return false;

    Wayland_Seat_Client *seat_client = wl_resource_get_user_data(seat_resource);

    if (seat_client == NULL || seat_client->is_transient_seat) return false;

    for (int i = 0; i < wayland_state->recent_input_serial_count; i++) {
        Wayland_Input_Serial_Entry entry = wayland_state->recent_input_serials[i];

        if (entry.client == client && entry.serial == serial) {
            return true;
        }
    }

    return false;
}

void wayland_seat_track_key_state(u32 evdev_keycode, bool pressed) {
    if (wayland_state == NULL) return;

    if (pressed) {
        for (int i = 0; i < wayland_state->pressed_key_count; i++) {
            if (wayland_state->pressed_keys[i] == evdev_keycode) {
                return;
            }
        }

        if (wayland_state->pressed_key_count < MAXIMUM_PRESSED_KEYS) {
            wayland_state->pressed_keys[wayland_state->pressed_key_count++] = evdev_keycode;
        }
    } else {
        for (int i = 0; i < wayland_state->pressed_key_count; i++) {
            if (wayland_state->pressed_keys[i] == evdev_keycode) {
                for (int shift_index = i + 1; shift_index < wayland_state->pressed_key_count; shift_index++) {
                    wayland_state->pressed_keys[shift_index - 1] = wayland_state->pressed_keys[shift_index];
                }

                wayland_state->pressed_key_count -= 1;
                return;
            }
        }
    }
}

static void wayland_seat_populate_pressed_keys(struct wl_array *keys_array) {
    wl_array_init(keys_array);

    for (int i = 0; i < wayland_state->pressed_key_count; i++) {
        u32 *entry = wl_array_add(keys_array, sizeof(u32));

        if (entry != NULL) {
            *entry = wayland_state->pressed_keys[i];
        }
    }
}

static void wayland_seat_client_destroy_handler(struct wl_resource *resource) {
    Wayland_Seat_Client *seat_client = wl_resource_get_user_data(resource);

    if (seat_client == NULL) return;

    wl_list_remove(&seat_client->link);
    memory_free(default_allocator, seat_client);
}

void wayland_seat_set_touch_capability(bool enabled) {
    if (wayland_state == NULL) return;

    u32 next_capabilities = WL_SEAT_CAPABILITY_POINTER | WL_SEAT_CAPABILITY_KEYBOARD;

    if (enabled) {
        next_capabilities |= WL_SEAT_CAPABILITY_TOUCH;
    }

    if (next_capabilities == wayland_state->seat_capabilities) return;

    wayland_state->seat_capabilities = next_capabilities;

    Wayland_Seat_Client *seat_client = NULL;

    wl_list_for_each(seat_client, &wayland_state->seat_clients, link) {
        if (seat_client->resource != NULL) {
            wl_seat_send_capabilities(seat_client->resource, wayland_state->seat_capabilities);
        }
    }
}

static void wayland_keyboard_destroy_handler(struct wl_resource *resource) {
    Wayland_Keyboard_Client *keyboard = wl_resource_get_user_data(resource);

    if (keyboard == NULL) return;

    wl_list_remove(&keyboard->link);
    memory_free(default_allocator, keyboard);
}

static void wayland_keyboard_release_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static const struct wl_keyboard_interface wayland_keyboard_implementation = {
    .release = wayland_keyboard_release_request,
};

static void wayland_pointer_destroy_handler(struct wl_resource *resource) {
    Wayland_Pointer_Client *pointer = wl_resource_get_user_data(resource);

    if (pointer == NULL) return;

    wl_list_remove(&pointer->link);
    memory_free(default_allocator, pointer);
}

static void wayland_pointer_release_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

bool wayland_seat_pointer_serial_is_valid_for_client(struct wl_client *client, u32 serial) {
    if (client == NULL) return false;

    if (wayland_state->last_pointer_enter_client == client && serial == wayland_state->last_pointer_enter_serial) {
        return true;
    }

    if (wayland_state->pointer_focus != NULL && wayland_state->pointer_focus->resource != NULL &&
        wl_resource_get_client(wayland_state->pointer_focus->resource) == client) {
        for (int i = 0; i < wayland_state->recent_input_serial_count; i++) {
            Wayland_Input_Serial_Entry entry = wayland_state->recent_input_serials[i];

            if (entry.client == client && entry.serial == serial) {
                return true;
            }
        }
    }

    return false;
}

static void wayland_pointer_set_cursor_request(struct wl_client *client, struct wl_resource *resource, uint32_t serial, struct wl_resource *surface_resource, int32_t hotspot_x, int32_t hotspot_y) {
    Wayland_Pointer_Client *pointer = wl_resource_get_user_data(resource);

    if (pointer != NULL && pointer->is_transient_seat) return;

    if (surface_resource != NULL) {
        Wayland_Surface *surface = wl_resource_get_user_data(surface_resource);

        if (surface != NULL && ((surface->role != WAYLAND_SURFACE_ROLE_NONE && surface->role != WAYLAND_SURFACE_ROLE_CURSOR) || surface->xdg_surface != NULL)) {
            wl_resource_post_error(resource, WL_POINTER_ERROR_ROLE, "surface already has a different role");
            return;
        }
    }

    if (!wayland_seat_pointer_serial_is_valid_for_client(client, serial)) return;

    if (lock_screen_is_locked() || (wayland_session_lock_is_locked() && !wayland_session_lock_is_lock_client(client))) {
        return;
    }

    if (surface_resource == NULL) {
        wayland_state->cursor_surface   = NULL;
        wayland_state->cursor_hotspot_x = 0;
        wayland_state->cursor_hotspot_y = 0;
        wayland_state->has_cursor_shape = false;
        wayland_state->cursor_shape     = 0;
        wayland_image_copy_capture_handle_cursor_changed();
        backend_schedule_all_outputs();
        return;
    }

    Wayland_Surface *surface        = wl_resource_get_user_data(surface_resource);
    surface->role                   = WAYLAND_SURFACE_ROLE_CURSOR;
    wayland_state->cursor_surface   = surface;
    wayland_state->cursor_hotspot_x = hotspot_x;
    wayland_state->cursor_hotspot_y = hotspot_y;
    wayland_state->has_cursor_shape = false;
    wayland_state->cursor_shape     = 0;

    wayland_image_copy_capture_handle_cursor_changed();
    backend_schedule_all_outputs();
}

static const struct wl_pointer_interface wayland_pointer_implementation = {
    .set_cursor = wayland_pointer_set_cursor_request,
    .release    = wayland_pointer_release_request,
};

static void wayland_touch_destroy_handler(struct wl_resource *resource) {
    Wayland_Touch_Client *touch = wl_resource_get_user_data(resource);

    if (touch == NULL) return;

    wl_list_remove(&touch->link);
    memory_free(default_allocator, touch);
}

static void wayland_touch_release_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static const struct wl_touch_interface wayland_touch_implementation = {
    .release = wayland_touch_release_request,
};

static void wayland_seat_release_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_seat_get_pointer_request(struct wl_client *client, struct wl_resource *resource, uint32_t pointer_id) {
    Wayland_Seat_Client *seat_client = wl_resource_get_user_data(resource);

    if (seat_client != NULL && seat_client->is_transient_seat) {
        if (seat_client->transient_seat == NULL ||
            (seat_client->transient_seat->ever_had_capabilities & WL_SEAT_CAPABILITY_POINTER) == 0) {
            wl_resource_post_error(resource, WL_SEAT_ERROR_MISSING_CAPABILITY, "pointer capability not available");
            return;
        }
    }

    uint32_t version                     = wl_resource_get_version(resource);
    struct wl_resource *pointer_resource = wl_resource_create(client, &wl_pointer_interface, version, pointer_id);

    if (pointer_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Pointer_Client *pointer = memory_allocate(default_allocator, sizeof(Wayland_Pointer_Client));
    pointer->resource               = pointer_resource;

    if (seat_client != NULL && seat_client->is_transient_seat) {
        pointer->is_transient_seat = true;
        pointer->transient_seat    = seat_client->transient_seat;
        wl_list_insert(&seat_client->transient_seat->pointer_clients, &pointer->link);
    } else {
        wl_list_insert(&wayland_state->pointer_clients, &pointer->link);
    }

    wl_resource_set_implementation(pointer_resource, &wayland_pointer_implementation, pointer, wayland_pointer_destroy_handler);
}

static void wayland_seat_get_keyboard_request(struct wl_client *client, struct wl_resource *resource, uint32_t keyboard_id) {
    Wayland_Seat_Client *seat_client = wl_resource_get_user_data(resource);

    if (seat_client != NULL && seat_client->is_transient_seat) {
        if (seat_client->transient_seat == NULL ||
            (seat_client->transient_seat->ever_had_capabilities & WL_SEAT_CAPABILITY_KEYBOARD) == 0) {
            wl_resource_post_error(resource, WL_SEAT_ERROR_MISSING_CAPABILITY, "keyboard capability not available");
            return;
        }
    }

    uint32_t version                      = wl_resource_get_version(resource);
    struct wl_resource *keyboard_resource = wl_resource_create(client, &wl_keyboard_interface, version, keyboard_id);

    if (keyboard_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Keyboard_Client *keyboard = memory_allocate(default_allocator, sizeof(Wayland_Keyboard_Client));
    keyboard->resource                = keyboard_resource;

    if (seat_client != NULL && seat_client->is_transient_seat) {
        keyboard->is_transient_seat = true;
        keyboard->transient_seat    = seat_client->transient_seat;
        wl_list_insert(&seat_client->transient_seat->keyboard_clients, &keyboard->link);
    } else {
        wl_list_insert(&wayland_state->keyboard_clients, &keyboard->link);
    }

    wl_resource_set_implementation(keyboard_resource, &wayland_keyboard_implementation, keyboard, wayland_keyboard_destroy_handler);

    if (wayland_state->keymap_file_descriptor >= 0) {
        wl_keyboard_send_keymap(keyboard_resource, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, wayland_state->keymap_file_descriptor, (uint32_t)wayland_state->keymap_size);
    }

    if (version >= WL_KEYBOARD_REPEAT_INFO_SINCE_VERSION) {
        wl_keyboard_send_repeat_info(keyboard_resource, 25, 400);
    }

    if (seat_client != NULL && seat_client->is_transient_seat) {
        return;
    }

    if (!lock_screen_is_locked() && !launcher_is_open() &&
        (!wayland_session_lock_is_locked() || wayland_session_lock_surface_belongs_to_active_lock(wayland_state->keyboard_focus)) &&
        wayland_state->keyboard_focus != NULL && wayland_state->keyboard_focus->resource != NULL &&
        wl_resource_get_client(wayland_state->keyboard_focus->resource) == client) {
        struct wl_array pressed_keys;
        wayland_seat_populate_pressed_keys(&pressed_keys);
        wl_keyboard_send_enter(keyboard_resource, wayland_next_serial(), wayland_state->keyboard_focus->resource, &pressed_keys);
        wl_array_release(&pressed_keys);
    }
}

static void wayland_seat_get_touch_request(struct wl_client *client, struct wl_resource *resource, uint32_t touch_id) {
    Wayland_Seat_Client *seat_client = wl_resource_get_user_data(resource);

    if (seat_client != NULL && seat_client->is_transient_seat) {
        if (seat_client->transient_seat == NULL ||
            (seat_client->transient_seat->ever_had_capabilities & WL_SEAT_CAPABILITY_TOUCH) == 0) {
            wl_resource_post_error(resource, WL_SEAT_ERROR_MISSING_CAPABILITY, "touch capability not available");
            return;
        }
    } else if ((wayland_state->seat_capabilities & WL_SEAT_CAPABILITY_TOUCH) == 0) {
        wl_resource_post_error(resource, WL_SEAT_ERROR_MISSING_CAPABILITY, "touch capability not available");
        return;
    }

    uint32_t version                   = wl_resource_get_version(resource);
    struct wl_resource *touch_resource = wl_resource_create(client, &wl_touch_interface, version, touch_id);

    if (touch_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Touch_Client *touch = memory_allocate(default_allocator, sizeof(Wayland_Touch_Client));
    touch->resource             = touch_resource;

    if (seat_client != NULL && seat_client->is_transient_seat) {
        touch->is_transient_seat = true;
        touch->transient_seat    = seat_client->transient_seat;
        wl_list_insert(&seat_client->transient_seat->touch_clients, &touch->link);
    } else {
        wl_list_insert(&wayland_state->touch_clients, &touch->link);
    }

    wl_resource_set_implementation(touch_resource, &wayland_touch_implementation, touch, wayland_touch_destroy_handler);
}

static const struct wl_seat_interface wayland_seat_implementation = {
    .get_pointer  = wayland_seat_get_pointer_request,
    .get_keyboard = wayland_seat_get_keyboard_request,
    .get_touch    = wayland_seat_get_touch_request,
    .release      = wayland_seat_release_request,
};

static void wayland_seat_bind(struct wl_client *client, void *data, uint32_t version, uint32_t id) {
    UNUSED(data);

    uint32_t bound_version       = MIN(version, wayland_seat_supported_version());
    struct wl_resource *resource = wl_resource_create(client, &wl_seat_interface, bound_version, id);

    if (resource == NULL) {
        wl_client_post_no_memory(client);
        return;
    }

    Wayland_Seat_Client *seat_client = memory_allocate(default_allocator, sizeof(Wayland_Seat_Client));
    seat_client->resource            = resource;

    wl_list_insert(&wayland_state->seat_clients, &seat_client->link);
    wl_resource_set_implementation(resource, &wayland_seat_implementation, seat_client, wayland_seat_client_destroy_handler);
    wl_seat_send_capabilities(resource, wayland_state->seat_capabilities);

    if (bound_version >= WL_SEAT_NAME_SINCE_VERSION) {
        wl_seat_send_name(resource, "seat0");
    }
}

void wayland_seat_bind_for_transient_seat(struct wl_client *client, Wayland_Transient_Seat *transient_seat, uint32_t version, uint32_t identifier) {
    uint32_t bound_version       = MIN(version, wayland_seat_supported_version());
    struct wl_resource *resource = wl_resource_create(client, &wl_seat_interface, bound_version, identifier);

    if (resource == NULL) {
        wl_client_post_no_memory(client);
        return;
    }

    Wayland_Seat_Client *seat_client = memory_allocate(default_allocator, sizeof(Wayland_Seat_Client));
    seat_client->resource            = resource;
    seat_client->is_transient_seat   = true;
    seat_client->transient_seat      = (transient_seat != NULL && !transient_seat->removed) ? transient_seat : NULL;

    if (seat_client->transient_seat != NULL) {
        wl_list_insert(&seat_client->transient_seat->seat_clients, &seat_client->link);
    } else {
        wl_list_init(&seat_client->link);
    }

    wl_resource_set_implementation(resource, &wayland_seat_implementation, seat_client, wayland_seat_client_destroy_handler);
    wl_seat_send_capabilities(resource, (seat_client->transient_seat != NULL) ? seat_client->transient_seat->capabilities : 0);

    if (bound_version >= WL_SEAT_NAME_SINCE_VERSION) {
        wl_seat_send_name(resource, (transient_seat != NULL) ? transient_seat->name : "");
    }
}

static u32 wayland_dnd_choose_action(u32 source_actions, u32 offer_actions, u32 preferred_action) {
    u32 common_actions = source_actions & offer_actions;

    if (common_actions == 0) {
        return WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE;
    }

    if (preferred_action != 0 && (common_actions & preferred_action) != 0) {
        return preferred_action;
    }

    if ((common_actions & WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY) != 0) {
        return WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY;
    }

    if ((common_actions & WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE) != 0) {
        return WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE;
    }

    if ((common_actions & WL_DATA_DEVICE_MANAGER_DND_ACTION_ASK) != 0) {
        return WL_DATA_DEVICE_MANAGER_DND_ACTION_ASK;
    }

    return WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE;
}

static void wayland_dnd_update_offer_action(Wayland_Data_Offer *offer) {
    if (offer == NULL || !offer->is_dnd) return;

    u32 source_actions = WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY;

    if (offer->source_valid && offer->source != NULL && offer->source->actions_set) {
        source_actions = offer->source->dnd_actions;
    }

    u32 next_action = wayland_dnd_choose_action(source_actions, offer->dnd_actions, offer->preferred_action);

    if (next_action == offer->chosen_action) return;

    offer->chosen_action = next_action;

    if (offer->resource != NULL && wl_resource_get_version(offer->resource) >= 3) {
        wl_data_offer_send_action(offer->resource, next_action);
    }

    if (offer->source_valid && offer->source != NULL && offer->source->resource != NULL &&
        wl_resource_get_version(offer->source->resource) >= 3) {
        wl_data_source_send_action(offer->source->resource, next_action);
    }
}

static void wayland_data_offer_accept_request(struct wl_client *client, struct wl_resource *resource, uint32_t serial, const char *mime_type) {
    UNUSED(client);
    UNUSED(serial);

    Wayland_Data_Offer *offer = wl_resource_get_user_data(resource);

    if (offer == NULL) return;

    offer->accepted = (mime_type != NULL);

    if (offer->source_valid && offer->source != NULL && offer->source->resource != NULL) {
        wl_data_source_send_target(offer->source->resource, mime_type);
    }
}

static void wayland_data_offer_receive_request(struct wl_client *client, struct wl_resource *resource, const char *mime_type, int32_t file_descriptor) {
    UNUSED(client);

    Wayland_Data_Offer *offer = wl_resource_get_user_data(resource);

    if (offer != NULL && offer->source_valid && offer->source != NULL && offer->source->resource != NULL) {
        wl_data_source_send_send(offer->source->resource, mime_type, file_descriptor);
    }

    close(file_descriptor);
}

static void wayland_data_offer_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_data_offer_finish_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);

    Wayland_Data_Offer *offer = wl_resource_get_user_data(resource);

    if (offer == NULL) return;

    if (!offer->is_dnd || !offer->dropped || !offer->accepted ||
        offer->chosen_action == WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE ||
        offer->chosen_action == WL_DATA_DEVICE_MANAGER_DND_ACTION_ASK) {
        wl_resource_post_error(resource, WL_DATA_OFFER_ERROR_INVALID_FINISH, "cannot finish invalid drag offer");
        return;
    }

    offer->finished = true;

    if (offer->source_valid && offer->source != NULL && offer->source->resource != NULL &&
        wl_resource_get_version(offer->source->resource) >= 3) {
        wl_data_source_send_dnd_finished(offer->source->resource);
    }

    if (wayland_state->drag_offer == offer) {
        wayland_state->drag_offer = NULL;
    }

    wayland_state->drag_source = NULL;
    wayland_state->drag_icon   = NULL;
}

static void wayland_data_offer_set_actions_request(struct wl_client *client, struct wl_resource *resource, uint32_t dnd_actions, uint32_t preferred_action) {
    UNUSED(client);

    Wayland_Data_Offer *offer = wl_resource_get_user_data(resource);

    if (offer == NULL) return;

    if ((dnd_actions & ~((u32)WAYLAND_ALL_DND_ACTIONS)) != 0) {
        wl_resource_post_error(resource, WL_DATA_OFFER_ERROR_INVALID_ACTION_MASK, "invalid dnd action mask");
        return;
    }

    if ((preferred_action & ~((u32)WAYLAND_ALL_DND_ACTIONS)) != 0 ||
        (preferred_action != 0 && (preferred_action & (preferred_action - 1)) != 0)) {
        wl_resource_post_error(resource, WL_DATA_OFFER_ERROR_INVALID_ACTION, "preferred action must be a single action");
        return;
    }

    if (!offer->is_dnd) {
        wl_resource_post_error(resource, WL_DATA_OFFER_ERROR_INVALID_OFFER, "set_actions is only valid for drag-and-drop offers");
        return;
    }

    offer->dnd_actions      = dnd_actions;
    offer->preferred_action = preferred_action;
    wayland_dnd_update_offer_action(offer);
}

static void wayland_data_offer_destroy_handler(struct wl_resource *resource) {
    Wayland_Data_Offer *offer = wl_resource_get_user_data(resource);

    if (offer == NULL) return;

    if (wayland_state->drag_offer == offer) {
        wayland_state->drag_offer = NULL;
    }

    wl_list_remove(&offer->link);
    memory_free(default_allocator, offer);
}

static const struct wl_data_offer_interface wayland_data_offer_implementation = {
    .accept      = wayland_data_offer_accept_request,
    .receive     = wayland_data_offer_receive_request,
    .destroy     = wayland_data_offer_destroy_request,
    .finish      = wayland_data_offer_finish_request,
    .set_actions = wayland_data_offer_set_actions_request,
};

static void wayland_seat_send_selection_to_client(struct wl_client *client) {
    if (client == NULL) return;

    Wayland_Data_Source *source = wayland_state->selection_source;
    Wayland_Data_Device *device = NULL;

    if (source != NULL && session_is_locked() && source->resource != NULL && wl_resource_get_client(source->resource) != client) {
        source = NULL;
    }

    wl_list_for_each(device, &wayland_state->data_devices, link) {
        if (wl_resource_get_client(device->resource) != client) continue;

        if (source == NULL) {
            wl_data_device_send_selection(device->resource, NULL);
            continue;
        }

        uint32_t version                   = wl_resource_get_version(device->resource);
        struct wl_resource *offer_resource = wl_resource_create(client, &wl_data_offer_interface, version, 0);

        if (offer_resource == NULL) continue;

        Wayland_Data_Offer *offer = memory_allocate(default_allocator, sizeof(Wayland_Data_Offer));
        offer->resource           = offer_resource;
        offer->source             = source;
        offer->source_valid       = true;
        offer->is_dnd             = false;

        wl_list_insert(&wayland_state->data_offers, &offer->link);
        wl_resource_set_implementation(offer_resource, &wayland_data_offer_implementation, offer, wayland_data_offer_destroy_handler);
        wl_data_device_send_data_offer(device->resource, offer_resource);

        for (int i = 0; i < source->mime_types.count; i++) {
            char *mime_cstring = to_cstring_with_allocator(source->mime_types.data[i], temporary_allocator);
            wl_data_offer_send_offer(offer_resource, mime_cstring);
        }

        wl_data_device_send_selection(device->resource, offer_resource);
    }
}

static void wayland_data_source_offer_request(struct wl_client *client, struct wl_resource *resource, const char *mime_type) {
    UNUSED(client);

    if (mime_type == NULL) return;

    Wayland_Data_Source *source = wl_resource_get_user_data(resource);
    array_string_add(&source->mime_types, string_from_cstring(mime_type));
}

static void wayland_data_source_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_data_source_set_actions_request(struct wl_client *client, struct wl_resource *resource, uint32_t dnd_actions) {
    UNUSED(client);

    if ((dnd_actions & ~((u32)WAYLAND_ALL_DND_ACTIONS)) != 0) {
        wl_resource_post_error(resource, WL_DATA_SOURCE_ERROR_INVALID_ACTION_MASK, "invalid dnd action mask");
        return;
    }

    Wayland_Data_Source *source = wl_resource_get_user_data(resource);
    source->dnd_actions         = dnd_actions;
    source->actions_set         = true;
}

static void wayland_data_source_destroy_handler(struct wl_resource *resource) {
    Wayland_Data_Source *source = wl_resource_get_user_data(resource);

    if (source == NULL) return;

    Wayland_Data_Offer *offer = NULL;

    wl_list_for_each(offer, &wayland_state->data_offers, link) {
        if (offer->source == source) {
            offer->source       = NULL;
            offer->source_valid = false;
        }
    }

    if (wayland_state->selection_source == source) {
        wayland_state->selection_source = NULL;

        if (wayland_state->keyboard_focus != NULL && wayland_state->keyboard_focus->resource != NULL) {
            wayland_seat_send_selection_to_client(wl_resource_get_client(wayland_state->keyboard_focus->resource));
        }
    }

    if (wayland_state->drag_source == source) {
        wayland_seat_cancel_drag();
    }

    wayland_toplevel_drag_handle_data_source_destroyed(source);

    for (int i = 0; i < source->mime_types.count; i++) {
        string_free(&source->mime_types.data[i]);
    }

    array_string_free(&source->mime_types);
    wl_list_remove(&source->link);
    memory_free(default_allocator, source);
}

static const struct wl_data_source_interface wayland_data_source_implementation = {
    .offer       = wayland_data_source_offer_request,
    .destroy     = wayland_data_source_destroy_request,
    .set_actions = wayland_data_source_set_actions_request,
};

bool wayland_seat_drag_is_active(void) {
    return wayland_state != NULL && wayland_state->drag_active;
}

static void wayland_dnd_send_leave_to_focus(void) {
    Wayland_Surface *focus = wayland_state->drag_focus;

    if (focus != NULL && focus->resource != NULL) {
        struct wl_client *target_client = wl_resource_get_client(focus->resource);
        Wayland_Data_Device *device     = NULL;

        wl_list_for_each(device, &wayland_state->data_devices, link) {
            if (wl_resource_get_client(device->resource) == target_client) {
                wl_data_device_send_leave(device->resource);
            }
        }
    }

    wayland_state->drag_focus = NULL;
    wayland_state->drag_offer = NULL;
}

void wayland_seat_drag_handle_motion(Wayland_Surface *surface, u32 time_milliseconds, float64 surface_x, float64 surface_y) {
    if (!wayland_state->drag_active) return;

    if (surface != wayland_state->drag_focus) {
        wayland_dnd_send_leave_to_focus();
        wayland_state->drag_focus = surface;

        if (surface != NULL && surface->resource != NULL && wayland_state->drag_source != NULL) {
            struct wl_client *target_client = wl_resource_get_client(surface->resource);
            Wayland_Data_Device *device     = NULL;

            wl_list_for_each(device, &wayland_state->data_devices, link) {
                if (wl_resource_get_client(device->resource) != target_client) continue;

                uint32_t version                   = wl_resource_get_version(device->resource);
                struct wl_resource *offer_resource = wl_resource_create(target_client, &wl_data_offer_interface, version, 0);

                if (offer_resource == NULL) continue;

                Wayland_Data_Offer *offer = memory_allocate(default_allocator, sizeof(Wayland_Data_Offer));
                offer->resource           = offer_resource;
                offer->source             = wayland_state->drag_source;
                offer->source_valid       = true;
                offer->is_dnd             = true;

                wl_list_insert(&wayland_state->data_offers, &offer->link);
                wl_resource_set_implementation(offer_resource, &wayland_data_offer_implementation, offer, wayland_data_offer_destroy_handler);
                wl_data_device_send_data_offer(device->resource, offer_resource);

                for (int i = 0; i < wayland_state->drag_source->mime_types.count; i++) {
                    char *mime_cstring = to_cstring_with_allocator(wayland_state->drag_source->mime_types.data[i], temporary_allocator);
                    wl_data_offer_send_offer(offer_resource, mime_cstring);
                }

                if (version >= 3) {
                    u32 source_actions = wayland_state->drag_source->actions_set ? wayland_state->drag_source->dnd_actions : WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY;
                    wl_data_offer_send_source_actions(offer_resource, source_actions);
                }

                wayland_state->drag_offer = offer;
                wl_data_device_send_enter(device->resource, wayland_next_serial(), surface->resource,
                                          wl_fixed_from_double(surface_x), wl_fixed_from_double(surface_y), offer_resource);
                break;
            }
        }
    } else if (surface != NULL && surface->resource != NULL) {
        struct wl_client *target_client = wl_resource_get_client(surface->resource);
        Wayland_Data_Device *device     = NULL;

        wl_list_for_each(device, &wayland_state->data_devices, link) {
            if (wl_resource_get_client(device->resource) == target_client) {
                wl_data_device_send_motion(device->resource, time_milliseconds,
                                           wl_fixed_from_double(surface_x), wl_fixed_from_double(surface_y));
            }
        }
    }
}

void wayland_seat_drag_handle_drop(void) {
    if (!wayland_state->drag_active) return;

    Wayland_Surface *focus      = wayland_state->drag_focus;
    Wayland_Data_Offer *offer   = wayland_state->drag_offer;
    Wayland_Data_Source *source = wayland_state->drag_source;

    wayland_state->drag_active = false;
    wayland_state->drag_focus  = NULL;
    wayland_state->drag_origin = NULL;
    wayland_state->drag_icon   = NULL;

    if (focus != NULL && focus->resource != NULL && offer != NULL && offer->accepted &&
        offer->chosen_action != WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE) {
        offer->dropped = true;

        struct wl_client *target_client = wl_resource_get_client(focus->resource);
        Wayland_Data_Device *device     = NULL;

        wl_list_for_each(device, &wayland_state->data_devices, link) {
            if (wl_resource_get_client(device->resource) == target_client) {
                wl_data_device_send_drop(device->resource);
            }
        }

        if (source != NULL && source->resource != NULL && wl_resource_get_version(source->resource) >= 3) {
            wl_data_source_send_dnd_drop_performed(source->resource);
        }

        wayland_toplevel_drag_handle_drag_ended(source, true);
        return;
    }

    if (focus != NULL && focus->resource != NULL) {
        struct wl_client *target_client = wl_resource_get_client(focus->resource);
        Wayland_Data_Device *device     = NULL;

        wl_list_for_each(device, &wayland_state->data_devices, link) {
            if (wl_resource_get_client(device->resource) == target_client) {
                wl_data_device_send_leave(device->resource);
            }
        }
    }

    if (source != NULL && source->resource != NULL) {
        wl_data_source_send_cancelled(source->resource);
    }

    wayland_toplevel_drag_handle_drag_ended(source, false);
    wayland_state->drag_offer  = NULL;
    wayland_state->drag_source = NULL;
}

void wayland_seat_cancel_drag(void) {
    if (!wayland_state->drag_active && wayland_state->drag_source == NULL) return;

    Wayland_Data_Source *source = wayland_state->drag_source;

    wayland_dnd_send_leave_to_focus();
    wayland_state->drag_active = false;
    wayland_state->drag_source = NULL;
    wayland_state->drag_origin = NULL;
    wayland_state->drag_icon   = NULL;

    if (source != NULL && source->resource != NULL) {
        wl_data_source_send_cancelled(source->resource);
    }

    wayland_toplevel_drag_handle_drag_ended(source, false);
}

void wayland_seat_cancel_drag_for_surface(Wayland_Surface *surface) {
    if (surface == NULL) return;

    if (wayland_state->drag_focus == surface) {
        wayland_dnd_send_leave_to_focus();
    }

    if (wayland_state->drag_origin == surface) {
        wayland_seat_cancel_drag();
    }
}

static void wayland_data_device_start_drag_request(struct wl_client *client, struct wl_resource *resource, struct wl_resource *source_resource, struct wl_resource *origin_resource, struct wl_resource *icon_resource, uint32_t serial) {
    Wayland_Data_Device *device = wl_resource_get_user_data(resource);

    if (device != NULL && device->is_transient_seat) return;

    if (icon_resource != NULL) {
        Wayland_Surface *icon_surface = wl_resource_get_user_data(icon_resource);

        if (icon_surface != NULL && ((icon_surface->role != WAYLAND_SURFACE_ROLE_NONE && icon_surface->role != WAYLAND_SURFACE_ROLE_DND_ICON) || icon_surface->xdg_surface != NULL)) {
            wl_resource_post_error(resource, WL_DATA_DEVICE_ERROR_ROLE, "drag icon surface already has a different role");
            return;
        }
    }

    if (source_resource != NULL) {
        Wayland_Data_Source *source = wl_resource_get_user_data(source_resource);

        if (source != NULL && source->used_for_drag) {
            wl_resource_post_error(resource, WL_DATA_DEVICE_ERROR_USED_SOURCE, "data source was already used for drag");
            return;
        }
    }

    bool valid_serial = false;

    for (int i = 0; i < wayland_state->recent_input_serial_count; i++) {
        Wayland_Input_Serial_Entry entry = wayland_state->recent_input_serials[i];

        if (entry.client == client && entry.serial == serial) {
            valid_serial = true;
            break;
        }
    }

    if (!valid_serial) return;

    if (session_is_locked()) return;

    wayland_seat_cancel_drag();

    Wayland_Data_Source *source = (source_resource != NULL) ? wl_resource_get_user_data(source_resource) : NULL;
    Wayland_Surface *origin     = (origin_resource != NULL) ? wl_resource_get_user_data(origin_resource) : NULL;
    Wayland_Surface *icon       = (icon_resource != NULL) ? wl_resource_get_user_data(icon_resource) : NULL;

    if (source != NULL) {
        source->used_for_drag = true;
    }

    if (icon != NULL) {
        icon->role = WAYLAND_SURFACE_ROLE_DND_ICON;
    }

    wayland_state->drag_active = true;
    wayland_state->drag_source = source;
    wayland_state->drag_origin = origin;
    wayland_state->drag_icon   = icon;
    wayland_state->drag_focus  = NULL;
    wayland_state->drag_offer  = NULL;

    wayland_toplevel_drag_handle_drag_started(source);
    wayland_seat_update_pointer_focus(NULL, 0.0, 0.0);
}

static void wayland_data_device_set_selection_request(struct wl_client *client, struct wl_resource *resource, struct wl_resource *source_resource, uint32_t serial) {
    Wayland_Data_Device *device = wl_resource_get_user_data(resource);

    if (device != NULL && device->is_transient_seat) return;

    if (lock_screen_is_locked() || (wayland_session_lock_is_locked() && !wayland_session_lock_is_lock_client(client))) {
        return;
    }

    if (source_resource != NULL) {
        bool valid_serial = false;

        for (int i = 0; i < wayland_state->recent_input_serial_count; i++) {
            Wayland_Input_Serial_Entry entry = wayland_state->recent_input_serials[i];

            if (entry.client == client && entry.serial == serial) {
                valid_serial = true;
                break;
            }
        }

        if (!valid_serial) return;
    }

    Wayland_Data_Source *previous = wayland_state->selection_source;
    Wayland_Data_Source *next     = (source_resource != NULL) ? wl_resource_get_user_data(source_resource) : NULL;

    if (next != NULL && next->used_for_toplevel_drag) {
        if (next->toplevel_drag_manager_resource != NULL) {
            wl_resource_post_error(next->toplevel_drag_manager_resource, XDG_TOPLEVEL_DRAG_MANAGER_V1_ERROR_INVALID_SOURCE, "data_source already used for toplevel drag");
        } else {
            wl_client_post_implementation_error(client, "data_source already used for toplevel drag");
        }

        return;
    }

    if (next != NULL) {
        next->used_for_selection = true;
    }

    if (previous != NULL && previous != next && previous->resource != NULL) {
        wl_data_source_send_cancelled(previous->resource);
    }

    wayland_state->selection_source = next;

    if (wayland_state->keyboard_focus != NULL && wayland_state->keyboard_focus->resource != NULL) {
        wayland_seat_send_selection_to_client(wl_resource_get_client(wayland_state->keyboard_focus->resource));
    }
}

static void wayland_data_device_release_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_data_device_destroy_handler(struct wl_resource *resource) {
    Wayland_Data_Device *device = wl_resource_get_user_data(resource);

    if (device == NULL) return;

    wl_list_remove(&device->link);
    memory_free(default_allocator, device);
}

static const struct wl_data_device_interface wayland_data_device_implementation = {
    .start_drag    = wayland_data_device_start_drag_request,
    .set_selection = wayland_data_device_set_selection_request,
    .release       = wayland_data_device_release_request,
};

static void wayland_data_device_manager_create_data_source_request(struct wl_client *client, struct wl_resource *resource, uint32_t source_id) {
    uint32_t version                    = wl_resource_get_version(resource);
    struct wl_resource *source_resource = wl_resource_create(client, &wl_data_source_interface, version, source_id);

    if (source_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Data_Source *source = memory_allocate(default_allocator, sizeof(Wayland_Data_Source));
    source->resource            = source_resource;
    source->mime_types          = array_string_new();

    wl_list_insert(&wayland_state->data_sources, &source->link);
    wl_resource_set_implementation(source_resource, &wayland_data_source_implementation, source, wayland_data_source_destroy_handler);
}

static void wayland_data_device_manager_get_data_device_request(struct wl_client *client, struct wl_resource *resource, uint32_t device_id, struct wl_resource *seat_resource) {
    Wayland_Seat_Client *seat_client = (seat_resource != NULL) ? wl_resource_get_user_data(seat_resource) : NULL;

    uint32_t version                    = wl_resource_get_version(resource);
    struct wl_resource *device_resource = wl_resource_create(client, &wl_data_device_interface, version, device_id);

    if (device_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Data_Device *device = memory_allocate(default_allocator, sizeof(Wayland_Data_Device));
    device->resource            = device_resource;

    if (seat_client != NULL && seat_client->is_transient_seat) {
        device->is_transient_seat = true;
        wl_list_init(&device->link);
    } else {
        wl_list_insert(&wayland_state->data_devices, &device->link);
    }

    wl_resource_set_implementation(device_resource, &wayland_data_device_implementation, device, wayland_data_device_destroy_handler);
}

#ifdef WL_DATA_DEVICE_MANAGER_RELEASE_SINCE_VERSION
static void wayland_data_device_manager_release_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}
#endif

static const struct wl_data_device_manager_interface wayland_data_device_manager_implementation = {
    .create_data_source = wayland_data_device_manager_create_data_source_request,
    .get_data_device    = wayland_data_device_manager_get_data_device_request,
#ifdef WL_DATA_DEVICE_MANAGER_RELEASE_SINCE_VERSION
    .release            = wayland_data_device_manager_release_request,
#endif
};

static void wayland_data_device_manager_bind(struct wl_client *client, void *data, uint32_t version, uint32_t id) {
    UNUSED(data);

    uint32_t bound_version       = MIN(version, wayland_data_device_manager_supported_version());
    struct wl_resource *resource = wl_resource_create(client, &wl_data_device_manager_interface, bound_version, id);

    if (resource == NULL) {
        wl_client_post_no_memory(client);
        return;
    }

    wl_resource_set_implementation(resource, &wayland_data_device_manager_implementation, NULL, NULL);
}

void wayland_seat_set_keyboard_focus(Wayland_Surface *surface) {
    Wayland_Surface *previous = wayland_state->keyboard_focus;

    if (previous == surface) return;

    if (previous != NULL && previous->resource != NULL) {
        struct wl_client *previous_client = wl_resource_get_client(previous->resource);
        Wayland_Keyboard_Client *keyboard = NULL;

        wl_list_for_each(keyboard, &wayland_state->keyboard_clients, link) {
            if (wl_resource_get_client(keyboard->resource) == previous_client) {
                wl_keyboard_send_leave(keyboard->resource, wayland_next_serial(), previous->resource);
            }
        }
    }

    wayland_state->keyboard_focus = surface;

    if (surface != NULL && surface->resource != NULL) {
        struct wl_client *target_client   = wl_resource_get_client(surface->resource);
        Wayland_Keyboard_Client *keyboard = NULL;
        struct wl_array pressed_keys;

        wayland_seat_populate_pressed_keys(&pressed_keys);

        wl_list_for_each(keyboard, &wayland_state->keyboard_clients, link) {
            if (wl_resource_get_client(keyboard->resource) == target_client) {
                wl_keyboard_send_enter(keyboard->resource, wayland_next_serial(), surface->resource, &pressed_keys);
            }
        }

        wl_array_release(&pressed_keys);
        wayland_seat_send_modifiers();
        wayland_seat_send_selection_to_client(target_client);
    }

    wayland_tablet_update_pad_focus(surface);
}

void wayland_seat_update_pointer_focus(Wayland_Surface *surface, float64 surface_x, float64 surface_y) {
    Wayland_Surface *previous = wayland_state->pointer_focus;

    if (previous == surface) return;

    struct wl_client *previous_client = (previous != NULL && previous->resource != NULL) ? wl_resource_get_client(previous->resource) : NULL;
    struct wl_client *target_client   = (surface != NULL && surface->resource != NULL) ? wl_resource_get_client(surface->resource) : NULL;

    if (previous != NULL && previous->resource != NULL) {
        Wayland_Pointer_Client *pointer   = NULL;

        wl_list_for_each(pointer, &wayland_state->pointer_clients, link) {
            if (wl_resource_get_client(pointer->resource) == previous_client) {
                wl_pointer_send_leave(pointer->resource, wayland_next_serial(), previous->resource);

                if (wl_resource_get_version(pointer->resource) >= WL_POINTER_FRAME_SINCE_VERSION) {
                    wl_pointer_send_frame(pointer->resource);
                }
            }
        }
    }

    if (target_client != previous_client &&
        (wayland_state->cursor_surface != NULL || wayland_state->has_cursor_shape)) {
        wayland_state->cursor_surface   = NULL;
        wayland_state->cursor_hotspot_x = 0;
        wayland_state->cursor_hotspot_y = 0;
        wayland_state->has_cursor_shape = false;
        wayland_state->cursor_shape     = 0;
        wayland_image_copy_capture_handle_cursor_changed();
    }

    wayland_state->pointer_focus = surface;

    if (surface != NULL && surface->resource != NULL) {
        Wayland_Pointer_Client *pointer = NULL;
        u32 enter_serial                = wayland_next_serial();

        wayland_state->last_pointer_enter_serial = enter_serial;
        wayland_state->last_pointer_enter_client = target_client;

        wl_list_for_each(pointer, &wayland_state->pointer_clients, link) {
            if (wl_resource_get_client(pointer->resource) == target_client) {
                wl_pointer_send_enter(pointer->resource, enter_serial, surface->resource,
                                      wl_fixed_from_double(surface_x), wl_fixed_from_double(surface_y));

                if (wl_resource_get_version(pointer->resource) >= WL_POINTER_FRAME_SINCE_VERSION) {
                    wl_pointer_send_frame(pointer->resource);
                }
            }
        }
    } else {
        wayland_state->last_pointer_enter_client = NULL;
    }
}

void wayland_seat_clear_surface_focus(Wayland_Surface *surface) {
    if (wayland_state->keyboard_focus == surface) {
        wayland_state->keyboard_focus = NULL;
    }

    if (wayland_state->pointer_focus == surface) {
        wayland_state->pointer_focus = NULL;
    }
}

void wayland_seat_clear_surface_touch_focus(Wayland_Surface *surface) {
    for (int i = 0; i < MAXIMUM_TOUCH_POINTS; i++) {
        if (wayland_state->touch_points[i].active && wayland_state->touch_points[i].surface == surface) {
            wayland_state->touch_points[i].active  = false;
            wayland_state->touch_points[i].surface = NULL;
        }
    }
}

void wayland_seat_send_key(u32 time_milliseconds, u32 evdev_keycode, bool pressed) {
    Wayland_Surface *focus = wayland_state->keyboard_focus;

    if (focus == NULL || focus->resource == NULL) return;

    struct wl_client *client          = wl_resource_get_client(focus->resource);
    Wayland_Keyboard_Client *keyboard = NULL;
    u32 serial                        = wayland_next_serial();
    u32 state                         = pressed ? WL_KEYBOARD_KEY_STATE_PRESSED : WL_KEYBOARD_KEY_STATE_RELEASED;

    if (pressed) {
        wayland_seat_record_input_serial(client, serial, false);
    }

    wl_list_for_each(keyboard, &wayland_state->keyboard_clients, link) {
        if (wl_resource_get_client(keyboard->resource) == client) {
            wl_keyboard_send_key(keyboard->resource, serial, time_milliseconds, evdev_keycode, state);
        }
    }
}

void wayland_seat_send_modifiers(void) {
    Wayland_Surface *focus = wayland_state->keyboard_focus;

    if (focus == NULL || focus->resource == NULL || wayland_state->xkb_state == NULL) return;

    xkb_mod_mask_t depressed = xkb_state_serialize_mods(wayland_state->xkb_state, XKB_STATE_MODS_DEPRESSED);
    xkb_mod_mask_t latched   = xkb_state_serialize_mods(wayland_state->xkb_state, XKB_STATE_MODS_LATCHED);
    xkb_mod_mask_t locked    = xkb_state_serialize_mods(wayland_state->xkb_state, XKB_STATE_MODS_LOCKED);
    xkb_layout_index_t group = xkb_state_serialize_layout(wayland_state->xkb_state, XKB_STATE_LAYOUT_EFFECTIVE);

    struct wl_client *client          = wl_resource_get_client(focus->resource);
    Wayland_Keyboard_Client *keyboard = NULL;
    u32 serial                        = wayland_next_serial();

    wl_list_for_each(keyboard, &wayland_state->keyboard_clients, link) {
        if (wl_resource_get_client(keyboard->resource) == client) {
            wl_keyboard_send_modifiers(keyboard->resource, serial, depressed, latched, locked, group);
        }
    }
}

void wayland_seat_send_pointer_motion(Wayland_Surface *surface, u32 time_milliseconds, float64 surface_x, float64 surface_y) {
    if (surface == NULL || surface->resource == NULL) return;

    struct wl_client *client        = wl_resource_get_client(surface->resource);
    Wayland_Pointer_Client *pointer = NULL;

    wl_list_for_each(pointer, &wayland_state->pointer_clients, link) {
        if (wl_resource_get_client(pointer->resource) == client) {
            wl_pointer_send_motion(pointer->resource, time_milliseconds, wl_fixed_from_double(surface_x), wl_fixed_from_double(surface_y));

            if (wl_resource_get_version(pointer->resource) >= WL_POINTER_FRAME_SINCE_VERSION) {
                wl_pointer_send_frame(pointer->resource);
            }
        }
    }
}

void wayland_seat_send_pointer_button(u32 time_milliseconds, u32 button_code, bool pressed) {
    Wayland_Surface *focus = wayland_state->pointer_focus;

    if (focus == NULL || focus->resource == NULL) return;

    struct wl_client *client        = wl_resource_get_client(focus->resource);
    Wayland_Pointer_Client *pointer = NULL;
    u32 serial                      = wayland_next_serial();
    u32 state                       = pressed ? WL_POINTER_BUTTON_STATE_PRESSED : WL_POINTER_BUTTON_STATE_RELEASED;

    if (pressed) {
        wayland_seat_record_input_serial(client, serial, true);
    }

    wl_list_for_each(pointer, &wayland_state->pointer_clients, link) {
        if (wl_resource_get_client(pointer->resource) == client) {
            wl_pointer_send_button(pointer->resource, serial, time_milliseconds, button_code, state);

            if (wl_resource_get_version(pointer->resource) >= WL_POINTER_FRAME_SINCE_VERSION) {
                wl_pointer_send_frame(pointer->resource);
            }
        }
    }
}

void wayland_seat_send_pointer_axis_detailed(u32 time_milliseconds, bool horizontal, float64 delta_value, s32 value120, u32 axis_source, bool is_stop) {
    Wayland_Surface *focus = wayland_state->pointer_focus;

    if (focus == NULL || focus->resource == NULL) return;

    struct wl_client *client        = wl_resource_get_client(focus->resource);
    Wayland_Pointer_Client *pointer = NULL;
    u32 axis                        = horizontal ? WL_POINTER_AXIS_HORIZONTAL_SCROLL : WL_POINTER_AXIS_VERTICAL_SCROLL;

    wl_list_for_each(pointer, &wayland_state->pointer_clients, link) {
        if (wl_resource_get_client(pointer->resource) != client) continue;

        uint32_t version = wl_resource_get_version(pointer->resource);

        if (version >= WL_POINTER_AXIS_SOURCE_SINCE_VERSION) {
            if (axis_source != WL_POINTER_AXIS_SOURCE_WHEEL_TILT || version >= WL_POINTER_AXIS_SOURCE_WHEEL_TILT_SINCE_VERSION) {
                wl_pointer_send_axis_source(pointer->resource, axis_source);
            }
        }

#ifdef WL_POINTER_AXIS_RELATIVE_DIRECTION_SINCE_VERSION
        if (version >= WL_POINTER_AXIS_RELATIVE_DIRECTION_SINCE_VERSION) {
            wl_pointer_send_axis_relative_direction(pointer->resource, axis, WL_POINTER_AXIS_RELATIVE_DIRECTION_IDENTICAL);
        }
#endif

        if (is_stop) {
            if (version >= WL_POINTER_AXIS_STOP_SINCE_VERSION) {
                wl_pointer_send_axis_stop(pointer->resource, time_milliseconds, axis);
            }
        } else {
#ifdef WL_POINTER_AXIS_VALUE120_SINCE_VERSION
            if (value120 != 0 && version >= WL_POINTER_AXIS_VALUE120_SINCE_VERSION) {
                wl_pointer_send_axis_value120(pointer->resource, axis, value120);
            } else if (value120 != 0 && version >= WL_POINTER_AXIS_DISCRETE_SINCE_VERSION) {
                s32 discrete = value120 / 120;

                if (discrete == 0) {
                    discrete = (value120 > 0) ? 1 : -1;
                }

                wl_pointer_send_axis_discrete(pointer->resource, axis, discrete);
            }
#else
            if (value120 != 0 && version >= WL_POINTER_AXIS_DISCRETE_SINCE_VERSION) {
                s32 discrete = value120 / 120;

                if (discrete == 0) {
                    discrete = (value120 > 0) ? 1 : -1;
                }

                wl_pointer_send_axis_discrete(pointer->resource, axis, discrete);
            }
#endif

            wl_pointer_send_axis(pointer->resource, time_milliseconds, axis, wl_fixed_from_double(delta_value));
        }

        if (version >= WL_POINTER_FRAME_SINCE_VERSION) {
            wl_pointer_send_frame(pointer->resource);
        }
    }
}

void wayland_seat_send_pointer_axis(u32 time_milliseconds, bool horizontal, float64 delta_value) {
    s32 value120 = 0;

    if (delta_value != 0.0) {
        value120 = (s32)((delta_value / 15.0) * 120.0);

        if (value120 == 0) {
            value120 = (delta_value > 0.0) ? 120 : -120;
        }
    }

    wayland_seat_send_pointer_axis_detailed(time_milliseconds, horizontal, delta_value, value120, WL_POINTER_AXIS_SOURCE_WHEEL, delta_value == 0.0);
}

static Wayland_Touch_Point *wayland_touch_find_point(s32 touch_id) {
    for (int i = 0; i < MAXIMUM_TOUCH_POINTS; i++) {
        if (wayland_state->touch_points[i].active && wayland_state->touch_points[i].id == touch_id) {
            return &wayland_state->touch_points[i];
        }
    }

    return NULL;
}

void wayland_seat_send_touch_down(Wayland_Surface *surface, u32 time_milliseconds, s32 touch_id, float64 surface_x, float64 surface_y) {
    if (surface == NULL || surface->resource == NULL) return;

    Wayland_Touch_Point *slot = wayland_touch_find_point(touch_id);

    if (slot == NULL) {
        for (int i = 0; i < MAXIMUM_TOUCH_POINTS; i++) {
            if (!wayland_state->touch_points[i].active) {
                slot = &wayland_state->touch_points[i];
                break;
            }
        }
    }

    if (slot == NULL) return;

    slot->active    = true;
    slot->id        = touch_id;
    slot->surface   = surface;
    slot->surface_x = surface_x;
    slot->surface_y = surface_y;

    struct wl_client *client    = wl_resource_get_client(surface->resource);
    Wayland_Touch_Client *touch = NULL;
    u32 serial                  = wayland_next_serial();

    wayland_seat_record_input_serial(client, serial, true);

    wl_list_for_each(touch, &wayland_state->touch_clients, link) {
        if (wl_resource_get_client(touch->resource) == client) {
            wl_touch_send_down(touch->resource, serial, time_milliseconds, surface->resource, touch_id,
                               wl_fixed_from_double(surface_x), wl_fixed_from_double(surface_y));
        }
    }
}

void wayland_seat_send_touch_motion(u32 time_milliseconds, s32 touch_id, float64 surface_x, float64 surface_y) {
    Wayland_Touch_Point *slot = wayland_touch_find_point(touch_id);

    if (slot == NULL || slot->surface == NULL || slot->surface->resource == NULL) return;

    slot->surface_x = surface_x;
    slot->surface_y = surface_y;

    struct wl_client *client    = wl_resource_get_client(slot->surface->resource);
    Wayland_Touch_Client *touch = NULL;

    wl_list_for_each(touch, &wayland_state->touch_clients, link) {
        if (wl_resource_get_client(touch->resource) == client) {
            wl_touch_send_motion(touch->resource, time_milliseconds, touch_id,
                                 wl_fixed_from_double(surface_x), wl_fixed_from_double(surface_y));
        }
    }
}

void wayland_seat_send_touch_up(u32 time_milliseconds, s32 touch_id) {
    Wayland_Touch_Point *slot = wayland_touch_find_point(touch_id);

    if (slot == NULL) return;

    Wayland_Surface *surface = slot->surface;
    slot->active             = false;
    slot->surface            = NULL;

    if (surface == NULL || surface->resource == NULL) return;

    struct wl_client *client    = wl_resource_get_client(surface->resource);
    Wayland_Touch_Client *touch = NULL;
    u32 serial                  = wayland_next_serial();

    wl_list_for_each(touch, &wayland_state->touch_clients, link) {
        if (wl_resource_get_client(touch->resource) == client) {
            wl_touch_send_up(touch->resource, serial, time_milliseconds, touch_id);
        }
    }
}

void wayland_seat_send_touch_frame(void) {
    Wayland_Touch_Client *touch = NULL;

    wl_list_for_each(touch, &wayland_state->touch_clients, link) {
        if (touch->resource == NULL) continue;

        if (wayland_session_lock_is_locked() && !wayland_session_lock_is_lock_client(wl_resource_get_client(touch->resource))) {
            continue;
        }

        wl_touch_send_frame(touch->resource);
    }
}

void wayland_seat_send_touch_cancel(void) {
    for (int i = 0; i < MAXIMUM_TOUCH_POINTS; i++) {
        wayland_state->touch_points[i].active  = false;
        wayland_state->touch_points[i].surface = NULL;
    }

    Wayland_Touch_Client *touch = NULL;

    wl_list_for_each(touch, &wayland_state->touch_clients, link) {
        if (touch->resource == NULL) continue;

        if (wayland_session_lock_is_locked() && !wayland_session_lock_is_lock_client(wl_resource_get_client(touch->resource))) {
            continue;
        }

        wl_touch_send_cancel(touch->resource);
    }
}

void wayland_seat_send_touch_shape(s32 touch_id, float64 major, float64 minor) {
    Wayland_Touch_Point *slot = wayland_touch_find_point(touch_id);

    if (slot == NULL || slot->surface == NULL || slot->surface->resource == NULL) return;

    struct wl_client *client    = wl_resource_get_client(slot->surface->resource);
    Wayland_Touch_Client *touch = NULL;

    wl_list_for_each(touch, &wayland_state->touch_clients, link) {
        if (wl_resource_get_client(touch->resource) == client &&
            wl_resource_get_version(touch->resource) >= WL_TOUCH_SHAPE_SINCE_VERSION) {
            wl_touch_send_shape(touch->resource, touch_id, wl_fixed_from_double(major), wl_fixed_from_double(minor));
        }
    }
}

void wayland_seat_send_touch_orientation(s32 touch_id, float64 orientation) {
    Wayland_Touch_Point *slot = wayland_touch_find_point(touch_id);

    if (slot == NULL || slot->surface == NULL || slot->surface->resource == NULL) return;

    struct wl_client *client    = wl_resource_get_client(slot->surface->resource);
    Wayland_Touch_Client *touch = NULL;

    wl_list_for_each(touch, &wayland_state->touch_clients, link) {
        if (wl_resource_get_client(touch->resource) == client &&
            wl_resource_get_version(touch->resource) >= WL_TOUCH_ORIENTATION_SINCE_VERSION) {
            wl_touch_send_orientation(touch->resource, touch_id, wl_fixed_from_double(orientation));
        }
    }
}

bool wayland_seat_initialize(void) {
    if (!wayland_seat_initialize_xkb()) {
        fprintf(stderr, "Warning: failed to initialize XKB keymap\n");
    }

    uint32_t seat_version                     = wayland_seat_supported_version();
    uint32_t data_device_manager_version      = wayland_data_device_manager_supported_version();
    wayland_state->seat_global                = wl_global_create(wayland_state->display, &wl_seat_interface, seat_version, NULL, wayland_seat_bind);
    wayland_state->data_device_manager_global = wl_global_create(wayland_state->display, &wl_data_device_manager_interface, data_device_manager_version, NULL, wayland_data_device_manager_bind);

    return wayland_state->seat_global != NULL;
}

void wayland_seat_shutdown(void) {
    wayland_seat_cancel_drag();

    if (wayland_state->data_device_manager_global != NULL) {
        wl_global_destroy(wayland_state->data_device_manager_global);
        wayland_state->data_device_manager_global = NULL;
    }

    if (wayland_state->seat_global != NULL) {
        wl_global_destroy(wayland_state->seat_global);
        wayland_state->seat_global = NULL;
    }

    if (wayland_state->xkb_state != NULL) {
        xkb_state_unref(wayland_state->xkb_state);
        wayland_state->xkb_state = NULL;
    }

    if (wayland_state->xkb_keymap != NULL) {
        xkb_keymap_unref(wayland_state->xkb_keymap);
        wayland_state->xkb_keymap = NULL;
    }

    if (wayland_state->xkb_context != NULL) {
        xkb_context_unref(wayland_state->xkb_context);
        wayland_state->xkb_context = NULL;
    }

    if (wayland_state->keymap_file_descriptor >= 0) {
        close(wayland_state->keymap_file_descriptor);
        wayland_state->keymap_file_descriptor = -1;
    }
}
