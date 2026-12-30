static void wayland_single_pixel_buffer_destroy_handler(struct wl_resource *resource) {
    Wayland_Single_Pixel_Buffer *buffer = wl_resource_get_user_data(resource);

    if (buffer == NULL) return;

    memory_free(default_allocator, buffer);
}

static void wayland_single_pixel_wl_buffer_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static const struct wl_buffer_interface wayland_single_pixel_wl_buffer_implementation = {
    .destroy = wayland_single_pixel_wl_buffer_destroy_request,
};

Wayland_Single_Pixel_Buffer *wayland_single_pixel_buffer_from_resource(struct wl_resource *resource) {
    if (resource == NULL) return NULL;

    if (!wl_resource_instance_of(resource, &wl_buffer_interface, &wayland_single_pixel_wl_buffer_implementation)) {
        return NULL;
    }

    return wl_resource_get_user_data(resource);
}

static void wayland_single_pixel_buffer_manager_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_single_pixel_buffer_manager_create_u32_rgba_buffer_request(struct wl_client *client, struct wl_resource *resource, uint32_t buffer_identifier, uint32_t red, uint32_t green, uint32_t blue, uint32_t alpha) {
    struct wl_resource *buffer_resource = wl_resource_create(client, &wl_buffer_interface, 1, buffer_identifier);

    if (buffer_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Single_Pixel_Buffer *buffer = memory_allocate(default_allocator, sizeof(Wayland_Single_Pixel_Buffer));
    buffer->resource                    = buffer_resource;
    buffer->red                         = red;
    buffer->green                       = green;
    buffer->blue                        = blue;
    buffer->alpha                       = alpha;

    wl_resource_set_implementation(buffer_resource, &wayland_single_pixel_wl_buffer_implementation, buffer, wayland_single_pixel_buffer_destroy_handler);
}

static const struct wp_single_pixel_buffer_manager_v1_interface wayland_single_pixel_buffer_manager_implementation = {
    .destroy               = wayland_single_pixel_buffer_manager_destroy_request,
    .create_u32_rgba_buffer = wayland_single_pixel_buffer_manager_create_u32_rgba_buffer_request,
};

static void wayland_single_pixel_buffer_manager_bind(struct wl_client *client, void *data, uint32_t version, uint32_t identifier) {
    UNUSED(data);

    uint32_t bound_version       = MIN(version, 1U);
    struct wl_resource *resource = wl_resource_create(client, &wp_single_pixel_buffer_manager_v1_interface, bound_version, identifier);

    if (resource == NULL) {
        wl_client_post_no_memory(client);
        return;
    }

    wl_resource_set_implementation(resource, &wayland_single_pixel_buffer_manager_implementation, NULL, NULL);
}

bool wayland_single_pixel_buffer_initialize(void) {
    if (wayland_state->display == NULL) return false;

    wayland_state->single_pixel_buffer_manager_global = wl_global_create(wayland_state->display, &wp_single_pixel_buffer_manager_v1_interface, 1, NULL, wayland_single_pixel_buffer_manager_bind);
    return wayland_state->single_pixel_buffer_manager_global != NULL;
}

void wayland_single_pixel_buffer_shutdown(void) {
    if (wayland_state->single_pixel_buffer_manager_global != NULL) {
        wl_global_destroy(wayland_state->single_pixel_buffer_manager_global);
        wayland_state->single_pixel_buffer_manager_global = NULL;
    }
}
