bool wayland_xdg_surface_validate_commit(Wayland_Xdg_Surface *xdg_surface, bool attaching_non_null_buffer);
void wayland_xdg_surface_handle_commit(Wayland_Xdg_Surface *xdg_surface);
void wayland_xdg_surface_handle_surface_destroy(Wayland_Surface *surface);
void wayland_seat_clear_surface_focus(Wayland_Surface *surface);

static void wayland_frame_callback_destroy_handler(struct wl_resource *resource) {
    Wayland_Frame_Callback *callback = wl_resource_get_user_data(resource);

    if (callback == NULL) return;

    wl_list_remove(&callback->link);
    memory_free(default_allocator, callback);
}

static void wayland_pending_buffer_destroy_listener(struct wl_listener *listener, void *data) {
    UNUSED(data);

    Wayland_Surface_State *state = wl_container_of(listener, state, buffer_destroy_listener);
    state->buffer_resource             = NULL;
    state->has_buffer_destroy_listener = false;
    wl_list_remove(&listener->link);
}

static void wayland_current_buffer_destroy_listener(struct wl_listener *listener, void *data) {
    UNUSED(data);

    Wayland_Surface *surface = wl_container_of(listener, surface, current_buffer_destroy_listener);
    surface->current_buffer_resource          = NULL;
    surface->has_current_buffer_destroy_listener = false;
    surface->current_buffer_is_dmabuf         = false;
    wl_list_remove(&listener->link);
}

static void wayland_surface_release_current_buffer(Wayland_Surface *surface) {
    if (surface->has_current_buffer_destroy_listener) {
        wl_list_remove(&surface->current_buffer_destroy_listener.link);
        surface->has_current_buffer_destroy_listener = false;
    }

    if (surface->current_buffer_resource != NULL) {
        struct wl_resource *buffer_resource = surface->current_buffer_resource;
        surface->current_buffer_resource    = NULL;

        if (surface->current_buffer_is_dmabuf) {
            wl_buffer_send_release(buffer_resource);
        }
    }

    surface->current_buffer_is_dmabuf = false;
}

static void wayland_surface_clear_pending_buffer(Wayland_Surface_State *state) {
    if (state->has_buffer_destroy_listener) {
        wl_list_remove(&state->buffer_destroy_listener.link);
        state->has_buffer_destroy_listener = false;
    }

    state->buffer_resource = NULL;
}

static void wayland_surface_destroy_handler(struct wl_resource *resource) {
    Wayland_Surface *surface = wl_resource_get_user_data(resource);

    if (surface == NULL) return;

    wayland_seat_clear_surface_focus(surface);

    if (wayland_state->cursor_surface == surface) {
        wayland_state->cursor_surface = NULL;
    }

    if (surface->xdg_surface != NULL) {
        wayland_xdg_surface_handle_surface_destroy(surface);
    }

    if (surface->subsurface_data != NULL) {
        surface->subsurface_data->surface = NULL;
        surface->subsurface_data          = NULL;
    }

    Wayland_Subsurface *subsurface = NULL;
    Wayland_Subsurface *temporary_subsurface = NULL;

    wl_list_for_each_safe(subsurface, temporary_subsurface, &surface->subsurfaces, link) {
        wl_list_remove(&subsurface->link);
        wl_list_init(&subsurface->link);
        subsurface->parent = NULL;
    }

    Wayland_Frame_Callback *callback = NULL;
    Wayland_Frame_Callback *temporary_callback = NULL;

    wl_list_for_each_safe(callback, temporary_callback, &surface->pending.frame_callbacks, link) {
        wl_resource_set_user_data(callback->resource, NULL);
        wl_list_remove(&callback->link);
        memory_free(default_allocator, callback);
    }

    wl_list_for_each_safe(callback, temporary_callback, &surface->pending_frame_callbacks, link) {
        wl_resource_set_user_data(callback->resource, NULL);
        wl_list_remove(&callback->link);
        memory_free(default_allocator, callback);
    }

    wl_list_for_each_safe(callback, temporary_callback, &surface->active_frame_callbacks, link) {
        wl_resource_set_user_data(callback->resource, NULL);
        wl_list_remove(&callback->link);
        memory_free(default_allocator, callback);
    }

    wayland_surface_clear_pending_buffer(&surface->pending);
    wayland_surface_release_current_buffer(surface);
    renderer_destroy_texture(&surface->texture);

    wl_list_remove(&surface->link);
    memory_free(default_allocator, surface);
}

