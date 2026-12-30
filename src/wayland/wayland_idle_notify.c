static bool wayland_idle_notification_is_inhibited(const Wayland_Idle_Notification *notification) {
    return notification != NULL && !notification->ignore_inhibitors && wayland_state != NULL && wayland_state->idle_inhibited;
}

static void wayland_idle_notification_disarm(Wayland_Idle_Notification *notification) {
    if (notification == NULL) return;

    notification->has_deadline = false;

    if (notification->timer_source != NULL) {
        wl_event_source_timer_update(notification->timer_source, 0);
    }

    if (notification->zero_timeout_idle_source != NULL) {
        wl_event_source_remove(notification->zero_timeout_idle_source);
        notification->zero_timeout_idle_source = NULL;
    }
}

static void wayland_idle_notification_zero_timeout_callback(void *user_data) {
    Wayland_Idle_Notification *notification = user_data;

    if (notification == NULL) return;

    notification->zero_timeout_idle_source = NULL;

    if (notification->resource == NULL || notification->idled || wayland_idle_notification_is_inhibited(notification)) {
        return;
    }

    notification->idled = true;
    ext_idle_notification_v1_send_idled(notification->resource);
}

static void wayland_idle_notification_arm_timer(Wayland_Idle_Notification *notification, u64 now_milliseconds) {
    if (notification == NULL || notification->resource == NULL || notification->idled || wayland_idle_notification_is_inhibited(notification)) {
        return;
    }

    if (notification->timeout_milliseconds == 0) {
        notification->has_deadline = false;
        notification->idled        = true;
        ext_idle_notification_v1_send_idled(notification->resource);
        return;
    }

    if (notification->timer_source == NULL) return;

    if (!notification->has_deadline || now_milliseconds >= notification->deadline_milliseconds) {
        notification->has_deadline = false;
        wl_event_source_timer_update(notification->timer_source, 0);
        notification->idled = true;
        ext_idle_notification_v1_send_idled(notification->resource);
        return;
    }

    u64 remaining_milliseconds = notification->deadline_milliseconds - now_milliseconds;
    int delay_milliseconds     = (remaining_milliseconds > (u64)INT_MAX) ? INT_MAX : (int)remaining_milliseconds;

    if (delay_milliseconds < 1) {
        delay_milliseconds = 1;
    }

    wl_event_source_timer_update(notification->timer_source, delay_milliseconds);
}

static int wayland_idle_notification_timer_callback(void *user_data) {
    Wayland_Idle_Notification *notification = user_data;

    if (notification == NULL || notification->resource == NULL || !notification->has_deadline || notification->idled || wayland_idle_notification_is_inhibited(notification)) {
        return 0;
    }

    u64 now_milliseconds = platform_get_time_milliseconds();

    if (now_milliseconds < notification->deadline_milliseconds) {
        wayland_idle_notification_arm_timer(notification, now_milliseconds);
        return 0;
    }

    notification->has_deadline = false;
    notification->idled        = true;
    ext_idle_notification_v1_send_idled(notification->resource);

    return 0;
}

static void wayland_idle_notification_destroy_handler(struct wl_resource *resource) {
    Wayland_Idle_Notification *notification = wl_resource_get_user_data(resource);

    if (notification == NULL) return;

    if (notification->timer_source != NULL) {
        wl_event_source_remove(notification->timer_source);
        notification->timer_source = NULL;
    }

    if (notification->zero_timeout_idle_source != NULL) {
        wl_event_source_remove(notification->zero_timeout_idle_source);
        notification->zero_timeout_idle_source = NULL;
    }

    wl_list_remove(&notification->link);
    memory_free(default_allocator, notification);
}

static void wayland_idle_notification_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static const struct ext_idle_notification_v1_interface wayland_idle_notification_implementation = {
    .destroy = wayland_idle_notification_destroy_request,
};

static void wayland_idle_notifier_create_notification(struct wl_client *client, struct wl_resource *notifier_resource, uint32_t notification_identifier, uint32_t timeout_milliseconds, struct wl_resource *seat_resource, bool ignore_inhibitors) {
    if (wayland_state == NULL || wayland_state->event_loop == NULL || seat_resource == NULL || wl_resource_get_user_data(seat_resource) == NULL) {
        wl_resource_post_no_memory(notifier_resource);
        return;
    }

    uint32_t version                           = wl_resource_get_version(notifier_resource);
    struct wl_resource *notification_resource  = wl_resource_create(client, &ext_idle_notification_v1_interface, version, notification_identifier);

    if (notification_resource == NULL) {
        wl_resource_post_no_memory(notifier_resource);
        return;
    }

    Wayland_Idle_Notification *notification = memory_allocate(default_allocator, sizeof(Wayland_Idle_Notification));
    notification->resource                  = notification_resource;
    notification->timer_source              = NULL;
    notification->zero_timeout_idle_source  = NULL;
    notification->timeout_milliseconds      = timeout_milliseconds;
    notification->deadline_milliseconds     = 0;
    notification->has_deadline              = false;
    notification->idled                     = false;
    notification->ignore_inhibitors         = ignore_inhibitors;

    if (timeout_milliseconds > 0) {
        notification->timer_source = wl_event_loop_add_timer(wayland_state->event_loop, wayland_idle_notification_timer_callback, notification);

        if (notification->timer_source == NULL) {
            memory_free(default_allocator, notification);
            wl_resource_destroy(notification_resource);
            wl_resource_post_no_memory(notifier_resource);
            return;
        }
    }

    wl_list_insert(&wayland_state->idle_notifications, &notification->link);
    wl_resource_set_implementation(notification_resource, &wayland_idle_notification_implementation, notification, wayland_idle_notification_destroy_handler);

    if (!wayland_idle_notification_is_inhibited(notification)) {
        u64 now_milliseconds = platform_get_time_milliseconds();

        if (timeout_milliseconds == 0) {
            notification->idled = true;
            ext_idle_notification_v1_send_idled(notification->resource);
        } else {
            notification->deadline_milliseconds = now_milliseconds + (u64)timeout_milliseconds;
            notification->has_deadline          = true;
            wayland_idle_notification_arm_timer(notification, now_milliseconds);
        }
    }
}

