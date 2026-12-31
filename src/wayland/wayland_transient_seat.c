static void wayland_transient_seat_wl_seat_bind(struct wl_client *client, void *data, uint32_t version, uint32_t identifier) {
    wayland_seat_bind_for_transient_seat(client, (Wayland_Transient_Seat *)data, version, identifier);
}

void wayland_transient_seat_set_capabilities(Wayland_Transient_Seat *transient_seat, u32 capabilities) {
    if (transient_seat == NULL || transient_seat->removed) return;

    transient_seat->capabilities           = capabilities;
    transient_seat->ever_had_capabilities |= capabilities;

    Wayland_Seat_Client *seat_client = NULL;

    wl_list_for_each(seat_client, &transient_seat->seat_clients, link) {
        if (seat_client->resource != NULL) {
            wl_seat_send_capabilities(seat_client->resource, capabilities);
        }
    }
}

static void wayland_transient_seat_detach_clients(Wayland_Transient_Seat *transient_seat) {
    if (transient_seat == NULL) return;

    Wayland_Seat_Client *seat_client      = NULL;
    Wayland_Seat_Client *next_seat_client = NULL;

    wl_list_for_each_safe(seat_client, next_seat_client, &transient_seat->seat_clients, link) {
        seat_client->transient_seat = NULL;
        wl_list_remove(&seat_client->link);
        wl_list_init(&seat_client->link);
    }

    Wayland_Pointer_Client *pointer      = NULL;
    Wayland_Pointer_Client *next_pointer = NULL;

    wl_list_for_each_safe(pointer, next_pointer, &transient_seat->pointer_clients, link) {
        pointer->transient_seat = NULL;
        wl_list_remove(&pointer->link);
        wl_list_init(&pointer->link);
    }

    Wayland_Keyboard_Client *keyboard      = NULL;
    Wayland_Keyboard_Client *next_keyboard = NULL;

    wl_list_for_each_safe(keyboard, next_keyboard, &transient_seat->keyboard_clients, link) {
        keyboard->transient_seat = NULL;
        wl_list_remove(&keyboard->link);
        wl_list_init(&keyboard->link);
    }

    Wayland_Touch_Client *touch      = NULL;
    Wayland_Touch_Client *next_touch = NULL;

    wl_list_for_each_safe(touch, next_touch, &transient_seat->touch_clients, link) {
        touch->transient_seat = NULL;
        wl_list_remove(&touch->link);
        wl_list_init(&touch->link);
    }
}

static void wayland_transient_seat_finalize_destroy(Wayland_Transient_Seat *transient_seat) {
    if (transient_seat == NULL) return;

    if (transient_seat->destroy_timer_source != NULL) {
        wl_event_source_remove(transient_seat->destroy_timer_source);
        transient_seat->destroy_timer_source = NULL;
    }

    wayland_transient_seat_detach_clients(transient_seat);

    if (transient_seat->seat_global != NULL) {
        wl_global_destroy(transient_seat->seat_global);
        transient_seat->seat_global = NULL;
    }

    wl_list_remove(&transient_seat->link);
    memory_free(default_allocator, transient_seat);
}

static int wayland_transient_seat_destroy_timer_callback(void *user_data) {
    wayland_transient_seat_finalize_destroy((Wayland_Transient_Seat *)user_data);
    return 0;
}

static void wayland_transient_seat_remove_and_schedule_destroy(Wayland_Transient_Seat *transient_seat) {
    if (transient_seat == NULL || transient_seat->removed) return;

    transient_seat->removed = true;

    if (wayland_state != NULL && wayland_state->active_transient_seat_count > 0) {
        wayland_state->active_transient_seat_count -= 1;
    }

    wayland_transient_seat_detach_clients(transient_seat);

    if (transient_seat->seat_global != NULL) {
        wl_global_remove(transient_seat->seat_global);
    }

    if (wayland_state != NULL && wayland_state->event_loop != NULL) {
        transient_seat->destroy_timer_source = wl_event_loop_add_timer(wayland_state->event_loop,
                                                                       wayland_transient_seat_destroy_timer_callback,
                                                                       transient_seat);

        if (transient_seat->destroy_timer_source != NULL) {
            wl_event_source_timer_update(transient_seat->destroy_timer_source, TRANSIENT_SEAT_GLOBAL_DESTROY_DELAY_MILLISECONDS);
            return;
        }
    }

    wayland_transient_seat_finalize_destroy(transient_seat);
}

static void wayland_transient_seat_destroy_handler(struct wl_resource *resource) {
    Wayland_Transient_Seat *transient_seat = wl_resource_get_user_data(resource);

    if (transient_seat == NULL) return;

    transient_seat->resource = NULL;
    wayland_transient_seat_remove_and_schedule_destroy(transient_seat);
}