static void wayland_surface_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_surface_attach_request(struct wl_client *client, struct wl_resource *resource, struct wl_resource *buffer_resource, int32_t x, int32_t y) {
    UNUSED(client);

    Wayland_Surface *surface = wl_resource_get_user_data(resource);

    wayland_surface_clear_pending_buffer(&surface->pending);

    surface->pending.buffer_resource = buffer_resource;
    surface->pending.buffer_x        = x;
    surface->pending.buffer_y        = y;
    surface->pending.has_new_buffer  = true;

    if (buffer_resource != NULL) {
        surface->pending.buffer_destroy_listener.notify = wayland_pending_buffer_destroy_listener;
        wl_resource_add_destroy_listener(buffer_resource, &surface->pending.buffer_destroy_listener);
        surface->pending.has_buffer_destroy_listener = true;
    }
}

static void wayland_surface_damage_request(struct wl_client *client, struct wl_resource *resource, int32_t x, int32_t y, int32_t width, int32_t height) {
    UNUSED(client);
    UNUSED(x);
    UNUSED(y);
    UNUSED(width);
    UNUSED(height);

    Wayland_Surface *surface = wl_resource_get_user_data(resource);
    surface->pending.has_damage = true;
}

static void wayland_surface_frame_request(struct wl_client *client, struct wl_resource *resource, uint32_t callback_id) {
    Wayland_Surface *surface            = wl_resource_get_user_data(resource);
    struct wl_resource *callback_resource = wl_resource_create(client, &wl_callback_interface, 1, callback_id);

    if (callback_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Frame_Callback *callback = memory_allocate(default_allocator, sizeof(Wayland_Frame_Callback));
    callback->resource               = callback_resource;

    wl_list_insert(surface->pending.frame_callbacks.prev, &callback->link);
    wl_resource_set_implementation(callback_resource, NULL, callback, wayland_frame_callback_destroy_handler);
}

static void wayland_surface_set_opaque_region_request(struct wl_client *client, struct wl_resource *resource, struct wl_resource *region_resource) {
    UNUSED(client);
    UNUSED(resource);
    UNUSED(region_resource);
}

static void wayland_surface_set_input_region_request(struct wl_client *client, struct wl_resource *resource, struct wl_resource *region_resource) {
    UNUSED(client);
    UNUSED(resource);
    UNUSED(region_resource);
}

static void wayland_surface_commit_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);

    Wayland_Surface *surface = wl_resource_get_user_data(resource);

    if (surface->xdg_surface != NULL) {
        bool attaching_non_null_buffer = surface->pending.has_new_buffer && surface->pending.buffer_resource != NULL;

        if (!wayland_xdg_surface_validate_commit(surface->xdg_surface, attaching_non_null_buffer)) {
            return;
        }
    }

    if (surface->pending.buffer_scale > 0) {
        surface->buffer_scale = surface->pending.buffer_scale;
    }

    if (surface->pending.has_new_buffer) {
        struct wl_resource *buffer_resource = surface->pending.buffer_resource;
        wayland_surface_clear_pending_buffer(&surface->pending);
        surface->pending.has_new_buffer = false;

        if (buffer_resource == NULL) {
            wayland_surface_release_current_buffer(surface);
            renderer_destroy_texture(&surface->texture);
            surface->width  = 0;
            surface->height = 0;
            surface->mapped = false;
        } else {
            struct wl_shm_buffer *shm_buffer = wl_shm_buffer_get(buffer_resource);

            if (shm_buffer != NULL) {
                wayland_surface_release_current_buffer(surface);

                wl_shm_buffer_begin_access(shm_buffer);
                int buffer_width  = wl_shm_buffer_get_width(shm_buffer);
                int buffer_height = wl_shm_buffer_get_height(shm_buffer);
                int buffer_stride = wl_shm_buffer_get_stride(shm_buffer);
                u32 buffer_format = wl_shm_buffer_get_format(shm_buffer);
                const void *pixels = wl_shm_buffer_get_data(shm_buffer);

                bool uploaded = renderer_upload_shm_texture(&surface->texture, pixels, buffer_width, buffer_height, buffer_stride, buffer_format);
                wl_shm_buffer_end_access(shm_buffer);

                wl_buffer_send_release(buffer_resource);

                if (uploaded) {
                    int scale       = MAX(1, surface->buffer_scale);
                    surface->width  = MAX(1, buffer_width / scale);
                    surface->height = MAX(1, buffer_height / scale);
                    surface->mapped = true;
                }
            } else {
                Wayland_Dmabuf_Buffer *dmabuf_buffer = wayland_dmabuf_buffer_from_resource(buffer_resource);

                if (dmabuf_buffer != NULL) {
                    Renderer_Texture next_texture = { 0 };
                    bool imported = renderer_import_dmabuf_texture(&next_texture, dmabuf_buffer);

                    if (imported) {
                        struct wl_resource *previous_buffer = surface->current_buffer_resource;
                        bool previous_was_dmabuf            = surface->current_buffer_is_dmabuf;

                        if (surface->has_current_buffer_destroy_listener) {
                            wl_list_remove(&surface->current_buffer_destroy_listener.link);
                            surface->has_current_buffer_destroy_listener = false;
                        }

                        renderer_destroy_texture(&surface->texture);
                        surface->texture                  = next_texture;
                        surface->current_buffer_resource  = buffer_resource;
                        surface->current_buffer_is_dmabuf = true;

                        surface->current_buffer_destroy_listener.notify = wayland_current_buffer_destroy_listener;
                        wl_resource_add_destroy_listener(buffer_resource, &surface->current_buffer_destroy_listener);
                        surface->has_current_buffer_destroy_listener = true;

                        if (previous_buffer != NULL && previous_buffer != buffer_resource && previous_was_dmabuf) {
                            wl_buffer_send_release(previous_buffer);
                        }

                        int scale       = MAX(1, surface->buffer_scale);
                        surface->width  = MAX(1, dmabuf_buffer->width / scale);
                        surface->height = MAX(1, dmabuf_buffer->height / scale);
                        surface->mapped = true;
                    } else {
                        wl_buffer_send_release(buffer_resource);
                    }
                } else {
                    wl_buffer_send_release(buffer_resource);
                }
            }
        }
    }

    surface->pending.has_damage = false;

    if (!wl_list_empty(&surface->pending.frame_callbacks)) {
        wl_list_insert_list(surface->active_frame_callbacks.prev, &surface->pending.frame_callbacks);
        wl_list_init(&surface->pending.frame_callbacks);
    }

    Wayland_Subsurface *subsurface = NULL;

    wl_list_for_each(subsurface, &surface->subsurfaces, link) {
        subsurface->position_x = subsurface->pending_position_x;
        subsurface->position_y = subsurface->pending_position_y;
    }

    if (surface->xdg_surface != NULL) {
        wayland_xdg_surface_handle_commit(surface->xdg_surface);
    }

    backend_schedule_all_outputs();
}