static void wayland_idle_notifier_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_idle_notifier_get_idle_notification_request(struct wl_client *client, struct wl_resource *resource, uint32_t notification_identifier, uint32_t timeout_milliseconds, struct wl_resource *seat_resource) {
    wayland_idle_notifier_create_notification(client, resource, notification_identifier, timeout_milliseconds, seat_resource, false);
}

static void wayland_idle_notifier_get_input_idle_notification_request(struct wl_client *client, struct wl_resource *resource, uint32_t notification_identifier, uint32_t timeout_milliseconds, struct wl_resource *seat_resource) {
    wayland_idle_notifier_create_notification(client, resource, notification_identifier, timeout_milliseconds, seat_resource, true);
}

static const struct ext_idle_notifier_v1_interface wayland_idle_notifier_implementation = {
    .destroy                     = wayland_idle_notifier_destroy_request,
    .get_idle_notification       = wayland_idle_notifier_get_idle_notification_request,
    .get_input_idle_notification = wayland_idle_notifier_get_input_idle_notification_request,
};

static void wayland_idle_notifier_bind(struct wl_client *client, void *data, uint32_t version, uint32_t identifier) {
    UNUSED(data);

    uint32_t bound_version       = MIN(version, 2U);
    struct wl_resource *resource = wl_resource_create(client, &ext_idle_notifier_v1_interface, bound_version, identifier);

    if (resource == NULL) {
        wl_client_post_no_memory(client);
        return;
    }

    wl_resource_set_implementation(resource, &wayland_idle_notifier_implementation, NULL, NULL);
}

void wayland_idle_notify_activity(void) {
    if (wayland_state == NULL || !wayland_state->initialized) return;

    if (wl_list_empty(&wayland_state->idle_notifications)) return;

    u64 now_milliseconds                    = platform_get_time_milliseconds();
    Wayland_Idle_Notification *notification = NULL;

    wl_list_for_each(notification, &wayland_state->idle_notifications, link) {
        if (wayland_idle_notification_is_inhibited(notification)) continue;

        if (notification->idled) {
            notification->idled = false;
            ext_idle_notification_v1_send_resumed(notification->resource);
        }

        if (notification->timeout_milliseconds == 0) {
            if (notification->zero_timeout_idle_source == NULL && wayland_state->event_loop != NULL) {
                notification->zero_timeout_idle_source = wl_event_loop_add_idle(wayland_state->event_loop, wayland_idle_notification_zero_timeout_callback, notification);
            }
        } else {
            notification->deadline_milliseconds = now_milliseconds + (u64)notification->timeout_milliseconds;
            notification->has_deadline          = true;
            wayland_idle_notification_arm_timer(notification, now_milliseconds);
        }
    }
}

void wayland_idle_notify_set_inhibited(bool inhibited) {
    if (wayland_state == NULL || wayland_state->idle_inhibited == inhibited) return;

    wayland_state->idle_inhibited = inhibited;

    u64 now_milliseconds                    = platform_get_time_milliseconds();
    Wayland_Idle_Notification *notification = NULL;

    wl_list_for_each(notification, &wayland_state->idle_notifications, link) {
        if (notification->ignore_inhibitors) continue;

        if (inhibited) {
            wayland_idle_notification_disarm(notification);

            if (notification->idled) {
                notification->idled = false;
                ext_idle_notification_v1_send_resumed(notification->resource);
            }
        } else if (!notification->idled) {
            if (notification->timeout_milliseconds == 0) {
                notification->idled = true;
                ext_idle_notification_v1_send_idled(notification->resource);
            } else {
                notification->deadline_milliseconds = now_milliseconds + (u64)notification->timeout_milliseconds;
                notification->has_deadline          = true;
                wayland_idle_notification_arm_timer(notification, now_milliseconds);
            }
        }
    }
}

bool wayland_idle_notify_is_inhibited(void) {
    return wayland_state != NULL && wayland_state->idle_inhibited;
}

bool wayland_idle_notify_initialize(void) {
    if (wayland_state->display == NULL) return false;

    wayland_state->idle_notifier_global = wl_global_create(wayland_state->display, &ext_idle_notifier_v1_interface, 2, NULL, wayland_idle_notifier_bind);
    return wayland_state->idle_notifier_global != NULL;
}

void wayland_idle_notify_shutdown(void) {
    if (wayland_state == NULL) return;

    Wayland_Idle_Notification *notification = NULL;

    wl_list_for_each(notification, &wayland_state->idle_notifications, link) {
        notification->has_deadline = false;

        if (notification->timer_source != NULL) {
            wl_event_source_remove(notification->timer_source);
            notification->timer_source = NULL;
        }

        if (notification->zero_timeout_idle_source != NULL) {
            wl_event_source_remove(notification->zero_timeout_idle_source);
            notification->zero_timeout_idle_source = NULL;
        }
    }

    if (wayland_state->idle_notifier_global != NULL) {
        wl_global_destroy(wayland_state->idle_notifier_global);
        wayland_state->idle_notifier_global = NULL;
    }

    wayland_state->idle_inhibited = false;
}
