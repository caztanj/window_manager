static void wayland_foreign_toplevel_generate_identifier(Managed_Window *window) {
    if (window == NULL) return;

    u64 counter = ++wayland_state->foreign_toplevel_identifier_counter;
    u64 salt    = platform_get_time_nanoseconds();

    snprintf(window->foreign_identifier, sizeof(window->foreign_identifier),
             "%016llx%016llx", (unsigned long long)salt, (unsigned long long)counter);
}

static void wayland_foreign_toplevel_handle_destroy_handler(struct wl_resource *resource) {
    Wayland_Foreign_Toplevel_Handle *handle = wl_resource_get_user_data(resource);

    if (handle == NULL) return;

    wl_list_remove(&handle->link);
    memory_free(default_allocator, handle);
}

static void wayland_foreign_toplevel_handle_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static const struct ext_foreign_toplevel_handle_v1_interface wayland_foreign_toplevel_handle_implementation = {
    .destroy = wayland_foreign_toplevel_handle_destroy_request,
};

Wayland_Foreign_Toplevel_Handle *wayland_foreign_toplevel_handle_from_resource(struct wl_resource *resource) {
    if (resource == NULL) return NULL;

    if (!wl_resource_instance_of(resource, &ext_foreign_toplevel_handle_v1_interface, &wayland_foreign_toplevel_handle_implementation)) {
        return NULL;
    }

    return wl_resource_get_user_data(resource);
}

static void wayland_foreign_toplevel_send_handle_for_window(Wayland_Foreign_Toplevel_List *list, Managed_Window *window) {
    if (list == NULL || list->stopped || list->resource == NULL || window == NULL || !window->mapped) {
        return;
    }

    if (window->foreign_identifier[0] == '\0') {
        wayland_foreign_toplevel_generate_identifier(window);
    }

    struct wl_client *client           = wl_resource_get_client(list->resource);
    uint32_t version                   = wl_resource_get_version(list->resource);
    struct wl_resource *handle_resource = wl_resource_create(client, &ext_foreign_toplevel_handle_v1_interface, version, 0);

    if (handle_resource == NULL) {
        wl_resource_post_no_memory(list->resource);
        return;
    }

    Wayland_Foreign_Toplevel_Handle *handle = memory_allocate(default_allocator, sizeof(Wayland_Foreign_Toplevel_Handle));
    handle->resource                        = handle_resource;
    handle->list                            = list;
    handle->window                          = window;
    handle->closed                          = false;

    wl_list_insert(&wayland_state->foreign_toplevel_handles, &handle->link);
    wl_resource_set_implementation(handle_resource, &wayland_foreign_toplevel_handle_implementation, handle, wayland_foreign_toplevel_handle_destroy_handler);

    ext_foreign_toplevel_list_v1_send_toplevel(list->resource, handle_resource);
    ext_foreign_toplevel_handle_v1_send_identifier(handle_resource, window->foreign_identifier);

    const char *title = window_get_title(window);

    if (title != NULL) {
        ext_foreign_toplevel_handle_v1_send_title(handle_resource, title);
    }

    const char *application_id = window_get_application_id(window);

    if (application_id != NULL) {
        ext_foreign_toplevel_handle_v1_send_app_id(handle_resource, application_id);
    }

    ext_foreign_toplevel_handle_v1_send_done(handle_resource);
}

static void wayland_foreign_toplevel_list_destroy_handler(struct wl_resource *resource) {
    Wayland_Foreign_Toplevel_List *list = wl_resource_get_user_data(resource);

    if (list == NULL) return;

    Wayland_Foreign_Toplevel_Handle *handle = NULL;

    wl_list_for_each(handle, &wayland_state->foreign_toplevel_handles, link) {
        if (handle->list == list) {
            handle->list = NULL;
        }
    }

    wl_list_remove(&list->link);
    memory_free(default_allocator, list);
}

static void wayland_foreign_toplevel_list_stop_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);

    Wayland_Foreign_Toplevel_List *list = wl_resource_get_user_data(resource);

    if (list == NULL || list->stopped) return;

    list->stopped = true;
    ext_foreign_toplevel_list_v1_send_finished(resource);
}

static void wayland_foreign_toplevel_list_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static const struct ext_foreign_toplevel_list_v1_interface wayland_foreign_toplevel_list_implementation = {
    .stop    = wayland_foreign_toplevel_list_stop_request,
    .destroy = wayland_foreign_toplevel_list_destroy_request,
};

