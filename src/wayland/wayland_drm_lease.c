static void wayland_drm_lease_connector_destroy_handler(struct wl_resource *resource) {
    Wayland_Drm_Lease_Connector_Resource *connector_resource = wl_resource_get_user_data(resource);

    if (connector_resource == NULL) return;

    Wayland_Drm_Lease_Request *request = NULL;

    wl_list_for_each(request, &wayland_state->drm_lease_requests, link) {
        for (int i = 0; i < request->connector_count; i++) {
            if (request->connector_resources[i] == connector_resource) {
                request->connector_resources[i] = NULL;
            }
        }
    }

    wl_list_remove(&connector_resource->link);
    memory_free(default_allocator, connector_resource);
}

static void wayland_drm_lease_connector_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static const struct wp_drm_lease_connector_v1_interface wayland_drm_lease_connector_implementation = {
    .destroy = wayland_drm_lease_connector_destroy_request,
};

static void wayland_drm_lease_advertise_connector_to_device(Wayland_Drm_Lease_Connector *connector, Wayland_Drm_Lease_Device_Client *device_client) {
    if (connector == NULL || connector->removed || connector->active_lease != NULL) return;
    if (device_client == NULL || device_client->released || device_client->resource == NULL) return;

    struct wl_client *client             = wl_resource_get_client(device_client->resource);
    uint32_t version                     = wl_resource_get_version(device_client->resource);
    struct wl_resource *wl_resource_item = wl_resource_create(client, &wp_drm_lease_connector_v1_interface, version, 0);

    if (wl_resource_item == NULL) return;

    Wayland_Drm_Lease_Connector_Resource *connector_resource = memory_allocate(default_allocator, sizeof(Wayland_Drm_Lease_Connector_Resource));
    connector_resource->resource                             = wl_resource_item;
    connector_resource->connector                            = connector;
    connector_resource->device_client                        = device_client;
    connector_resource->withdrawn                            = false;

    wl_list_insert(&connector->resources, &connector_resource->link);
    wl_resource_set_implementation(wl_resource_item, &wayland_drm_lease_connector_implementation, connector_resource, wayland_drm_lease_connector_destroy_handler);

    wp_drm_lease_device_v1_send_connector(device_client->resource, wl_resource_item);
    wp_drm_lease_connector_v1_send_name(wl_resource_item, connector->name);
    wp_drm_lease_connector_v1_send_description(wl_resource_item, connector->description);
    wp_drm_lease_connector_v1_send_connector_id(wl_resource_item, connector->connector_identifier);
    wp_drm_lease_connector_v1_send_done(wl_resource_item);
}

static void wayland_drm_lease_send_done_to_all_devices(void) {
    Wayland_Drm_Lease_Device_Client *device_client = NULL;

    wl_list_for_each(device_client, &wayland_state->drm_lease_devices, link) {
        if (!device_client->released && device_client->resource != NULL) {
            wp_drm_lease_device_v1_send_done(device_client->resource);
        }
    }
}

static void wayland_drm_lease_withdraw_connector_resources(Wayland_Drm_Lease_Connector *connector) {
    if (connector == NULL) return;

    Wayland_Drm_Lease_Connector_Resource *connector_resource = NULL;

    wl_list_for_each(connector_resource, &connector->resources, link) {
        if (!connector_resource->withdrawn && connector_resource->resource != NULL) {
            connector_resource->withdrawn = true;
            wp_drm_lease_connector_v1_send_withdrawn(connector_resource->resource);
        }
    }
}

static void wayland_drm_lease_finish_and_revoke(Wayland_Drm_Lease *lease, bool send_finished_event) {
    if (lease == NULL || !lease->active) return;

    lease->active = false;

    if (active_backend != NULL && active_backend->revoke_drm_lease != NULL) {
        active_backend->revoke_drm_lease(lease->lessee_identifier);
    }

    if (send_finished_event && lease->resource != NULL) {
        wp_drm_lease_v1_send_finished(lease->resource);
    }

    bool released_any_connector = false;

    for (int i = 0; i < lease->connector_count; i++) {
        Wayland_Drm_Lease_Connector *connector = lease->connectors[i];
        lease->connectors[i]                   = NULL;

        if (connector == NULL) continue;

        if (connector->active_lease == lease) {
            connector->active_lease = NULL;
        }

        if (!connector->removed) {
            Wayland_Drm_Lease_Device_Client *device_client = NULL;

            wl_list_for_each(device_client, &wayland_state->drm_lease_devices, link) {
                wayland_drm_lease_advertise_connector_to_device(connector, device_client);
            }

            released_any_connector = true;
        }
    }

    lease->connector_count = 0;

    if (released_any_connector) {
        wayland_drm_lease_send_done_to_all_devices();
    }
}

