void wayland_seat_set_keyboard_focus(Wayland_Surface *surface);
void wayland_seat_update_pointer_focus(Wayland_Surface *surface, float64 surface_x, float64 surface_y);
void wayland_seat_clear_surface_touch_focus(Wayland_Surface *surface);
void wayland_seat_cancel_drag(void);
void wayland_seat_send_touch_cancel(void);
void wayland_tablet_clear_surface_focus(Wayland_Surface *surface);
void wayland_tablet_clear_all_tool_focus(void);
void wayland_xdg_dismiss_popups(void);
void wayland_output_send_surface_leave(Wayland_Surface *surface, Output *output);
void input_cancel_interactive_grab(void);
void scene_emit_surface_tree(Scene_Command_Buffer *buffer, Wayland_Surface *surface, float32 origin_x, float32 origin_y, float32 opacity);

bool wayland_session_lock_is_locked(void) {
    return wayland_state != NULL && wayland_state->session_locked;
}

bool session_is_locked(void) {
    return lock_screen_is_locked() || wayland_session_lock_is_locked();
}

bool wayland_session_lock_is_lock_client(struct wl_client *client) {
    if (wayland_state == NULL || client == NULL) return false;
    if (!wayland_state->session_locked || wayland_state->active_session_lock == NULL) return false;
    if (wayland_state->active_session_lock->finished) return false;

    return wayland_state->active_session_lock->client == client;
}

Wayland_Surface *wayland_session_lock_get_root_surface(Wayland_Surface *surface) {
    Wayland_Surface *current = surface;
    int depth                = 0;

    while (current != NULL && current->subsurface_data != NULL && depth < 64) {
        current = current->subsurface_data->parent;
        depth += 1;
    }

    if (current != NULL && current->role == WAYLAND_SURFACE_ROLE_SESSION_LOCK && current->role_object != NULL) {
        return current;
    }

    return NULL;
}

bool wayland_session_lock_surface_belongs_to_active_lock(const Wayland_Surface *surface) {
    if (wayland_state == NULL || !wayland_state->session_locked || wayland_state->active_session_lock == NULL) {
        return false;
    }

    if (surface == NULL || wayland_state->active_session_lock->finished) {
        return false;
    }

    const Wayland_Surface *current = surface;
    int depth                      = 0;

    while (current != NULL && current->subsurface_data != NULL && depth < 64) {
        current = current->subsurface_data->parent;
        depth += 1;
    }

    if (current == NULL || current->role != WAYLAND_SURFACE_ROLE_SESSION_LOCK || current->role_object == NULL) {
        return false;
    }

    const Wayland_Session_Lock_Surface *lock_surface = (const Wayland_Session_Lock_Surface *)current->role_object;

    if (lock_surface->inert || lock_surface->session_lock != wayland_state->active_session_lock) {
        return false;
    }

    return !lock_surface->session_lock->finished;
}

Output *wayland_session_lock_surface_get_output(const Wayland_Surface *surface) {
    if (surface == NULL || surface->role != WAYLAND_SURFACE_ROLE_SESSION_LOCK || surface->role_object == NULL) {
        return NULL;
    }

    const Wayland_Session_Lock_Surface *lock_surface = (const Wayland_Session_Lock_Surface *)surface->role_object;
    return lock_surface->output;
}

Wayland_Surface *wayland_session_lock_get_mapped_surface_for_output(Output *output) {
    if (wayland_state == NULL || output == NULL || !wayland_state->session_locked) return NULL;

    Wayland_Session_Lock *session_lock = wayland_state->active_session_lock;

    if (session_lock == NULL || session_lock->finished) return NULL;

    Wayland_Session_Lock_Surface *lock_surface = NULL;

    wl_list_for_each(lock_surface, &session_lock->surfaces, link) {
        if (!lock_surface->inert && lock_surface->mapped && lock_surface->output == output &&
            lock_surface->surface != NULL && lock_surface->surface->mapped) {
            return lock_surface->surface;
        }
    }

    return NULL;
}

