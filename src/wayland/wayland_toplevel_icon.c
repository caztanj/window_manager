static Wayland_Xdg_Toplevel_Icon_Data *wayland_toplevel_icon_data_retain(Wayland_Xdg_Toplevel_Icon_Data *icon_data) {
    if (icon_data == NULL) return NULL;

    icon_data->reference_count += 1;
    return icon_data;
}

void wayland_toplevel_icon_data_release(Wayland_Xdg_Toplevel_Icon_Data *icon_data) {
    if (icon_data == NULL) return;

    icon_data->reference_count -= 1;

    if (icon_data->reference_count > 0) return;

    if (icon_data->buffers != NULL) {
        for (int i = 0; i < icon_data->buffer_count; i++) {
            if (icon_data->buffers[i].rgba_pixels != NULL) {
                memory_free(default_allocator, icon_data->buffers[i].rgba_pixels);
            }
        }

        memory_free(default_allocator, icon_data->buffers);
    }

    memory_free(default_allocator, icon_data);
}

void wayland_toplevel_icon_commit_for_toplevel(Wayland_Xdg_Toplevel *toplevel) {
    if (toplevel == NULL || !toplevel->has_pending_icon) return;

    wayland_toplevel_icon_data_release(toplevel->current_icon);
    toplevel->current_icon     = toplevel->pending_icon;
    toplevel->pending_icon     = NULL;
    toplevel->has_pending_icon = false;
}

void wayland_toplevel_icon_clear_for_toplevel(Wayland_Xdg_Toplevel *toplevel) {
    if (toplevel == NULL) return;

    wayland_toplevel_icon_data_release(toplevel->pending_icon);
    wayland_toplevel_icon_data_release(toplevel->current_icon);
    toplevel->pending_icon     = NULL;
    toplevel->current_icon     = NULL;
    toplevel->has_pending_icon = false;
}

const Wayland_Xdg_Toplevel_Icon_Data *wayland_toplevel_icon_get_for_window(const Managed_Window *window) {
    if (window == NULL || window->toplevel == NULL) return NULL;

    return window->toplevel->current_icon;
}

const Wayland_Xdg_Toplevel_Icon_Buffer *wayland_toplevel_icon_select_best_buffer(const Wayland_Xdg_Toplevel_Icon_Data *icon_data, int preferred_logical_size, int preferred_scale) {
    if (icon_data == NULL || icon_data->buffer_count <= 0 || icon_data->buffers == NULL) {
        return NULL;
    }

    int target_scale      = MAX(1, preferred_scale);
    int target_pixel_size = MAX(1, preferred_logical_size) * target_scale;

    const Wayland_Xdg_Toplevel_Icon_Buffer *smallest_larger = NULL;
    const Wayland_Xdg_Toplevel_Icon_Buffer *largest         = NULL;

    for (int i = 0; i < icon_data->buffer_count; i++) {
        const Wayland_Xdg_Toplevel_Icon_Buffer *candidate = &icon_data->buffers[i];

        if (candidate->logical_size == preferred_logical_size && candidate->scale == target_scale) {
            return candidate;
        }

        if (candidate->pixel_size >= target_pixel_size) {
            if (smallest_larger == NULL || candidate->pixel_size < smallest_larger->pixel_size) {
                smallest_larger = candidate;
            }
        }

        if (largest == NULL || candidate->pixel_size > largest->pixel_size) {
            largest = candidate;
        }
    }

    return (smallest_larger != NULL) ? smallest_larger : largest;
}

