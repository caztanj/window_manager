static void wayland_image_capture_source_destroy_handler(struct wl_resource *resource) {
    Wayland_Image_Capture_Source *source = wl_resource_get_user_data(resource);

    if (source == NULL) return;

    wl_list_remove(&source->link);
    memory_free(default_allocator, source);
}

static void wayland_image_capture_source_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static const struct ext_image_capture_source_v1_interface wayland_image_capture_source_implementation = {
    .destroy = wayland_image_capture_source_destroy_request,
};

Wayland_Image_Capture_Source *wayland_image_capture_source_from_resource(struct wl_resource *resource) {
    if (resource == NULL) return NULL;

    if (!wl_resource_instance_of(resource, &ext_image_capture_source_v1_interface, &wayland_image_capture_source_implementation)) {
        return NULL;
    }

    return wl_resource_get_user_data(resource);
}

static void wayland_image_capture_source_create(struct wl_client *client, struct wl_resource *manager_resource, uint32_t source_identifier, Wayland_Image_Capture_Source_Kind kind, Output *output, Managed_Window *window, bool valid) {
    uint32_t version                    = wl_resource_get_version(manager_resource);
    struct wl_resource *source_resource = wl_resource_create(client, &ext_image_capture_source_v1_interface, version, source_identifier);

    if (source_resource == NULL) {
        wl_resource_post_no_memory(manager_resource);
        return;
    }

    Wayland_Image_Capture_Source *source = memory_allocate(default_allocator, sizeof(Wayland_Image_Capture_Source));
    source->resource                     = source_resource;
    source->kind                         = kind;
    source->output                       = valid ? output : NULL;
    source->window                       = valid ? window : NULL;
    source->valid                        = valid;

    wl_list_insert(&wayland_state->image_capture_sources, &source->link);
    wl_resource_set_implementation(source_resource, &wayland_image_capture_source_implementation, source, wayland_image_capture_source_destroy_handler);
}

static void wayland_output_image_capture_source_manager_create_source_request(struct wl_client *client, struct wl_resource *resource, uint32_t source_identifier, struct wl_resource *output_resource) {
    Wayland_Output_Client *output_client = (output_resource != NULL) ? wl_resource_get_user_data(output_resource) : NULL;
    Output *output                       = (output_client != NULL) ? output_client->output : NULL;
    bool valid                           = (output != NULL && output->enabled);

    wayland_image_capture_source_create(client, resource, source_identifier, WAYLAND_IMAGE_CAPTURE_SOURCE_KIND_OUTPUT, output, NULL, valid);
}

static void wayland_output_image_capture_source_manager_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static const struct ext_output_image_capture_source_manager_v1_interface wayland_output_image_capture_source_manager_implementation = {
    .create_source = wayland_output_image_capture_source_manager_create_source_request,
    .destroy       = wayland_output_image_capture_source_manager_destroy_request,
};

static void wayland_output_image_capture_source_manager_bind(struct wl_client *client, void *data, uint32_t version, uint32_t identifier) {
    UNUSED(data);

    uint32_t bound_version       = MIN(version, 1U);
    struct wl_resource *resource = wl_resource_create(client, &ext_output_image_capture_source_manager_v1_interface, bound_version, identifier);

    if (resource == NULL) {
        wl_client_post_no_memory(client);
        return;
    }

    wl_resource_set_implementation(resource, &wayland_output_image_capture_source_manager_implementation, NULL, NULL);
}

static void wayland_foreign_toplevel_image_capture_source_manager_create_source_request(struct wl_client *client, struct wl_resource *resource, uint32_t source_identifier, struct wl_resource *toplevel_handle_resource) {
    Wayland_Foreign_Toplevel_Handle *handle = wayland_foreign_toplevel_handle_from_resource(toplevel_handle_resource);
    Managed_Window *window                  = (handle != NULL && !handle->closed) ? handle->window : NULL;
    bool valid                              = (window != NULL && window->mapped);

    wayland_image_capture_source_create(client, resource, source_identifier, WAYLAND_IMAGE_CAPTURE_SOURCE_KIND_TOPLEVEL, NULL, window, valid);
}

static void wayland_foreign_toplevel_image_capture_source_manager_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static const struct ext_foreign_toplevel_image_capture_source_manager_v1_interface wayland_foreign_toplevel_image_capture_source_manager_implementation = {
    .create_source = wayland_foreign_toplevel_image_capture_source_manager_create_source_request,
    .destroy       = wayland_foreign_toplevel_image_capture_source_manager_destroy_request,
};

static void wayland_foreign_toplevel_image_capture_source_manager_bind(struct wl_client *client, void *data, uint32_t version, uint32_t identifier) {
    UNUSED(data);

    uint32_t bound_version       = MIN(version, 1U);
    struct wl_resource *resource = wl_resource_create(client, &ext_foreign_toplevel_image_capture_source_manager_v1_interface, bound_version, identifier);

    if (resource == NULL) {
        wl_client_post_no_memory(client);
        return;
    }

    wl_resource_set_implementation(resource, &wayland_foreign_toplevel_image_capture_source_manager_implementation, NULL, NULL);
}

void wayland_image_capture_source_handle_output_removed(Output *output) {
    if (wayland_state == NULL || output == NULL) return;

    Wayland_Image_Capture_Source *source = NULL;

    wl_list_for_each(source, &wayland_state->image_capture_sources, link) {
        if (source->kind == WAYLAND_IMAGE_CAPTURE_SOURCE_KIND_OUTPUT && source->output == output) {
            source->valid  = false;
            source->output = NULL;
        }
    }

    wayland_image_copy_capture_handle_output_removed(output);
}

void wayland_image_capture_source_handle_window_closed(Managed_Window *window) {
    if (wayland_state == NULL || window == NULL) return;

    Wayland_Image_Capture_Source *source = NULL;

    wl_list_for_each(source, &wayland_state->image_capture_sources, link) {
        if (source->kind == WAYLAND_IMAGE_CAPTURE_SOURCE_KIND_TOPLEVEL && source->window == window) {
            source->valid  = false;
            source->window = NULL;
        }
    }

    wayland_image_copy_capture_handle_window_closed(window);
}

bool wayland_image_capture_source_initialize(void) {
    if (wayland_state->display == NULL) return false;

    wayland_state->output_image_capture_source_manager_global =
        wl_global_create(wayland_state->display,
                         &ext_output_image_capture_source_manager_v1_interface,
                         1,
                         NULL,
                         wayland_output_image_capture_source_manager_bind);

    if (wayland_state->output_image_capture_source_manager_global == NULL) {
        return false;
    }

    wayland_state->foreign_toplevel_image_capture_source_manager_global =
        wl_global_create(wayland_state->display,
                         &ext_foreign_toplevel_image_capture_source_manager_v1_interface,
                         1,
                         NULL,
                         wayland_foreign_toplevel_image_capture_source_manager_bind);

    return wayland_state->foreign_toplevel_image_capture_source_manager_global != NULL;
}

void wayland_image_capture_source_shutdown(void) {
    if (wayland_state == NULL) return;

    if (wayland_state->foreign_toplevel_image_capture_source_manager_global != NULL) {
        wl_global_destroy(wayland_state->foreign_toplevel_image_capture_source_manager_global);
        wayland_state->foreign_toplevel_image_capture_source_manager_global = NULL;
    }

    if (wayland_state->output_image_capture_source_manager_global != NULL) {
        wl_global_destroy(wayland_state->output_image_capture_source_manager_global);
        wayland_state->output_image_capture_source_manager_global = NULL;
    }
}