static void wayland_session_lock_clear_surface_tree_focus(Wayland_Surface *surface, int depth) {
    if (surface == NULL || depth > 32) return;

    if (wayland_state->keyboard_focus == surface) {
        wayland_seat_set_keyboard_focus(NULL);
    }

    if (wayland_state->pointer_focus == surface) {
        wayland_seat_update_pointer_focus(NULL, 0.0, 0.0);
    }

    wayland_seat_clear_surface_touch_focus(surface);
    wayland_tablet_clear_surface_focus(surface);

    Wayland_Subsurface *subsurface = NULL;

    wl_list_for_each(subsurface, &surface->subsurfaces_below, link) {
        wayland_session_lock_clear_surface_tree_focus(subsurface->surface, depth + 1);
    }

    wl_list_for_each(subsurface, &surface->subsurfaces_above, link) {
        wayland_session_lock_clear_surface_tree_focus(subsurface->surface, depth + 1);
    }
}

void wayland_session_lock_ensure_keyboard_focus(void) {
    if (!wayland_session_lock_is_locked()) return;

    Wayland_Session_Lock *session_lock = wayland_state->active_session_lock;

    if (session_lock == NULL || session_lock->finished) {
        wayland_seat_set_keyboard_focus(NULL);
        return;
    }

    if (wayland_state->keyboard_focus != NULL && wayland_session_lock_surface_belongs_to_active_lock(wayland_state->keyboard_focus)) {
        return;
    }

    Output *primary_output          = backend_get_primary_output();
    Wayland_Surface *chosen_surface = wayland_session_lock_get_mapped_surface_for_output(primary_output);

    if (chosen_surface == NULL) {
        Wayland_Session_Lock_Surface *lock_surface = NULL;

        wl_list_for_each(lock_surface, &session_lock->surfaces, link) {
            if (!lock_surface->inert && lock_surface->mapped && lock_surface->surface != NULL && lock_surface->surface->mapped) {
                chosen_surface = lock_surface->surface;
                break;
            }
        }
    }

    wayland_seat_set_keyboard_focus(chosen_surface);
}

static void wayland_session_lock_detach_surfaces(Wayland_Session_Lock *session_lock) {
    if (session_lock == NULL) return;

    Wayland_Session_Lock_Surface *lock_surface           = NULL;
    Wayland_Session_Lock_Surface *temporary_lock_surface = NULL;

    wl_list_for_each_safe(lock_surface, temporary_lock_surface, &session_lock->surfaces, link) {
        wl_list_remove(&lock_surface->link);
        wl_list_init(&lock_surface->link);

        lock_surface->session_lock = NULL;
        lock_surface->output       = NULL;
        lock_surface->mapped       = false;
        lock_surface->inert        = true;

        if (lock_surface->surface != NULL) {
            wayland_session_lock_clear_surface_tree_focus(lock_surface->surface, 0);

            if (lock_surface->surface->entered_output != NULL) {
                wayland_output_send_surface_leave(lock_surface->surface, lock_surface->surface->entered_output);
                lock_surface->surface->entered_output = NULL;
            }
        }
    }
}

static void wayland_session_lock_restore_normal_session(void) {
    wayland_state->session_locked         = false;
    wayland_state->session_lock_abandoned = false;
    wayland_state->active_session_lock    = NULL;
    wayland_state->cursor_surface         = NULL;
    wayland_state->has_cursor_shape       = false;
    wayland_state->cursor_shape           = 0;

    wayland_seat_update_pointer_focus(NULL, 0.0, 0.0);
    wayland_tablet_clear_all_tool_focus();
    wayland_image_copy_capture_mark_all_dirty();

    Managed_Window *focused = window_get_focused();

    if (focused != NULL && focused->mapped && focused->workspace_index == window_state->active_workspace_index && focused->surface != NULL) {
        wayland_seat_set_keyboard_focus(focused->surface);
    } else {
        wayland_seat_set_keyboard_focus(NULL);
    }

    window_reconfigure_all_mapped();
    backend_schedule_all_outputs();
}