static void wayland_drm_lease_destroy_handler(struct wl_resource *resource) {
    Wayland_Drm_Lease *lease = wl_resource_get_user_data(resource);

    if (lease == NULL) return;

    lease->resource = NULL;
    wayland_drm_lease_finish_and_revoke(lease, false);

    wl_list_remove(&lease->link);
    memory_free(default_allocator, lease);
}

static void wayland_drm_lease_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static const struct wp_drm_lease_v1_interface wayland_drm_lease_implementation = {
    .destroy = wayland_drm_lease_destroy_request,
};

static void wayland_drm_lease_request_destroy_handler(struct wl_resource *resource) {
    Wayland_Drm_Lease_Request *request = wl_resource_get_user_data(resource);

    if (request == NULL) return;

    wl_list_remove(&request->link);
    memory_free(default_allocator, request);
}

static void wayland_drm_lease_request_connector_request(struct wl_client *client, struct wl_resource *resource, struct wl_resource *connector_wl_resource) {
    UNUSED(client);

    Wayland_Drm_Lease_Request *request = wl_resource_get_user_data(resource);

    if (request == NULL) return;

    Wayland_Drm_Lease_Connector_Resource *connector_resource = (connector_wl_resource != NULL)
        ? wl_resource_get_user_data(connector_wl_resource)
        : NULL;

    if (connector_resource == NULL || request->device_client == NULL || connector_resource->device_client != request->device_client) {
        wl_resource_post_error(resource, WP_DRM_LEASE_REQUEST_V1_ERROR_WRONG_DEVICE, "connector belongs to a different lease device");
        return;
    }

    for (int i = 0; i < request->connector_count; i++) {
        bool same_resource  = (request->connector_resources[i] == connector_resource);
        bool same_connector = (connector_resource->connector != NULL && request->connectors[i] == connector_resource->connector);

        if (same_resource || same_connector) {
            wl_resource_post_error(resource, WP_DRM_LEASE_REQUEST_V1_ERROR_DUPLICATE_CONNECTOR, "connector was already requested");
            return;
        }
    }

    if (request->connector_count >= MAXIMUM_DRM_LEASE_CONNECTORS) {
        request->has_invalid_connector = true;
        return;
    }

    if (connector_resource->withdrawn ||
        connector_resource->connector == NULL ||
        connector_resource->connector->removed ||
        connector_resource->connector->active_lease != NULL) {
        request->has_invalid_connector = true;
    }

    request->connector_resources[request->connector_count] = connector_resource;
    request->connectors[request->connector_count]          = connector_resource->connector;
    request->connector_count                              += 1;
}

