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

    size_t keymap_size = strlen(keymap_string) + 1;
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

static void wayland_pointer_set_cursor_request(struct wl_client *client, struct wl_resource *resource, uint32_t serial, struct wl_resource *surface_resource, int32_t hotspot_x, int32_t hotspot_y) {
    UNUSED(client);
    UNUSED(resource);
    UNUSED(serial);

    if (surface_resource == NULL) {
        wayland_state->cursor_surface   = NULL;
        wayland_state->cursor_hotspot_x = 0;
        wayland_state->cursor_hotspot_y = 0;
        backend_schedule_all_outputs();
        return;
    }

    Wayland_Surface *surface        = wl_resource_get_user_data(surface_resource);
    surface->role                   = WAYLAND_SURFACE_ROLE_CURSOR;
    wayland_state->cursor_surface   = surface;
    wayland_state->cursor_hotspot_x = hotspot_x;
    wayland_state->cursor_hotspot_y = hotspot_y;

    backend_schedule_all_outputs();
}

static const struct wl_pointer_interface wayland_pointer_implementation = {
    .set_cursor = wayland_pointer_set_cursor_request,
    .release    = wayland_pointer_release_request,
};

static void wayland_seat_release_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_seat_get_pointer_request(struct wl_client *client, struct wl_resource *resource, uint32_t pointer_id) {
    uint32_t version                    = wl_resource_get_version(resource);
    struct wl_resource *pointer_resource = wl_resource_create(client, &wl_pointer_interface, version, pointer_id);

    if (pointer_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Pointer_Client *pointer = memory_allocate(default_allocator, sizeof(Wayland_Pointer_Client));
    pointer->resource               = pointer_resource;

    wl_list_insert(&wayland_state->pointer_clients, &pointer->link);
    wl_resource_set_implementation(pointer_resource, &wayland_pointer_implementation, pointer, wayland_pointer_destroy_handler);
}

static void wayland_seat_get_keyboard_request(struct wl_client *client, struct wl_resource *resource, uint32_t keyboard_id) {
    uint32_t version                     = wl_resource_get_version(resource);
    struct wl_resource *keyboard_resource = wl_resource_create(client, &wl_keyboard_interface, version, keyboard_id);

    if (keyboard_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Keyboard_Client *keyboard = memory_allocate(default_allocator, sizeof(Wayland_Keyboard_Client));
    keyboard->resource                = keyboard_resource;

    wl_list_insert(&wayland_state->keyboard_clients, &keyboard->link);
    wl_resource_set_implementation(keyboard_resource, &wayland_keyboard_implementation, keyboard, wayland_keyboard_destroy_handler);

    if (wayland_state->keymap_file_descriptor >= 0) {
        wl_keyboard_send_keymap(keyboard_resource, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, wayland_state->keymap_file_descriptor, (uint32_t)wayland_state->keymap_size);
    }

    if (version >= 4) {
        wl_keyboard_send_repeat_info(keyboard_resource, 25, 400);
    }

    if (!lock_screen_is_locked() && !launcher_is_open() && wayland_state->keyboard_focus != NULL && wayland_state->keyboard_focus->resource != NULL &&
        wl_resource_get_client(wayland_state->keyboard_focus->resource) == client) {
        struct wl_array empty_keys;
        wl_array_init(&empty_keys);
        wl_keyboard_send_enter(keyboard_resource, wayland_next_serial(), wayland_state->keyboard_focus->resource, &empty_keys);
        wl_array_release(&empty_keys);
    }
}

static void wayland_seat_get_touch_request(struct wl_client *client, struct wl_resource *resource, uint32_t touch_id) {
    UNUSED(client);
    UNUSED(touch_id);
    wl_resource_post_error(resource, WL_SEAT_ERROR_MISSING_CAPABILITY, "touch capability not supported");
}

static const struct wl_seat_interface wayland_seat_implementation = {
    .get_pointer  = wayland_seat_get_pointer_request,
    .get_keyboard = wayland_seat_get_keyboard_request,
    .get_touch    = wayland_seat_get_touch_request,
    .release      = wayland_seat_release_request,
};

static void wayland_seat_bind(struct wl_client *client, void *data, uint32_t version, uint32_t id) {
    UNUSED(data);

    uint32_t bound_version       = MIN(version, 7U);
    struct wl_resource *resource = wl_resource_create(client, &wl_seat_interface, bound_version, id);

    if (resource == NULL) {
        wl_client_post_no_memory(client);
        return;
    }

    wl_resource_set_implementation(resource, &wayland_seat_implementation, NULL, NULL);
    wl_seat_send_capabilities(resource, WL_SEAT_CAPABILITY_POINTER | WL_SEAT_CAPABILITY_KEYBOARD);

    if (bound_version >= 2) {
        wl_seat_send_name(resource, "seat0");
    }
}

static void wayland_data_offer_accept_request(struct wl_client *client, struct wl_resource *resource, uint32_t serial, const char *mime_type) {
    UNUSED(client);
    UNUSED(serial);

    Wayland_Data_Offer *offer = wl_resource_get_user_data(resource);

    if (offer != NULL && offer->source_valid && offer->source != NULL && offer->source->resource != NULL) {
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
    UNUSED(resource);
}

static void wayland_data_offer_set_actions_request(struct wl_client *client, struct wl_resource *resource, uint32_t dnd_actions, uint32_t preferred_action) {
    UNUSED(client);
    UNUSED(resource);
    UNUSED(dnd_actions);
    UNUSED(preferred_action);
}

static void wayland_data_offer_destroy_handler(struct wl_resource *resource) {
    Wayland_Data_Offer *offer = wl_resource_get_user_data(resource);
    memory_free(default_allocator, offer);
}

static const struct wl_data_offer_interface wayland_data_offer_implementation = {
    .accept      = wayland_data_offer_accept_request,
    .receive     = wayland_data_offer_receive_request,
    .destroy     = wayland_data_offer_destroy_request,
    .finish      = wayland_data_offer_finish_request,
    .set_actions = wayland_data_offer_set_actions_request,
};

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
    UNUSED(resource);
    UNUSED(dnd_actions);
}

static void wayland_data_source_destroy_handler(struct wl_resource *resource) {
    Wayland_Data_Source *source = wl_resource_get_user_data(resource);

    if (source == NULL) return;

    if (wayland_state->selection_source == source) {
        wayland_state->selection_source = NULL;
    }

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

static void wayland_seat_send_selection_to_client(struct wl_client *client) {
    Wayland_Data_Source *source = wayland_state->selection_source;
    Wayland_Data_Device *device = NULL;

    wl_list_for_each(device, &wayland_state->data_devices, link) {
        if (wl_resource_get_client(device->resource) != client) continue;

        if (source == NULL) {
            wl_data_device_send_selection(device->resource, NULL);
            continue;
        }

        uint32_t version = wl_resource_get_version(device->resource);
        struct wl_resource *offer_resource = wl_resource_create(client, &wl_data_offer_interface, version, 0);

        if (offer_resource == NULL) continue;

        Wayland_Data_Offer *offer = memory_allocate(default_allocator, sizeof(Wayland_Data_Offer));
        offer->resource           = offer_resource;
        offer->source             = source;
        offer->source_valid       = true;

        wl_resource_set_implementation(offer_resource, &wayland_data_offer_implementation, offer, wayland_data_offer_destroy_handler);
        wl_data_device_send_data_offer(device->resource, offer_resource);

        for (int i = 0; i < source->mime_types.count; i++) {
            char *mime_cstring = to_cstring_with_allocator(source->mime_types.data[i], temporary_allocator);
            wl_data_offer_send_offer(offer_resource, mime_cstring);
        }

        wl_data_device_send_selection(device->resource, offer_resource);
    }
}

static void wayland_data_device_start_drag_request(struct wl_client *client, struct wl_resource *resource, struct wl_resource *source_resource, struct wl_resource *origin_resource, struct wl_resource *icon_resource, uint32_t serial) {
    UNUSED(client);
    UNUSED(resource);
    UNUSED(source_resource);
    UNUSED(origin_resource);
    UNUSED(icon_resource);
    UNUSED(serial);
}

static void wayland_data_device_set_selection_request(struct wl_client *client, struct wl_resource *resource, struct wl_resource *source_resource, uint32_t serial) {
    UNUSED(client);
    UNUSED(resource);
    UNUSED(serial);

    Wayland_Data_Source *previous = wayland_state->selection_source;
    Wayland_Data_Source *next     = (source_resource != NULL) ? wl_resource_get_user_data(source_resource) : NULL;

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
    uint32_t version                   = wl_resource_get_version(resource);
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
    UNUSED(seat_resource);

    uint32_t version                   = wl_resource_get_version(resource);
    struct wl_resource *device_resource = wl_resource_create(client, &wl_data_device_interface, version, device_id);

    if (device_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Data_Device *device = memory_allocate(default_allocator, sizeof(Wayland_Data_Device));
    device->resource            = device_resource;

    wl_list_insert(&wayland_state->data_devices, &device->link);
    wl_resource_set_implementation(device_resource, &wayland_data_device_implementation, device, wayland_data_device_destroy_handler);
}

static const struct wl_data_device_manager_interface wayland_data_device_manager_implementation = {
    .create_data_source = wayland_data_device_manager_create_data_source_request,
    .get_data_device    = wayland_data_device_manager_get_data_device_request,
};

static void wayland_data_device_manager_bind(struct wl_client *client, void *data, uint32_t version, uint32_t id) {
    UNUSED(data);

    uint32_t bound_version       = MIN(version, 3U);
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
        struct wl_array empty_keys;

        wl_array_init(&empty_keys);

        wl_list_for_each(keyboard, &wayland_state->keyboard_clients, link) {
            if (wl_resource_get_client(keyboard->resource) == target_client) {
                wl_keyboard_send_enter(keyboard->resource, wayland_next_serial(), surface->resource, &empty_keys);
            }
        }

        wl_array_release(&empty_keys);
        wayland_seat_send_modifiers();
        wayland_seat_send_selection_to_client(target_client);
    }
}

void wayland_seat_update_pointer_focus(Wayland_Surface *surface, float64 surface_x, float64 surface_y) {
    Wayland_Surface *previous = wayland_state->pointer_focus;

    if (previous == surface) return;

    if (previous != NULL && previous->resource != NULL) {
        struct wl_client *previous_client = wl_resource_get_client(previous->resource);
        Wayland_Pointer_Client *pointer   = NULL;

        wl_list_for_each(pointer, &wayland_state->pointer_clients, link) {
            if (wl_resource_get_client(pointer->resource) == previous_client) {
                wl_pointer_send_leave(pointer->resource, wayland_next_serial(), previous->resource);

                if (wl_resource_get_version(pointer->resource) >= 5) {
                    wl_pointer_send_frame(pointer->resource);
                }
            }
        }
    }

    wayland_state->pointer_focus = surface;

    if (surface != NULL && surface->resource != NULL) {
        struct wl_client *target_client = wl_resource_get_client(surface->resource);
        Wayland_Pointer_Client *pointer = NULL;

        wl_list_for_each(pointer, &wayland_state->pointer_clients, link) {
            if (wl_resource_get_client(pointer->resource) == target_client) {
                wl_pointer_send_enter(pointer->resource, wayland_next_serial(), surface->resource,
                                      wl_fixed_from_double(surface_x), wl_fixed_from_double(surface_y));

                if (wl_resource_get_version(pointer->resource) >= 5) {
                    wl_pointer_send_frame(pointer->resource);
                }
            }
        }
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

static void wayland_seat_record_input_serial(struct wl_client *client, u32 serial, bool is_pointer_button) {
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

    for (int i = 0; i < wayland_state->recent_input_serial_count; i++) {
        Wayland_Input_Serial_Entry entry = wayland_state->recent_input_serials[i];

        if (entry.client == client && entry.serial == serial) {
            return true;
        }
    }

    return false;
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

            if (wl_resource_get_version(pointer->resource) >= 5) {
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

            if (wl_resource_get_version(pointer->resource) >= 5) {
                wl_pointer_send_frame(pointer->resource);
            }
        }
    }
}

void wayland_seat_send_pointer_axis(u32 time_milliseconds, bool horizontal, float64 delta_value) {
    Wayland_Surface *focus = wayland_state->pointer_focus;

    if (focus == NULL || focus->resource == NULL) return;

    struct wl_client *client        = wl_resource_get_client(focus->resource);
    Wayland_Pointer_Client *pointer = NULL;
    u32 axis                        = horizontal ? WL_POINTER_AXIS_HORIZONTAL_SCROLL : WL_POINTER_AXIS_VERTICAL_SCROLL;

    wl_list_for_each(pointer, &wayland_state->pointer_clients, link) {
        if (wl_resource_get_client(pointer->resource) == client) {
            wl_pointer_send_axis(pointer->resource, time_milliseconds, axis, wl_fixed_from_double(delta_value));

            if (wl_resource_get_version(pointer->resource) >= 5) {
                wl_pointer_send_frame(pointer->resource);
            }
        }
    }
}

bool wayland_seat_initialize(void) {
    if (!wayland_seat_initialize_xkb()) {
        fprintf(stderr, "Warning: failed to initialize XKB keymap\n");
    }

    wayland_state->seat_global                = wl_global_create(wayland_state->display, &wl_seat_interface, 7, NULL, wayland_seat_bind);
    wayland_state->data_device_manager_global = wl_global_create(wayland_state->display, &wl_data_device_manager_interface, 3, NULL, wayland_data_device_manager_bind);

    return wayland_state->seat_global != NULL;
}

void wayland_seat_shutdown(void) {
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