static void wayland_session_lock_maybe_send_locked(void) {
    if (wayland_state == NULL || !wayland_state->session_locked || wayland_state->active_session_lock == NULL) {
        return;
    }

    Wayland_Session_Lock *session_lock = wayland_state->active_session_lock;

    if (session_lock->locked || session_lock->finished || session_lock->resource == NULL) {
        return;
    }

    if (active_backend != NULL && active_backend->schedule_output_frame != NULL) {
        for (int i = 0; i < backend_state->outputs.count; i++) {
            Output *output = backend_state->outputs.data[i];

            if (output != NULL && output->enabled && !output->session_lock_frame_presented) {
                return;
            }
        }
    }

    session_lock->locked = true;
    ext_session_lock_v1_send_locked(session_lock->resource);
}

void wayland_session_lock_notify_output_presented(Output *output) {
    if (output == NULL || !wayland_session_lock_is_locked()) return;

    if (output->session_lock_frame_rendered) {
        output->session_lock_frame_presented = true;
        wayland_session_lock_maybe_send_locked();
    }
}

static void wayland_session_lock_surface_record_configure(Wayland_Session_Lock_Surface *lock_surface, u32 serial, u32 width, u32 height) {
    if (lock_surface->sent_configure_count >= MAXIMUM_PENDING_SESSION_LOCK_CONFIGURES) {
        for (int i = 1; i < MAXIMUM_PENDING_SESSION_LOCK_CONFIGURES; i++) {
            lock_surface->sent_configures[i - 1] = lock_surface->sent_configures[i];
        }

        lock_surface->sent_configure_count = MAXIMUM_PENDING_SESSION_LOCK_CONFIGURES - 1;
    }

    lock_surface->sent_configures[lock_surface->sent_configure_count++] = (Wayland_Session_Lock_Configure_Entry) {
        .serial = serial,
        .width  = width,
        .height = height,
    };
}

static void wayland_session_lock_surface_send_configure(Wayland_Session_Lock_Surface *lock_surface) {
    if (lock_surface == NULL || lock_surface->inert || lock_surface->resource == NULL || lock_surface->output == NULL) {
        return;
    }

    u32 serial = wayland_next_serial();
    u32 width  = (u32)MAX(1, lock_surface->output->width);
    u32 height = (u32)MAX(1, lock_surface->output->height);

    wayland_session_lock_surface_record_configure(lock_surface, serial, width, height);
    lock_surface->configure_sent = true;
    ext_session_lock_surface_v1_send_configure(lock_surface->resource, serial, width, height);
}

static void wayland_session_lock_surface_destroy_handler(struct wl_resource *resource) {
    Wayland_Session_Lock_Surface *lock_surface = wl_resource_get_user_data(resource);

    if (lock_surface == NULL) return;

    wl_list_remove(&lock_surface->link);

    Wayland_Surface *surface = lock_surface->surface;

    if (surface != NULL) {
        wayland_session_lock_clear_surface_tree_focus(surface, 0);

        if (surface->entered_output != NULL) {
            wayland_output_send_surface_leave(surface, surface->entered_output);
            surface->entered_output = NULL;
        }

        if (surface->role == WAYLAND_SURFACE_ROLE_SESSION_LOCK && surface->role_object == lock_surface) {
            surface->role        = WAYLAND_SURFACE_ROLE_NONE;
            surface->role_object = NULL;
        }

        lock_surface->surface = NULL;
    }

    lock_surface->mapped = false;
    lock_surface->inert  = true;

    memory_free(default_allocator, lock_surface);

    if (wayland_session_lock_is_locked()) {
        wayland_session_lock_ensure_keyboard_focus();
    }

    backend_schedule_all_outputs();
}