static void wayland_foreign_toplevel_list_bind(struct wl_client *client, void *data, uint32_t version, uint32_t identifier) {
    UNUSED(data);

    uint32_t bound_version       = MIN(version, 1U);
    struct wl_resource *resource = wl_resource_create(client, &ext_foreign_toplevel_list_v1_interface, bound_version, identifier);

    if (resource == NULL) {
        wl_client_post_no_memory(client);
        return;
    }

    Wayland_Foreign_Toplevel_List *list = memory_allocate(default_allocator, sizeof(Wayland_Foreign_Toplevel_List));
    list->resource                      = resource;
    list->stopped                       = false;

    wl_list_insert(&wayland_state->foreign_toplevel_lists, &list->link);
    wl_resource_set_implementation(resource, &wayland_foreign_toplevel_list_implementation, list, wayland_foreign_toplevel_list_destroy_handler);

    for (int i = 0; i < window_state->windows.count; i++) {
        Managed_Window *window = window_state->windows.data[i];

        if (window->mapped) {
            wayland_foreign_toplevel_send_handle_for_window(list, window);
        }
    }
}

void wayland_foreign_toplevel_notify_mapped(Managed_Window *window) {
    if (wayland_state == NULL || !wayland_state->initialized || window == NULL || !window->mapped) {
        return;
    }

    wayland_foreign_toplevel_generate_identifier(window);

    Wayland_Foreign_Toplevel_List *list = NULL;

    wl_list_for_each(list, &wayland_state->foreign_toplevel_lists, link) {
        if (!list->stopped) {
            wayland_foreign_toplevel_send_handle_for_window(list, window);
        }
    }
}

void wayland_foreign_toplevel_notify_title_changed(Managed_Window *window) {
    if (wayland_state == NULL || !wayland_state->initialized || window == NULL) {
        return;
    }

    const char *title      = window_get_title(window);
    const char *wire_title = (title != NULL) ? title : "";

    Wayland_Foreign_Toplevel_Handle *handle = NULL;

    wl_list_for_each(handle, &wayland_state->foreign_toplevel_handles, link) {
        if (!handle->closed && handle->window == window && handle->resource != NULL) {
            ext_foreign_toplevel_handle_v1_send_title(handle->resource, wire_title);
            ext_foreign_toplevel_handle_v1_send_done(handle->resource);
        }
    }
}

void wayland_foreign_toplevel_notify_application_id_changed(Managed_Window *window) {
    if (wayland_state == NULL || !wayland_state->initialized || window == NULL) {
        return;
    }

    const char *application_id      = window_get_application_id(window);
    const char *wire_application_id = (application_id != NULL) ? application_id : "";

    Wayland_Foreign_Toplevel_Handle *handle = NULL;

    wl_list_for_each(handle, &wayland_state->foreign_toplevel_handles, link) {
        if (!handle->closed && handle->window == window && handle->resource != NULL) {
            ext_foreign_toplevel_handle_v1_send_app_id(handle->resource, wire_application_id);
            ext_foreign_toplevel_handle_v1_send_done(handle->resource);
        }
    }
}

void wayland_foreign_toplevel_notify_closed(Managed_Window *window) {
    if (wayland_state == NULL || window == NULL) return;

    Wayland_Foreign_Toplevel_Handle *handle = NULL;

    wl_list_for_each(handle, &wayland_state->foreign_toplevel_handles, link) {
        if (!handle->closed && handle->window == window) {
            handle->closed = true;
            handle->window = NULL;

            if (handle->resource != NULL) {
                ext_foreign_toplevel_handle_v1_send_closed(handle->resource);
            }
        }
    }

    window->foreign_identifier[0] = '\0';
}

bool wayland_foreign_toplevel_initialize(void) {
    if (wayland_state->display == NULL) return false;

    wayland_state->foreign_toplevel_list_global = wl_global_create(wayland_state->display,
                                                                   &ext_foreign_toplevel_list_v1_interface,
                                                                   1,
                                                                   NULL,
                                                                   wayland_foreign_toplevel_list_bind);
    return wayland_state->foreign_toplevel_list_global != NULL;
}

void wayland_foreign_toplevel_shutdown(void) {
    if (wayland_state == NULL) return;

    if (wayland_state->foreign_toplevel_list_global != NULL) {
        wl_global_destroy(wayland_state->foreign_toplevel_list_global);
        wayland_state->foreign_toplevel_list_global = NULL;
    }
}