static void wayland_surface_set_buffer_transform_request(struct wl_client *client, struct wl_resource *resource, int32_t transform) {
    UNUSED(client);

    Wayland_Surface *surface = wl_resource_get_user_data(resource);
    surface->pending.buffer_transform = (u32)transform;
}

static void wayland_surface_set_buffer_scale_request(struct wl_client *client, struct wl_resource *resource, int32_t scale) {
    UNUSED(client);

    Wayland_Surface *surface = wl_resource_get_user_data(resource);
    surface->pending.buffer_scale = MAX(1, scale);
}

static void wayland_surface_damage_buffer_request(struct wl_client *client, struct wl_resource *resource, int32_t x, int32_t y, int32_t width, int32_t height) {
    UNUSED(client);
    UNUSED(x);
    UNUSED(y);
    UNUSED(width);
    UNUSED(height);

    Wayland_Surface *surface = wl_resource_get_user_data(resource);
    surface->pending.has_damage = true;
}

static void wayland_surface_offset_request(struct wl_client *client, struct wl_resource *resource, int32_t x, int32_t y) {
    UNUSED(client);

    Wayland_Surface *surface = wl_resource_get_user_data(resource);
    surface->pending.buffer_x = x;
    surface->pending.buffer_y = y;
}

static const struct wl_surface_interface wayland_surface_implementation = {
    .destroy              = wayland_surface_destroy_request,
    .attach               = wayland_surface_attach_request,
    .damage               = wayland_surface_damage_request,
    .frame                = wayland_surface_frame_request,
    .set_opaque_region    = wayland_surface_set_opaque_region_request,
    .set_input_region     = wayland_surface_set_input_region_request,
    .commit               = wayland_surface_commit_request,
    .set_buffer_transform = wayland_surface_set_buffer_transform_request,
    .set_buffer_scale     = wayland_surface_set_buffer_scale_request,
    .damage_buffer        = wayland_surface_damage_buffer_request,
    .offset               = wayland_surface_offset_request,
};

static void wayland_region_destroy_handler(struct wl_resource *resource) {
    Wayland_Region *region = wl_resource_get_user_data(resource);

    if (region == NULL) return;

    memory_free(default_allocator, region);
}