static void wayland_session_lock_surface_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_session_lock_surface_ack_configure_request(struct wl_client *client, struct wl_resource *resource, uint32_t serial) {
    UNUSED(client);

    Wayland_Session_Lock_Surface *lock_surface = wl_resource_get_user_data(resource);

    if (lock_surface == NULL) return;

    int found_index = -1;

    for (int i = 0; i < lock_surface->sent_configure_count; i++) {
        if (lock_surface->sent_configures[i].serial == serial) {
            found_index = i;
            break;
        }
    }

    if (found_index < 0) {
        wl_resource_post_error(resource, EXT_SESSION_LOCK_SURFACE_V1_ERROR_INVALID_SERIAL, "invalid or already acknowledged configure serial");
        return;
    }

    Wayland_Session_Lock_Configure_Entry matched = lock_surface->sent_configures[found_index];
    int remaining                                = lock_surface->sent_configure_count - (found_index + 1);

    for (int i = 0; i < remaining; i++) {
        lock_surface->sent_configures[i] = lock_surface->sent_configures[found_index + 1 + i];
    }

    lock_surface->sent_configure_count               = remaining;
    lock_surface->has_acknowledged_configure         = true;
    lock_surface->acknowledged_width                 = matched.width;
    lock_surface->acknowledged_height                = matched.height;
    lock_surface->last_acknowledged_configure_serial = serial;
}

static const struct ext_session_lock_surface_v1_interface wayland_session_lock_surface_implementation = {
    .destroy       = wayland_session_lock_surface_destroy_request,
    .ack_configure = wayland_session_lock_surface_ack_configure_request,
};

bool wayland_session_lock_surface_validate_commit_pre(Wayland_Surface *surface, const Wayland_Surface_State *state) {
    if (surface == NULL || surface->role != WAYLAND_SURFACE_ROLE_SESSION_LOCK || surface->role_object == NULL) {
        return true;
    }

    Wayland_Session_Lock_Surface *lock_surface = (Wayland_Session_Lock_Surface *)surface->role_object;

    if (lock_surface->inert || !lock_surface->configure_sent) {
        return true;
    }

    if (!lock_surface->has_acknowledged_configure) {
        wl_resource_post_error(lock_surface->resource, EXT_SESSION_LOCK_SURFACE_V1_ERROR_COMMIT_BEFORE_FIRST_ACK, "surface committed before first ack_configure");
        return false;
    }

    bool committing_null_buffer = (state->has_new_buffer && state->buffer_resource == NULL) ||
                                  (!state->has_new_buffer && !surface->mapped);

    if (committing_null_buffer) {
        wl_resource_post_error(lock_surface->resource, EXT_SESSION_LOCK_SURFACE_V1_ERROR_NULL_BUFFER, "session lock surface committed with null buffer");
        return false;
    }

    return true;
}

bool wayland_session_lock_surface_validate_commit_post(Wayland_Surface *surface) {
    if (surface == NULL || surface->role != WAYLAND_SURFACE_ROLE_SESSION_LOCK || surface->role_object == NULL) {
        return true;
    }

    Wayland_Session_Lock_Surface *lock_surface = (Wayland_Session_Lock_Surface *)surface->role_object;

    if (lock_surface->inert || !lock_surface->configure_sent) {
        return true;
    }

    if (!surface->mapped) {
        wl_resource_post_error(lock_surface->resource, EXT_SESSION_LOCK_SURFACE_V1_ERROR_NULL_BUFFER, "session lock surface has null buffer");
        return false;
    }

    if ((u32)surface->width != lock_surface->acknowledged_width || (u32)surface->height != lock_surface->acknowledged_height) {
        wl_resource_post_error(lock_surface->resource, EXT_SESSION_LOCK_SURFACE_V1_ERROR_DIMENSIONS_MISMATCH, "session lock surface dimensions do not match acknowledged configure");
        return false;
    }

    return true;
}

void wayland_session_lock_surface_handle_commit(Wayland_Surface *surface) {
    if (surface == NULL || surface->role != WAYLAND_SURFACE_ROLE_SESSION_LOCK || surface->role_object == NULL) {
        return;
    }

    Wayland_Session_Lock_Surface *lock_surface = (Wayland_Session_Lock_Surface *)surface->role_object;

    if (lock_surface->inert || lock_surface->session_lock == NULL ||
        lock_surface->session_lock != wayland_state->active_session_lock ||
        lock_surface->session_lock->finished) {
        lock_surface->mapped = false;
        return;
    }

    lock_surface->mapped = surface->mapped;

    if (lock_surface->mapped) {
        wayland_session_lock_ensure_keyboard_focus();
    }
}