static void wayland_transient_seat_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static const struct ext_transient_seat_v1_interface wayland_transient_seat_implementation = {
    .destroy = wayland_transient_seat_destroy_request,
};

static void wayland_transient_seat_manager_create_request(struct wl_client *client, struct wl_resource *resource, uint32_t seat_identifier) {
    uint32_t bound_version            = wl_resource_get_version(resource);
    struct wl_resource *seat_resource = wl_resource_create(client, &ext_transient_seat_v1_interface, bound_version, seat_identifier);

    if (seat_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    if (wayland_security_context_client_is_sandboxed(client) ||
        wayland_state->active_transient_seat_count >= MAXIMUM_TRANSIENT_SEATS) {
        wl_resource_set_implementation(seat_resource, &wayland_transient_seat_implementation, NULL, NULL);
        ext_transient_seat_v1_send_denied(seat_resource);
        return;
    }

    Wayland_Transient_Seat *transient_seat = memory_allocate(default_allocator, sizeof(Wayland_Transient_Seat));
    wl_list_init(&transient_seat->seat_clients);
    wl_list_init(&transient_seat->pointer_clients);
    wl_list_init(&transient_seat->keyboard_clients);
    wl_list_init(&transient_seat->touch_clients);

    u64 counter = ++wayland_state->transient_seat_counter;
    snprintf(transient_seat->name, sizeof(transient_seat->name), "transient-seat-%llu", (unsigned long long)counter);

    transient_seat->seat_global = wl_global_create(wayland_state->display,
                                                   &wl_seat_interface,
                                                   wayland_seat_supported_version(),
                                                   transient_seat,
                                                   wayland_transient_seat_wl_seat_bind);

    uint32_t global_name = (transient_seat->seat_global != NULL) ? wl_global_get_name(transient_seat->seat_global, client) : 0;

    if (transient_seat->seat_global == NULL || global_name == 0) {
        if (transient_seat->seat_global != NULL) {
            wl_global_destroy(transient_seat->seat_global);
            transient_seat->seat_global = NULL;
        }

        memory_free(default_allocator, transient_seat);
        wl_resource_set_implementation(seat_resource, &wayland_transient_seat_implementation, NULL, NULL);
        ext_transient_seat_v1_send_denied(seat_resource);
        return;
    }

    transient_seat->resource = seat_resource;
    wl_list_insert(&wayland_state->transient_seats, &transient_seat->link);
    wayland_state->active_transient_seat_count += 1;

    wl_resource_set_implementation(seat_resource, &wayland_transient_seat_implementation, transient_seat, wayland_transient_seat_destroy_handler);
    ext_transient_seat_v1_send_ready(seat_resource, global_name);
}

static void wayland_transient_seat_manager_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static const struct ext_transient_seat_manager_v1_interface wayland_transient_seat_manager_implementation = {
    .create  = wayland_transient_seat_manager_create_request,
    .destroy = wayland_transient_seat_manager_destroy_request,
};

static void wayland_transient_seat_manager_bind(struct wl_client *client, void *data, uint32_t version, uint32_t identifier) {
    UNUSED(data);

    uint32_t bound_version       = MIN(version, 1U);
    struct wl_resource *resource = wl_resource_create(client, &ext_transient_seat_manager_v1_interface, bound_version, identifier);

    if (resource == NULL) {
        wl_client_post_no_memory(client);
        return;
    }

    wl_resource_set_implementation(resource, &wayland_transient_seat_manager_implementation, NULL, NULL);
}

bool wayland_transient_seat_initialize(void) {
    if (wayland_state->display == NULL) return false;

    wayland_state->transient_seat_manager_global = wl_global_create(wayland_state->display,
                                                                    &ext_transient_seat_manager_v1_interface,
                                                                    1,
                                                                    NULL,
                                                                    wayland_transient_seat_manager_bind);
    return wayland_state->transient_seat_manager_global != NULL;
}

void wayland_transient_seat_shutdown(void) {
    if (wayland_state == NULL) return;

    if (wayland_state->transient_seat_manager_global != NULL) {
        wl_global_destroy(wayland_state->transient_seat_manager_global);
        wayland_state->transient_seat_manager_global = NULL;
    }

    wayland_state->active_transient_seat_count = 0;

    Wayland_Transient_Seat *transient_seat = NULL;
    Wayland_Transient_Seat *next           = NULL;

    wl_list_for_each_safe(transient_seat, next, &wayland_state->transient_seats, link) {
        wayland_transient_seat_finalize_destroy(transient_seat);
    }
}