static void wayland_region_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_region_add_request(struct wl_client *client, struct wl_resource *resource, int32_t x, int32_t y, int32_t width, int32_t height) {
    UNUSED(client);

    Wayland_Region *region = wl_resource_get_user_data(resource);

    if (!region->has_bounds) {
        region->bounds = (Rectangle_Integer) { x, y, width, height };
        region->has_bounds = true;
    } else {
        int left   = MIN(region->bounds.x, x);
        int top    = MIN(region->bounds.y, y);
        int right  = MAX(region->bounds.x + region->bounds.width, x + width);
        int bottom = MAX(region->bounds.y + region->bounds.height, y + height);

        region->bounds = (Rectangle_Integer) { left, top, right - left, bottom - top };
    }
}

static void wayland_region_subtract_request(struct wl_client *client, struct wl_resource *resource, int32_t x, int32_t y, int32_t width, int32_t height) {
    UNUSED(client);
    UNUSED(resource);
    UNUSED(x);
    UNUSED(y);
    UNUSED(width);
    UNUSED(height);
}

static const struct wl_region_interface wayland_region_implementation = {
    .destroy  = wayland_region_destroy_request,
    .add      = wayland_region_add_request,
    .subtract = wayland_region_subtract_request,
};

static void wayland_compositor_create_surface_request(struct wl_client *client, struct wl_resource *resource, uint32_t surface_id) {
    uint32_t version                    = wl_resource_get_version(resource);
    struct wl_resource *surface_resource = wl_resource_create(client, &wl_surface_interface, version, surface_id);

    if (surface_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Surface *surface = memory_allocate(default_allocator, sizeof(Wayland_Surface));
    surface->resource        = surface_resource;
    surface->buffer_scale    = 1;
    surface->pending.buffer_scale = 1;

    wl_list_init(&surface->pending.frame_callbacks);
    wl_list_init(&surface->pending_frame_callbacks);
    wl_list_init(&surface->active_frame_callbacks);
    wl_list_init(&surface->subsurfaces);
    wl_list_insert(&wayland_state->surfaces, &surface->link);

    wl_resource_set_implementation(surface_resource, &wayland_surface_implementation, surface, wayland_surface_destroy_handler);
}

static void wayland_compositor_create_region_request(struct wl_client *client, struct wl_resource *resource, uint32_t region_id) {
    uint32_t version                   = wl_resource_get_version(resource);
    struct wl_resource *region_resource = wl_resource_create(client, &wl_region_interface, version, region_id);

    if (region_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Region *region = memory_allocate(default_allocator, sizeof(Wayland_Region));
    region->resource       = region_resource;

    wl_resource_set_implementation(region_resource, &wayland_region_implementation, region, wayland_region_destroy_handler);
}

static const struct wl_compositor_interface wayland_compositor_implementation = {
    .create_surface = wayland_compositor_create_surface_request,
    .create_region  = wayland_compositor_create_region_request,
};

static void wayland_compositor_bind(struct wl_client *client, void *data, uint32_t version, uint32_t id) {
    UNUSED(data);

    uint32_t bound_version       = MIN(version, 5U);
    struct wl_resource *resource = wl_resource_create(client, &wl_compositor_interface, bound_version, id);

    if (resource == NULL) {
        wl_client_post_no_memory(client);
        return;
    }

    wl_resource_set_implementation(resource, &wayland_compositor_implementation, NULL, NULL);
}

static void wayland_subsurface_destroy_handler(struct wl_resource *resource) {
    Wayland_Subsurface *subsurface = wl_resource_get_user_data(resource);

    if (subsurface == NULL) return;

    if (subsurface->surface != NULL) {
        subsurface->surface->subsurface_data = NULL;
    }

    wl_list_remove(&subsurface->link);
    memory_free(default_allocator, subsurface);
}

static void wayland_subsurface_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_subsurface_set_position_request(struct wl_client *client, struct wl_resource *resource, int32_t x, int32_t y) {
    UNUSED(client);

    Wayland_Subsurface *subsurface = wl_resource_get_user_data(resource);
    subsurface->pending_position_x = x;
    subsurface->pending_position_y = y;
}

static void wayland_subsurface_place_above_request(struct wl_client *client, struct wl_resource *resource, struct wl_resource *sibling_resource) {
    UNUSED(client);
    UNUSED(sibling_resource);

    Wayland_Subsurface *subsurface = wl_resource_get_user_data(resource);

    if (subsurface->parent == NULL) return;

    wl_list_remove(&subsurface->link);
    wl_list_insert(subsurface->parent->subsurfaces.prev, &subsurface->link);
}

static void wayland_subsurface_place_below_request(struct wl_client *client, struct wl_resource *resource, struct wl_resource *sibling_resource) {
    UNUSED(client);
    UNUSED(sibling_resource);

    Wayland_Subsurface *subsurface = wl_resource_get_user_data(resource);

    if (subsurface->parent == NULL) return;

    wl_list_remove(&subsurface->link);
    wl_list_insert(&subsurface->parent->subsurfaces, &subsurface->link);
}

static void wayland_subsurface_set_sync_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);

    Wayland_Subsurface *subsurface = wl_resource_get_user_data(resource);
    subsurface->synchronized       = true;
}