void wayland_session_lock_handle_surface_destroy(Wayland_Surface *surface) {
    if (surface == NULL || surface->role != WAYLAND_SURFACE_ROLE_SESSION_LOCK || surface->role_object == NULL) {
        return;
    }

    Wayland_Session_Lock_Surface *lock_surface = (Wayland_Session_Lock_Surface *)surface->role_object;
    lock_surface->surface                      = NULL;
    lock_surface->mapped                       = false;
    surface->role_object                       = NULL;

    if (wayland_session_lock_is_locked()) {
        wayland_session_lock_ensure_keyboard_focus();
    }

    backend_schedule_all_outputs();
}

static void wayland_session_lock_destroy_handler(struct wl_resource *resource) {
    Wayland_Session_Lock *session_lock = wl_resource_get_user_data(resource);

    if (session_lock == NULL) return;

    wl_list_remove(&session_lock->link);
    wayland_session_lock_detach_surfaces(session_lock);

    if (wayland_state->active_session_lock == session_lock) {
        if (session_lock->unlocked) {
            wayland_session_lock_restore_normal_session();
        } else {
            wayland_state->session_locked         = true;
            wayland_state->session_lock_abandoned = true;
            wayland_state->active_session_lock    = NULL;
            wayland_state->cursor_surface         = NULL;
            wayland_state->has_cursor_shape       = false;
            wayland_state->cursor_shape           = 0;

            wayland_seat_set_keyboard_focus(NULL);
            wayland_seat_update_pointer_focus(NULL, 0.0, 0.0);
            wayland_seat_send_touch_cancel();
            wayland_tablet_clear_all_tool_focus();
            wayland_image_copy_capture_mark_all_dirty();
            backend_schedule_all_outputs();
        }
    }

    memory_free(default_allocator, session_lock);
}

static void wayland_session_lock_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);

    Wayland_Session_Lock *session_lock = wl_resource_get_user_data(resource);

    if (session_lock == NULL) {
        wl_resource_destroy(resource);
        return;
    }

    if (session_lock->locked && !session_lock->finished) {
        wl_resource_post_error(resource, EXT_SESSION_LOCK_V1_ERROR_INVALID_DESTROY, "cannot destroy session lock while locked");
        return;
    }

    if (!session_lock->finished && !session_lock->locked && wayland_state->active_session_lock == session_lock) {
        session_lock->unlocked = !session_lock->took_over_abandoned_lock;
    }

    wl_resource_destroy(resource);
}

static void wayland_session_lock_get_lock_surface_request(struct wl_client *client, struct wl_resource *resource, uint32_t surface_identifier, struct wl_resource *surface_resource, struct wl_resource *output_resource) {
    Wayland_Session_Lock *session_lock = wl_resource_get_user_data(resource);

    if (session_lock == NULL || surface_resource == NULL || output_resource == NULL) return;

    Wayland_Surface *surface             = wl_resource_get_user_data(surface_resource);
    Wayland_Output_Client *output_client = wl_resource_get_user_data(output_resource);
    Output *output                       = (output_client != NULL) ? output_client->output : NULL;

    if (surface == NULL) return;

    if (surface->role != WAYLAND_SURFACE_ROLE_NONE || surface->xdg_surface != NULL) {
        wl_resource_post_error(resource, EXT_SESSION_LOCK_V1_ERROR_ROLE, "surface already has a role");
        return;
    }

    if (surface->mapped || surface->texture.valid || surface->has_single_pixel_color ||
        surface->current_buffer_resource != NULL || surface->pending.buffer_resource != NULL) {
        wl_resource_post_error(resource, EXT_SESSION_LOCK_V1_ERROR_ALREADY_CONSTRUCTED, "surface already has a buffer attached or committed");
        return;
    }

    if (!session_lock->finished && output != NULL) {
        Wayland_Session_Lock_Surface *existing = NULL;

        wl_list_for_each(existing, &session_lock->surfaces, link) {
            if (!existing->inert && existing->output == output) {
                wl_resource_post_error(resource, EXT_SESSION_LOCK_V1_ERROR_DUPLICATE_OUTPUT, "output already has a session lock surface");
                return;
            }
        }
    }

    struct wl_resource *lock_surface_resource = wl_resource_create(client, &ext_session_lock_surface_v1_interface, 1, surface_identifier);

    if (lock_surface_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Session_Lock_Surface *lock_surface = memory_allocate(default_allocator, sizeof(Wayland_Session_Lock_Surface));
    lock_surface->resource                     = lock_surface_resource;
    lock_surface->session_lock                 = session_lock;
    lock_surface->surface                      = surface;

    surface->role        = WAYLAND_SURFACE_ROLE_SESSION_LOCK;
    surface->role_object = lock_surface;

    wl_list_init(&lock_surface->link);
    wl_resource_set_implementation(lock_surface_resource, &wayland_session_lock_surface_implementation, lock_surface, wayland_session_lock_surface_destroy_handler);

    if (session_lock->finished || output == NULL) {
        lock_surface->inert = true;
        return;
    }

    lock_surface->output = output;
    wl_list_insert(&session_lock->surfaces, &lock_surface->link);
    wayland_session_lock_surface_send_configure(lock_surface);
}

static void wayland_session_lock_unlock_and_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);

    Wayland_Session_Lock *session_lock = wl_resource_get_user_data(resource);

    if (session_lock == NULL) {
        wl_resource_destroy(resource);
        return;
    }

    if (!session_lock->locked) {
        wl_resource_post_error(resource, EXT_SESSION_LOCK_V1_ERROR_INVALID_UNLOCK, "cannot unlock before locked event was sent");
        return;
    }

    session_lock->unlocked = true;
    wl_resource_destroy(resource);
}