static bool wayland_toplevel_icon_copy_shm_rgba(struct wl_shm_buffer *shm_buffer, int pixel_size, u8 **output_pixels) {
    if (shm_buffer == NULL || pixel_size <= 0 || output_pixels == NULL) return false;

    u32 format = wl_shm_buffer_get_format(shm_buffer);

    if (format != WL_SHM_FORMAT_ARGB8888 &&
        format != WL_SHM_FORMAT_XRGB8888 &&
        format != WL_SHM_FORMAT_ABGR8888 &&
        format != WL_SHM_FORMAT_XBGR8888) {
        return false;
    }

    int stride = wl_shm_buffer_get_stride(shm_buffer);

    if (stride < pixel_size * 4) return false;

    size_t total_bytes = (size_t)pixel_size * (size_t)pixel_size * 4U;
    u8 *rgba_pixels    = memory_allocate_uninitialized(default_allocator, (s64)total_bytes);

    if (rgba_pixels == NULL) return false;

    wl_shm_buffer_begin_access(shm_buffer);

    const u8 *source_bytes = wl_shm_buffer_get_data(shm_buffer);

    if (source_bytes == NULL) {
        wl_shm_buffer_end_access(shm_buffer);
        memory_free(default_allocator, rgba_pixels);
        return false;
    }

    for (int y = 0; y < pixel_size; y++) {
        const u32 *source_row = (const u32 *)(source_bytes + (size_t)y * (size_t)stride);
        u8 *destination_row   = rgba_pixels + (size_t)y * (size_t)pixel_size * 4U;

        for (int x = 0; x < pixel_size; x++) {
            u32 pixel = source_row[x];
            u8 *out   = destination_row + (size_t)x * 4U;

            if (format == WL_SHM_FORMAT_ARGB8888) {
                out[0] = (u8)((pixel >> 16) & 0xFFU);
                out[1] = (u8)((pixel >> 8) & 0xFFU);
                out[2] = (u8)(pixel & 0xFFU);
                out[3] = (u8)((pixel >> 24) & 0xFFU);
            } else if (format == WL_SHM_FORMAT_XRGB8888) {
                out[0] = (u8)((pixel >> 16) & 0xFFU);
                out[1] = (u8)((pixel >> 8) & 0xFFU);
                out[2] = (u8)(pixel & 0xFFU);
                out[3] = 0xFFU;
            } else if (format == WL_SHM_FORMAT_ABGR8888) {
                out[0] = (u8)(pixel & 0xFFU);
                out[1] = (u8)((pixel >> 8) & 0xFFU);
                out[2] = (u8)((pixel >> 16) & 0xFFU);
                out[3] = (u8)((pixel >> 24) & 0xFFU);
            } else {
                out[0] = (u8)(pixel & 0xFFU);
                out[1] = (u8)((pixel >> 8) & 0xFFU);
                out[2] = (u8)((pixel >> 16) & 0xFFU);
                out[3] = 0xFFU;
            }
        }
    }

    wl_shm_buffer_end_access(shm_buffer);

    *output_pixels = rgba_pixels;
    return true;
}

static void wayland_toplevel_icon_pending_buffer_free(Wayland_Xdg_Toplevel_Icon_Pending_Buffer *entry) {
    if (entry == NULL) return;

    if (entry->buffer_resource != NULL) {
        wl_list_remove(&entry->buffer_destroy_listener.link);
        entry->buffer_resource = NULL;
    }

    if (entry->rgba_pixels != NULL) {
        memory_free(default_allocator, entry->rgba_pixels);
        entry->rgba_pixels = NULL;
    }

    wl_list_remove(&entry->link);
    memory_free(default_allocator, entry);
}

static void wayland_toplevel_icon_buffer_destroy_handler(struct wl_listener *listener, void *data) {
    UNUSED(data);

    Wayland_Xdg_Toplevel_Icon_Pending_Buffer *entry = wl_container_of(listener, entry, buffer_destroy_listener);

    wl_list_remove(&entry->buffer_destroy_listener.link);
    entry->buffer_resource = NULL;

    if (entry->icon != NULL && entry->icon->resource != NULL) {
        wl_resource_post_error(entry->icon->resource, XDG_TOPLEVEL_ICON_V1_ERROR_NO_BUFFER, "wl_buffer destroyed before xdg_toplevel_icon_v1");
    }
}

static Wayland_Xdg_Toplevel_Icon_Data *wayland_toplevel_icon_freeze_data(Wayland_Xdg_Toplevel_Icon *icon) {
    if (icon == NULL) return NULL;

    icon->immutable = true;

    if (icon->frozen_data != NULL) {
        return icon->frozen_data;
    }

    if (!icon->has_name && icon->pending_buffer_count == 0) {
        return NULL;
    }

    Wayland_Xdg_Toplevel_Icon_Data *icon_data = memory_allocate(default_allocator, sizeof(Wayland_Xdg_Toplevel_Icon_Data));
    icon_data->reference_count                = 1;
    icon_data->has_name                       = icon->has_name;

    if (icon->has_name) {
        memcpy(icon_data->name, icon->name, sizeof(icon_data->name));
    }

    if (icon->pending_buffer_count > 0) {
        icon_data->buffers      = memory_allocate(default_allocator, (s64)icon->pending_buffer_count * (s64)sizeof(Wayland_Xdg_Toplevel_Icon_Buffer));
        icon_data->buffer_count = 0;

        Wayland_Xdg_Toplevel_Icon_Pending_Buffer *entry = NULL;

        wl_list_for_each(entry, &icon->pending_buffers, link) {
            size_t total_bytes = (size_t)entry->pixel_size * (size_t)entry->pixel_size * 4U;
            u8 *copied_pixels  = memory_allocate_uninitialized(default_allocator, (s64)total_bytes);
            memcpy(copied_pixels, entry->rgba_pixels, total_bytes);

            icon_data->buffers[icon_data->buffer_count++] = (Wayland_Xdg_Toplevel_Icon_Buffer) {
                .logical_size = entry->logical_size,
                .pixel_size   = entry->pixel_size,
                .scale        = entry->scale,
                .rgba_pixels  = copied_pixels,
            };
        }
    }

    icon->frozen_data = icon_data;
    return icon_data;
}