static void wayland_subsurface_set_desync_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);

    Wayland_Subsurface *subsurface = wl_resource_get_user_data(resource);
    subsurface->synchronized       = false;
}

static const struct wl_subsurface_interface wayland_subsurface_implementation = {
    .destroy      = wayland_subsurface_destroy_request,
    .set_position = wayland_subsurface_set_position_request,
    .place_above  = wayland_subsurface_place_above_request,
    .place_below  = wayland_subsurface_place_below_request,
    .set_sync     = wayland_subsurface_set_sync_request,
    .set_desync   = wayland_subsurface_set_desync_request,
};

static void wayland_subcompositor_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_subcompositor_get_subsurface_request(struct wl_client *client, struct wl_resource *resource, uint32_t subsurface_id, struct wl_resource *surface_resource, struct wl_resource *parent_resource) {
    Wayland_Surface *surface = wl_resource_get_user_data(surface_resource);
    Wayland_Surface *parent  = wl_resource_get_user_data(parent_resource);

    if (surface == NULL || parent == NULL || surface == parent) {
        wl_resource_post_error(resource, WL_SUBCOMPOSITOR_ERROR_BAD_SURFACE, "invalid subsurface");
        return;
    }

    struct wl_resource *subsurface_resource = wl_resource_create(client, &wl_subsurface_interface, 1, subsurface_id);

    if (subsurface_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Subsurface *subsurface = memory_allocate(default_allocator, sizeof(Wayland_Subsurface));
    subsurface->resource           = subsurface_resource;
    subsurface->surface            = surface;
    subsurface->parent             = parent;
    subsurface->synchronized       = true;

    surface->role            = WAYLAND_SURFACE_ROLE_SUBSURFACE;
    surface->subsurface_data = subsurface;

    wl_list_insert(parent->subsurfaces.prev, &subsurface->link);
    wl_resource_set_implementation(subsurface_resource, &wayland_subsurface_implementation, subsurface, wayland_subsurface_destroy_handler);
}

static const struct wl_subcompositor_interface wayland_subcompositor_implementation = {
    .destroy        = wayland_subcompositor_destroy_request,
    .get_subsurface = wayland_subcompositor_get_subsurface_request,
};

static void wayland_subcompositor_bind(struct wl_client *client, void *data, uint32_t version, uint32_t id) {
    UNUSED(data);

    uint32_t bound_version       = MIN(version, 1U);
    struct wl_resource *resource = wl_resource_create(client, &wl_subcompositor_interface, bound_version, id);

    if (resource == NULL) {
        wl_client_post_no_memory(client);
        return;
    }

    wl_resource_set_implementation(resource, &wayland_subcompositor_implementation, NULL, NULL);
}

void wayland_send_frame_callbacks(u32 time_milliseconds) {
    Wayland_Surface *surface = NULL;

    wl_list_for_each(surface, &wayland_state->surfaces, link) {
        Wayland_Frame_Callback *callback = NULL;
        Wayland_Frame_Callback *temporary_callback = NULL;

        wl_list_for_each_safe(callback, temporary_callback, &surface->active_frame_callbacks, link) {
            wl_callback_send_done(callback->resource, time_milliseconds);
            wl_resource_destroy(callback->resource);
        }
    }
}

bool wayland_compositor_initialize(void) {
    wl_display_init_shm(wayland_state->display);

    wayland_state->compositor_global    = wl_global_create(wayland_state->display, &wl_compositor_interface, 5, NULL, wayland_compositor_bind);
    wayland_state->subcompositor_global = wl_global_create(wayland_state->display, &wl_subcompositor_interface, 1, NULL, wayland_subcompositor_bind);

    return wayland_state->compositor_global != NULL && wayland_state->subcompositor_global != NULL;
}

void wayland_compositor_shutdown(void) {
    if (wayland_state->compositor_global != NULL) {
        wl_global_destroy(wayland_state->compositor_global);
        wayland_state->compositor_global = NULL;
    }

    if (wayland_state->subcompositor_global != NULL) {
        wl_global_destroy(wayland_state->subcompositor_global);
        wayland_state->subcompositor_global = NULL;
    }
}