static const struct ext_session_lock_v1_interface wayland_session_lock_implementation = {
    .destroy            = wayland_session_lock_destroy_request,
    .get_lock_surface   = wayland_session_lock_get_lock_surface_request,
    .unlock_and_destroy = wayland_session_lock_unlock_and_destroy_request,
};

static void wayland_session_lock_manager_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_session_lock_manager_lock_request(struct wl_client *client, struct wl_resource *resource, uint32_t lock_identifier) {
    struct wl_resource *lock_resource = wl_resource_create(client, &ext_session_lock_v1_interface, 1, lock_identifier);

    if (lock_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Session_Lock *session_lock = memory_allocate(default_allocator, sizeof(Wayland_Session_Lock));
    session_lock->resource             = lock_resource;
    session_lock->client               = client;

    wl_list_init(&session_lock->surfaces);
    wl_list_insert(&wayland_state->session_locks, &session_lock->link);
    wl_resource_set_implementation(lock_resource, &wayland_session_lock_implementation, session_lock, wayland_session_lock_destroy_handler);

    if (lock_screen_is_locked() || wayland_state->active_session_lock != NULL) {
        session_lock->finished = true;
        ext_session_lock_v1_send_finished(lock_resource);
        return;
    }

    bool was_abandoned = wayland_state->session_locked && wayland_state->session_lock_abandoned;

    if (!was_abandoned) {
        launcher_close();
        input_cancel_interactive_grab();
        wayland_seat_cancel_drag();
        wayland_xdg_dismiss_popups();
        wayland_seat_send_touch_cancel();
    }

    session_lock->took_over_abandoned_lock = was_abandoned;
    wayland_state->active_session_lock     = session_lock;
    wayland_state->session_locked          = true;
    wayland_state->session_lock_abandoned  = false;
    wayland_state->cursor_surface          = NULL;
    wayland_state->has_cursor_shape        = false;
    wayland_state->cursor_shape            = 0;

    wayland_seat_set_keyboard_focus(NULL);
    wayland_seat_update_pointer_focus(NULL, 0.0, 0.0);
    wayland_tablet_clear_all_tool_focus();
    window_reconfigure_all_mapped();
    wayland_image_copy_capture_mark_all_dirty();

    for (int i = 0; i < backend_state->outputs.count; i++) {
        Output *output = backend_state->outputs.data[i];

        if (output == NULL) continue;

        if (was_abandoned) {
            output->session_lock_frame_rendered  = true;
            output->session_lock_frame_presented = true;
        } else {
            output->session_lock_frame_rendered  = false;
            output->session_lock_frame_presented = false;
        }
    }

    backend_schedule_all_outputs();
    wayland_session_lock_maybe_send_locked();
}

static const struct ext_session_lock_manager_v1_interface wayland_session_lock_manager_implementation = {
    .destroy = wayland_session_lock_manager_destroy_request,
    .lock    = wayland_session_lock_manager_lock_request,
};

static void wayland_session_lock_manager_bind(struct wl_client *client, void *data, uint32_t version, uint32_t identifier) {
    UNUSED(data);

    uint32_t bound_version       = MIN(version, 1U);
    struct wl_resource *resource = wl_resource_create(client, &ext_session_lock_manager_v1_interface, bound_version, identifier);

    if (resource == NULL) {
        wl_client_post_no_memory(client);
        return;
    }

    wl_resource_set_implementation(resource, &wayland_session_lock_manager_implementation, NULL, NULL);
}

void wayland_session_lock_handle_output_resized(Output *output) {
    if (wayland_state == NULL || output == NULL || wayland_state->active_session_lock == NULL) {
        return;
    }

    Wayland_Session_Lock *session_lock = wayland_state->active_session_lock;

    if (session_lock->finished) return;

    Wayland_Session_Lock_Surface *lock_surface = NULL;

    wl_list_for_each(lock_surface, &session_lock->surfaces, link) {
        if (!lock_surface->inert && lock_surface->output == output) {
            wayland_session_lock_surface_send_configure(lock_surface);
        }
    }
}

void wayland_session_lock_handle_output_removed(Output *output) {
    if (wayland_state == NULL || output == NULL) return;

    Wayland_Session_Lock *session_lock = NULL;

    wl_list_for_each(session_lock, &wayland_state->session_locks, link) {
        Wayland_Session_Lock_Surface *lock_surface = NULL;

        wl_list_for_each(lock_surface, &session_lock->surfaces, link) {
            if (lock_surface->output == output) {
                lock_surface->output = NULL;
                lock_surface->mapped = false;
                lock_surface->inert  = true;

                if (lock_surface->surface != NULL) {
                    wayland_session_lock_clear_surface_tree_focus(lock_surface->surface, 0);
                }
            }
        }
    }

    if (wayland_session_lock_is_locked()) {
        wayland_session_lock_ensure_keyboard_focus();
        wayland_session_lock_maybe_send_locked();
    }
}

void wayland_session_lock_emit_to_scene(Output *output, Scene_Command_Buffer *output_buffer) {
    if (output == NULL || output_buffer == NULL) return;

    Color_Rgba backdrop_color = wayland_state->session_lock_abandoned
        ? color_rgba_from_hex_u32(0x330A0EFF)
        : color_rgba_from_hex_u32(0x000000FF);

    scene_push_command(output_buffer, (Scene_Command) {
        .kind      = SCENE_COMMAND_SOLID_RECTANGLE,
        .rectangle = {
            .x      = 0.0f,
            .y      = 0.0f,
            .width  = (float32)output->width,
            .height = (float32)output->height,
        },
        .color   = backdrop_color,
        .opacity = 1.0f,
    });

    Wayland_Surface *lock_surface = wayland_session_lock_get_mapped_surface_for_output(output);

    if (lock_surface != NULL) {
        scene_emit_surface_tree(output_buffer, lock_surface, 0.0f, 0.0f, 1.0f);
    }
}

bool wayland_session_lock_initialize(void) {
    if (wayland_state->display == NULL) return false;

    wayland_state->session_lock_manager_global = wl_global_create(wayland_state->display, &ext_session_lock_manager_v1_interface, 1, NULL, wayland_session_lock_manager_bind);
    return wayland_state->session_lock_manager_global != NULL;
}

void wayland_session_lock_shutdown(void) {
    if (wayland_state->session_lock_manager_global != NULL) {
        wl_global_destroy(wayland_state->session_lock_manager_global);
        wayland_state->session_lock_manager_global = NULL;
    }

    wayland_state->active_session_lock    = NULL;
    wayland_state->session_locked         = false;
    wayland_state->session_lock_abandoned = false;
}