static void wayland_toplevel_icon_destroy_handler(struct wl_resource *resource) {
    Wayland_Xdg_Toplevel_Icon *icon = wl_resource_get_user_data(resource);

    if (icon == NULL) return;

    Wayland_Xdg_Toplevel_Icon_Pending_Buffer *entry = NULL;
    Wayland_Xdg_Toplevel_Icon_Pending_Buffer *next  = NULL;

    wl_list_for_each_safe(entry, next, &icon->pending_buffers, link) {
        wayland_toplevel_icon_pending_buffer_free(entry);
    }

    wayland_toplevel_icon_data_release(icon->frozen_data);
    icon->frozen_data = NULL;

    wl_list_remove(&icon->link);
    memory_free(default_allocator, icon);
}

static void wayland_toplevel_icon_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_toplevel_icon_set_name_request(struct wl_client *client, struct wl_resource *resource, const char *icon_name) {
    UNUSED(client);

    Wayland_Xdg_Toplevel_Icon *icon = wl_resource_get_user_data(resource);

    if (icon == NULL) return;

    if (icon->immutable) {
        wl_resource_post_error(resource, XDG_TOPLEVEL_ICON_V1_ERROR_IMMUTABLE, "cannot modify an immutable xdg_toplevel_icon_v1");
        return;
    }

    if (icon_name == NULL || icon_name[0] == '\0') {
        icon->name[0]  = '\0';
        icon->has_name = false;
        return;
    }

    cstring_copy_sanitized_utf8(icon->name, sizeof(icon->name), icon_name, strlen(icon_name));
    icon->has_name = (icon->name[0] != '\0');
}

static void wayland_toplevel_icon_add_buffer_request(struct wl_client *client, struct wl_resource *resource, struct wl_resource *buffer_resource, int32_t scale) {
    UNUSED(client);

    Wayland_Xdg_Toplevel_Icon *icon = wl_resource_get_user_data(resource);

    if (icon == NULL) return;

    if (icon->immutable) {
        wl_resource_post_error(resource, XDG_TOPLEVEL_ICON_V1_ERROR_IMMUTABLE, "cannot modify an immutable xdg_toplevel_icon_v1");
        return;
    }

    if (buffer_resource == NULL || scale <= 0) {
        wl_resource_post_error(resource, XDG_TOPLEVEL_ICON_V1_ERROR_INVALID_BUFFER, "invalid icon buffer or scale");
        return;
    }

    struct wl_shm_buffer *shm_buffer = wl_shm_buffer_get(buffer_resource);

    if (shm_buffer == NULL) {
        wl_resource_post_error(resource, XDG_TOPLEVEL_ICON_V1_ERROR_INVALID_BUFFER, "icon buffer must be backed by wl_shm");
        return;
    }

    int width  = wl_shm_buffer_get_width(shm_buffer);
    int height = wl_shm_buffer_get_height(shm_buffer);

    if (width <= 0 || height <= 0 || width != height ||
        width > MAXIMUM_TOPLEVEL_ICON_PIXEL_DIMENSION ||
        (width % scale) != 0) {
        wl_resource_post_error(resource, XDG_TOPLEVEL_ICON_V1_ERROR_INVALID_BUFFER, "icon buffer must be square and divisible by scale");
        return;
    }

    u8 *rgba_pixels = NULL;

    if (!wayland_toplevel_icon_copy_shm_rgba(shm_buffer, width, &rgba_pixels)) {
        wl_resource_post_error(resource, XDG_TOPLEVEL_ICON_V1_ERROR_INVALID_BUFFER, "unsupported icon buffer pixel format");
        return;
    }

    int logical_size = width / scale;

    Wayland_Xdg_Toplevel_Icon_Pending_Buffer *existing      = NULL;
    Wayland_Xdg_Toplevel_Icon_Pending_Buffer *next_existing = NULL;

    wl_list_for_each_safe(existing, next_existing, &icon->pending_buffers, link) {
        if (existing->logical_size == logical_size && existing->scale == scale) {
            wayland_toplevel_icon_pending_buffer_free(existing);
            icon->pending_buffer_count -= 1;
        }
    }

    if (icon->pending_buffer_count >= MAXIMUM_TOPLEVEL_ICON_BUFFERS) {
        memory_free(default_allocator, rgba_pixels);
        wl_resource_post_error(resource, XDG_TOPLEVEL_ICON_V1_ERROR_INVALID_BUFFER, "too many icon buffers attached");
        return;
    }

    Wayland_Xdg_Toplevel_Icon_Pending_Buffer *entry = memory_allocate(default_allocator, sizeof(Wayland_Xdg_Toplevel_Icon_Pending_Buffer));
    entry->icon                                     = icon;
    entry->buffer_resource                          = buffer_resource;
    entry->logical_size                             = logical_size;
    entry->pixel_size                               = width;
    entry->scale                                    = scale;
    entry->rgba_pixels                              = rgba_pixels;
    entry->buffer_destroy_listener.notify           = wayland_toplevel_icon_buffer_destroy_handler;

    wl_resource_add_destroy_listener(buffer_resource, &entry->buffer_destroy_listener);
    wl_list_insert(&icon->pending_buffers, &entry->link);
    icon->pending_buffer_count += 1;
}