static void wayland_drm_lease_request_submit_request(struct wl_client *client, struct wl_resource *resource, uint32_t lease_identifier) {
    Wayland_Drm_Lease_Request *request = wl_resource_get_user_data(resource);

    if (request == NULL) return;

    if (request->connector_count <= 0) {
        wl_resource_post_error(resource, WP_DRM_LEASE_REQUEST_V1_ERROR_EMPTY_LEASE, "cannot submit an empty DRM lease request");
        return;
    }

    uint32_t version                   = wl_resource_get_version(resource);
    struct wl_resource *lease_resource = wl_resource_create(client, &wp_drm_lease_v1_interface, version, lease_identifier);

    if (lease_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Drm_Lease *lease = memory_allocate(default_allocator, sizeof(Wayland_Drm_Lease));
    lease->resource          = lease_resource;
    lease->active            = false;

    wl_list_insert(&wayland_state->drm_leases, &lease->link);
    wl_resource_set_implementation(lease_resource, &wayland_drm_lease_implementation, lease, wayland_drm_lease_destroy_handler);

    bool valid = !request->has_invalid_connector &&
                 active_backend != NULL &&
                 active_backend->create_drm_lease != NULL;
    u32 connector_identifiers[MAXIMUM_DRM_LEASE_CONNECTORS];

    if (valid) {
        for (int i = 0; i < request->connector_count; i++) {
            Wayland_Drm_Lease_Connector_Resource *connector_resource = request->connector_resources[i];
            Wayland_Drm_Lease_Connector *connector                   = request->connectors[i];

            if (connector == NULL || connector->removed || connector->active_lease != NULL ||
                (connector_resource != NULL && connector_resource->withdrawn)) {
                valid = false;
                break;
            }

            connector_identifiers[i] = connector->connector_identifier;
        }
    }

    int lease_file_descriptor = -1;
    u32 lessee_identifier     = 0;

    if (valid && active_backend->create_drm_lease(connector_identifiers, request->connector_count, &lease_file_descriptor, &lessee_identifier) && lease_file_descriptor >= 0) {
        lease->active            = true;
        lease->lessee_identifier = lessee_identifier;
        lease->connector_count   = request->connector_count;

        for (int i = 0; i < request->connector_count; i++) {
            Wayland_Drm_Lease_Connector *connector = request->connectors[i];
            lease->connectors[i]                   = connector;
            connector->active_lease                = lease;
            wayland_drm_lease_withdraw_connector_resources(connector);
        }

        wayland_drm_lease_send_done_to_all_devices();
        wp_drm_lease_v1_send_lease_fd(lease_resource, lease_file_descriptor);
        close(lease_file_descriptor);
    } else {
        if (lease_file_descriptor >= 0) {
            close(lease_file_descriptor);
        }

        wp_drm_lease_v1_send_finished(lease_resource);
    }

    wl_resource_destroy(resource);
}

static const struct wp_drm_lease_request_v1_interface wayland_drm_lease_request_implementation = {
    .request_connector = wayland_drm_lease_request_connector_request,
    .submit            = wayland_drm_lease_request_submit_request,
};

static void wayland_drm_lease_device_destroy_handler(struct wl_resource *resource) {
    Wayland_Drm_Lease_Device_Client *device_client = wl_resource_get_user_data(resource);

    if (device_client == NULL) return;

    Wayland_Drm_Lease_Connector *connector = NULL;

    wl_list_for_each(connector, &wayland_state->drm_lease_connectors, link) {
        Wayland_Drm_Lease_Connector_Resource *connector_resource = NULL;

        wl_list_for_each(connector_resource, &connector->resources, link) {
            if (connector_resource->device_client == device_client) {
                connector_resource->device_client = NULL;
            }
        }
    }

    Wayland_Drm_Lease_Request *request = NULL;

    wl_list_for_each(request, &wayland_state->drm_lease_requests, link) {
        if (request->device_client == device_client) {
            request->device_client = NULL;
        }
    }

    wl_list_remove(&device_client->link);
    memory_free(default_allocator, device_client);
}

static void wayland_drm_lease_device_create_request_request(struct wl_client *client, struct wl_resource *resource, uint32_t request_identifier) {
    Wayland_Drm_Lease_Device_Client *device_client = wl_resource_get_user_data(resource);
    uint32_t version                               = wl_resource_get_version(resource);
    struct wl_resource *request_resource           = wl_resource_create(client, &wp_drm_lease_request_v1_interface, version, request_identifier);

    if (request_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Drm_Lease_Request *request = memory_allocate(default_allocator, sizeof(Wayland_Drm_Lease_Request));
    request->resource                  = request_resource;
    request->device_client             = device_client;

    wl_list_insert(&wayland_state->drm_lease_requests, &request->link);
    wl_resource_set_implementation(request_resource, &wayland_drm_lease_request_implementation, request, wayland_drm_lease_request_destroy_handler);
}

static void wayland_drm_lease_device_release_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);

    Wayland_Drm_Lease_Device_Client *device_client = wl_resource_get_user_data(resource);

    if (device_client != NULL) {
        device_client->released = true;
    }

    wp_drm_lease_device_v1_send_released(resource);
    wl_resource_destroy(resource);
}

static const struct wp_drm_lease_device_v1_interface wayland_drm_lease_device_implementation = {
    .create_lease_request = wayland_drm_lease_device_create_request_request,
    .release              = wayland_drm_lease_device_release_request,
};

static void wayland_drm_lease_device_bind(struct wl_client *client, void *data, uint32_t version, uint32_t identifier) {
    UNUSED(data);

    uint32_t bound_version       = MIN(version, 1U);
    struct wl_resource *resource = wl_resource_create(client, &wp_drm_lease_device_v1_interface, bound_version, identifier);

    if (resource == NULL) {
        wl_client_post_no_memory(client);
        return;
    }

    Wayland_Drm_Lease_Device_Client *device_client = memory_allocate(default_allocator, sizeof(Wayland_Drm_Lease_Device_Client));
    device_client->resource                        = resource;
    device_client->released                        = false;

    wl_list_insert(&wayland_state->drm_lease_devices, &device_client->link);
    wl_resource_set_implementation(resource, &wayland_drm_lease_device_implementation, device_client, wayland_drm_lease_device_destroy_handler);

    if (active_backend != NULL && active_backend->open_drm_lease_read_only_file_descriptor != NULL) {
        int file_descriptor = active_backend->open_drm_lease_read_only_file_descriptor();

        if (file_descriptor >= 0) {
            wp_drm_lease_device_v1_send_drm_fd(resource, file_descriptor);
            close(file_descriptor);
        }
    }

    Wayland_Drm_Lease_Connector *connector = NULL;

    wl_list_for_each(connector, &wayland_state->drm_lease_connectors, link) {
        wayland_drm_lease_advertise_connector_to_device(connector, device_client);
    }

    wp_drm_lease_device_v1_send_done(resource);
}