static const struct xdg_toplevel_icon_v1_interface wayland_toplevel_icon_implementation = {
    .destroy    = wayland_toplevel_icon_destroy_request,
    .set_name   = wayland_toplevel_icon_set_name_request,
    .add_buffer = wayland_toplevel_icon_add_buffer_request,
};

static void wayland_toplevel_icon_manager_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_toplevel_icon_manager_create_icon_request(struct wl_client *client, struct wl_resource *resource, uint32_t icon_identifier) {
    uint32_t version                  = wl_resource_get_version(resource);
    struct wl_resource *icon_resource = wl_resource_create(client, &xdg_toplevel_icon_v1_interface, version, icon_identifier);

    if (icon_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Xdg_Toplevel_Icon *icon = memory_allocate(default_allocator, sizeof(Wayland_Xdg_Toplevel_Icon));
    icon->resource                  = icon_resource;
    wl_list_init(&icon->pending_buffers);

    wl_list_insert(&wayland_state->toplevel_icons, &icon->link);
    wl_resource_set_implementation(icon_resource, &wayland_toplevel_icon_implementation, icon, wayland_toplevel_icon_destroy_handler);
}

static void wayland_toplevel_icon_manager_set_icon_request(struct wl_client *client, struct wl_resource *resource, struct wl_resource *toplevel_resource, struct wl_resource *icon_resource) {
    UNUSED(client);
    UNUSED(resource);

    Wayland_Xdg_Toplevel *toplevel = (toplevel_resource != NULL) ? wl_resource_get_user_data(toplevel_resource) : NULL;

    if (toplevel == NULL) return;

    Wayland_Xdg_Toplevel_Icon *icon = (icon_resource != NULL) ? wl_resource_get_user_data(icon_resource) : NULL;

    wayland_toplevel_icon_data_release(toplevel->pending_icon);

    if (icon != NULL) {
        Wayland_Xdg_Toplevel_Icon_Data *frozen = wayland_toplevel_icon_freeze_data(icon);
        toplevel->pending_icon                 = wayland_toplevel_icon_data_retain(frozen);
    } else {
        toplevel->pending_icon = NULL;
    }

    toplevel->has_pending_icon = true;
}

static const struct xdg_toplevel_icon_manager_v1_interface wayland_toplevel_icon_manager_implementation = {
    .destroy     = wayland_toplevel_icon_manager_destroy_request,
    .create_icon = wayland_toplevel_icon_manager_create_icon_request,
    .set_icon    = wayland_toplevel_icon_manager_set_icon_request,
};

static void wayland_toplevel_icon_manager_bind(struct wl_client *client, void *data, uint32_t version, uint32_t identifier) {
    UNUSED(data);

    uint32_t bound_version       = MIN(version, 1U);
    struct wl_resource *resource = wl_resource_create(client, &xdg_toplevel_icon_manager_v1_interface, bound_version, identifier);

    if (resource == NULL) {
        wl_client_post_no_memory(client);
        return;
    }

    wl_resource_set_implementation(resource, &wayland_toplevel_icon_manager_implementation, NULL, NULL);

    static const int preferred_icon_sizes[] = { 16, 24, 32, 48, 64 };

    for (size_t i = 0; i < sizeof(preferred_icon_sizes) / sizeof(preferred_icon_sizes[0]); i++) {
        xdg_toplevel_icon_manager_v1_send_icon_size(resource, preferred_icon_sizes[i]);
    }

    xdg_toplevel_icon_manager_v1_send_done(resource);
}

bool wayland_toplevel_icon_initialize(void) {
    if (wayland_state->display == NULL) return false;

    wayland_state->xdg_toplevel_icon_manager_global = wl_global_create(wayland_state->display,
                                                                       &xdg_toplevel_icon_manager_v1_interface,
                                                                       1,
                                                                       NULL,
                                                                       wayland_toplevel_icon_manager_bind);
    return wayland_state->xdg_toplevel_icon_manager_global != NULL;
}

void wayland_toplevel_icon_shutdown(void) {
    if (wayland_state == NULL) return;

    if (wayland_state->xdg_toplevel_icon_manager_global != NULL) {
        wl_global_destroy(wayland_state->xdg_toplevel_icon_manager_global);
        wayland_state->xdg_toplevel_icon_manager_global = NULL;
    }
}