Wayland_Drm_Lease_Connector *wayland_drm_lease_add_connector(u32 connector_identifier, const char *name, const char *description) {
    if (wayland_state == NULL) return NULL;

    Wayland_Drm_Lease_Connector *connector = memory_allocate(default_allocator, sizeof(Wayland_Drm_Lease_Connector));
    connector->connector_identifier        = connector_identifier;
    connector->active_lease                = NULL;
    connector->removed                     = false;
    wl_list_init(&connector->resources);

    char fallback_name[64];
    const char *effective_name = name;

    if (effective_name == NULL || effective_name[0] == '\0') {
        snprintf(fallback_name, sizeof(fallback_name), "DRM-%u", connector_identifier);
        effective_name = fallback_name;
    }

    snprintf(connector->name, sizeof(connector->name), "%s", effective_name);

    if (description != NULL && description[0] != '\0') {
        snprintf(connector->description, sizeof(connector->description), "%s", description);
    } else {
        snprintf(connector->description, sizeof(connector->description), "%s (DRM connector %u)", effective_name, connector_identifier);
    }

    wl_list_insert(&wayland_state->drm_lease_connectors, &connector->link);

    Wayland_Drm_Lease_Device_Client *device_client = NULL;

    wl_list_for_each(device_client, &wayland_state->drm_lease_devices, link) {
        wayland_drm_lease_advertise_connector_to_device(connector, device_client);
    }

    wayland_drm_lease_send_done_to_all_devices();
    return connector;
}

void wayland_drm_lease_remove_connector(Wayland_Drm_Lease_Connector *connector) {
    if (connector == NULL || connector->removed) return;

    connector->removed = true;

    if (connector->active_lease != NULL) {
        wayland_drm_lease_finish_and_revoke(connector->active_lease, true);
    }

    wayland_drm_lease_withdraw_connector_resources(connector);
    wayland_drm_lease_send_done_to_all_devices();

    Wayland_Drm_Lease_Connector_Resource *connector_resource           = NULL;
    Wayland_Drm_Lease_Connector_Resource *temporary_connector_resource = NULL;

    wl_list_for_each_safe(connector_resource, temporary_connector_resource, &connector->resources, link) {
        connector_resource->connector = NULL;
        wl_list_remove(&connector_resource->link);
        wl_list_init(&connector_resource->link);
    }

    wl_list_remove(&connector->link);
    memory_free(default_allocator, connector);
}

void wayland_drm_lease_revoke_all_leases(void) {
    if (wayland_state == NULL) return;

    Wayland_Drm_Lease *lease = NULL;

    wl_list_for_each(lease, &wayland_state->drm_leases, link) {
        if (lease->active) {
            wayland_drm_lease_finish_and_revoke(lease, true);
        }
    }
}

bool wayland_drm_lease_initialize(void) {
    if (wayland_state == NULL || wayland_state->display == NULL) return false;

    if (active_backend == NULL || active_backend->create_drm_lease == NULL || active_backend->revoke_drm_lease == NULL) {
        return false;
    }

    wayland_state->drm_lease_device_global = wl_global_create(wayland_state->display, &wp_drm_lease_device_v1_interface, 1, NULL, wayland_drm_lease_device_bind);

    if (wayland_state->drm_lease_device_global == NULL) {
        return false;
    }

    wayland_state->drm_lease_initialized = true;

    if (active_backend->enumerate_drm_lease_connectors != NULL) {
        active_backend->enumerate_drm_lease_connectors();
    }

    return true;
}

void wayland_drm_lease_shutdown(void) {
    if (wayland_state == NULL) return;

    wayland_drm_lease_revoke_all_leases();

    Wayland_Drm_Lease_Connector *connector           = NULL;
    Wayland_Drm_Lease_Connector *temporary_connector = NULL;

    wl_list_for_each_safe(connector, temporary_connector, &wayland_state->drm_lease_connectors, link) {
        wayland_drm_lease_remove_connector(connector);
    }

    if (wayland_state->drm_lease_device_global != NULL) {
        wl_global_destroy(wayland_state->drm_lease_device_global);
        wayland_state->drm_lease_device_global = NULL;
    }

    wayland_state->drm_lease_initialized = false;
}
