#include <sys/stat.h>

typedef struct dmabuf_format_table_entry {
    u32 format;
    u32 padding;
    u64 modifier;
} Dmabuf_Format_Table_Entry;

static void wayland_dmabuf_buffer_destroy(struct wl_resource *resource) {
    Wayland_Dmabuf_Buffer *buffer = wl_resource_get_user_data(resource);

    if (buffer == NULL) return;

    for (int i = 0; i < MAXIMUM_DMABUF_PLANES; i++) {
        if (buffer->has_plane[i] && buffer->file_descriptors[i] >= 0) {
            close(buffer->file_descriptors[i]);
            buffer->file_descriptors[i] = -1;
        }
    }

    memory_free(default_allocator, buffer);
}

static void wayland_dmabuf_wl_buffer_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static const struct wl_buffer_interface wayland_dmabuf_wl_buffer_implementation = {
    .destroy = wayland_dmabuf_wl_buffer_destroy_request,
};

Wayland_Dmabuf_Buffer *wayland_dmabuf_buffer_from_resource(struct wl_resource *resource) {
    if (resource == NULL) return NULL;

    if (!wl_resource_instance_of(resource, &wl_buffer_interface, &wayland_dmabuf_wl_buffer_implementation)) {
        return NULL;
    }

    return wl_resource_get_user_data(resource);
}

static void wayland_dmabuf_params_destroy_handler(struct wl_resource *resource) {
    Wayland_Dmabuf_Params *parameters = wl_resource_get_user_data(resource);

    if (parameters == NULL) return;

    for (int i = 0; i < MAXIMUM_DMABUF_PLANES; i++) {
        if (parameters->has_plane[i] && parameters->file_descriptors[i] >= 0) {
            close(parameters->file_descriptors[i]);
            parameters->file_descriptors[i] = -1;
        }
    }

    memory_free(default_allocator, parameters);
}

static void wayland_dmabuf_params_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static bool wayland_dmabuf_is_format_modifier_supported(u32 format, u64 modifier) {
    for (int i = 0; i < wayland_state->dmabuf_formats.count; i++) {
        Dmabuf_Format_Modifier entry = wayland_state->dmabuf_formats.data[i];

        if (entry.format == format && entry.modifier == modifier) {
            return true;
        }
    }

    return false;
}

static void wayland_dmabuf_params_add_request(struct wl_client *client, struct wl_resource *resource, int32_t file_descriptor, uint32_t plane_index, uint32_t offset, uint32_t stride, uint32_t modifier_high, uint32_t modifier_low) {
    UNUSED(client);

    Wayland_Dmabuf_Params *parameters = wl_resource_get_user_data(resource);

    if (parameters->used) {
        close(file_descriptor);
        wl_resource_post_error(resource, ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_ALREADY_USED, "params already used");
        return;
    }

    if (plane_index >= MAXIMUM_DMABUF_PLANES) {
        close(file_descriptor);
        wl_resource_post_error(resource, ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_PLANE_IDX, "plane index out of bounds");
        return;
    }

    if (parameters->has_plane[plane_index]) {
        close(file_descriptor);
        wl_resource_post_error(resource, ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_PLANE_SET, "plane already set");
        return;
    }

    parameters->file_descriptors[plane_index] = file_descriptor;
    parameters->offsets[plane_index]          = offset;
    parameters->strides[plane_index]          = stride;
    parameters->modifiers[plane_index]        = ((u64)modifier_high << 32) | (u64)modifier_low;
    parameters->has_plane[plane_index]        = true;
}

static bool wayland_dmabuf_validate_params(struct wl_resource *resource, Wayland_Dmabuf_Params *parameters, int32_t width, int32_t height, uint32_t format, int *output_plane_count) {
    uint32_t version = wl_resource_get_version(resource);
    int plane_count  = 0;

    for (int i = 0; i < MAXIMUM_DMABUF_PLANES; i++) {
        if (parameters->has_plane[i]) {
            if (i != plane_count) {
                wl_resource_post_error(resource, ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_INCOMPLETE, "missing dmabuf plane before index %d", i);
                return false;
            }

            plane_count += 1;
        }
    }

    if (plane_count <= 0) {
        wl_resource_post_error(resource, ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_INCOMPLETE, "no dmabuf planes added");
        return false;
    }

    if (width <= 0 || height <= 0) {
        wl_resource_post_error(resource, ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_INVALID_DIMENSIONS, "invalid dmabuf dimensions %dx%d", width, height);
        return false;
    }

    u64 primary_modifier = parameters->modifiers[0];

    if (version >= 5) {
        for (int i = 1; i < plane_count; i++) {
            if (parameters->modifiers[i] != primary_modifier) {
                wl_resource_post_error(resource, ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_INVALID_FORMAT, "dmabuf planes must share the same modifier");
                return false;
            }
        }
    }

    if (version >= 4 && !wayland_dmabuf_is_format_modifier_supported(format, primary_modifier)) {
        wl_resource_post_error(resource, ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_INVALID_FORMAT, "unsupported dmabuf format and modifier");
        return false;
    }

    for (int i = 0; i < plane_count; i++) {
        if (parameters->strides[i] == 0) {
            wl_resource_post_error(resource, ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_OUT_OF_BOUNDS, "dmabuf plane %d has zero stride", i);
            return false;
        }

        off_t file_size = lseek(parameters->file_descriptors[i], 0, SEEK_END);

        if (file_size >= 0) {
            u64 file_size_bytes = (u64)file_size;
            u64 offset          = (u64)parameters->offsets[i];
            u64 stride          = (u64)parameters->strides[i];

            if (offset + stride > file_size_bytes) {
                wl_resource_post_error(resource, ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_OUT_OF_BOUNDS, "dmabuf plane %d exceeds buffer bounds", i);
                return false;
            }

            if (i == 0 && (primary_modifier == DRM_FORMAT_MOD_LINEAR || primary_modifier == DRM_FORMAT_MOD_INVALID)) {
                u64 plane_bytes = stride * (u64)height;

                if (offset > UINT64_MAX - plane_bytes || offset + plane_bytes > file_size_bytes) {
                    wl_resource_post_error(resource, ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_OUT_OF_BOUNDS, "dmabuf plane 0 exceeds buffer bounds");
                    return false;
                }
            }
        }
    }

    *output_plane_count = plane_count;
    return true;
}

static Wayland_Dmabuf_Buffer *wayland_dmabuf_build_buffer_from_params(struct wl_client *client, Wayland_Dmabuf_Params *parameters, int plane_count, int32_t width, int32_t height, uint32_t format, uint32_t flags, uint32_t buffer_id) {
    Wayland_Dmabuf_Buffer *buffer = memory_allocate(default_allocator, sizeof(Wayland_Dmabuf_Buffer));

    buffer->width       = width;
    buffer->height      = height;
    buffer->format      = format;
    buffer->flags       = flags;
    buffer->plane_count = plane_count;

    for (int i = 0; i < MAXIMUM_DMABUF_PLANES; i++) {
        buffer->file_descriptors[i] = -1;
    }

    for (int i = 0; i < plane_count; i++) {
        buffer->file_descriptors[i]       = parameters->file_descriptors[i];
        buffer->offsets[i]                = parameters->offsets[i];
        buffer->strides[i]                = parameters->strides[i];
        buffer->modifiers[i]              = parameters->modifiers[i];
        buffer->has_plane[i]              = true;
        parameters->file_descriptors[i]   = -1;
        parameters->has_plane[i]          = false;
    }

    struct wl_resource *buffer_resource = wl_resource_create(client, &wl_buffer_interface, 1, buffer_id);

    if (buffer_resource == NULL) {
        for (int i = 0; i < plane_count; i++) {
            if (buffer->file_descriptors[i] >= 0) close(buffer->file_descriptors[i]);
        }

        memory_free(default_allocator, buffer);
        return NULL;
    }

    buffer->resource = buffer_resource;
    wl_resource_set_implementation(buffer_resource, &wayland_dmabuf_wl_buffer_implementation, buffer, wayland_dmabuf_buffer_destroy);

    return buffer;
}

static void wayland_dmabuf_params_create_request(struct wl_client *client, struct wl_resource *resource, int32_t width, int32_t height, uint32_t format, uint32_t flags) {
    Wayland_Dmabuf_Params *parameters = wl_resource_get_user_data(resource);

    if (parameters->used) {
        wl_resource_post_error(resource, ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_ALREADY_USED, "params already used");
        return;
    }

    parameters->used = true;

    int plane_count = 0;

    if (!wayland_dmabuf_validate_params(resource, parameters, width, height, format, &plane_count)) {
        return;
    }

    if ((flags & ZWP_LINUX_BUFFER_PARAMS_V1_FLAGS_INTERLACED) != 0) {
        zwp_linux_buffer_params_v1_send_failed(resource);
        return;
    }

    Wayland_Dmabuf_Buffer *buffer = wayland_dmabuf_build_buffer_from_params(client, parameters, plane_count, width, height, format, flags, 0);

    if (buffer == NULL) {
        zwp_linux_buffer_params_v1_send_failed(resource);
        return;
    }

    zwp_linux_buffer_params_v1_send_created(resource, buffer->resource);
}

static void wayland_dmabuf_params_create_immed_request(struct wl_client *client, struct wl_resource *resource, uint32_t buffer_id, int32_t width, int32_t height, uint32_t format, uint32_t flags) {
    Wayland_Dmabuf_Params *parameters = wl_resource_get_user_data(resource);

    if (parameters->used) {
        wl_resource_post_error(resource, ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_ALREADY_USED, "params already used");
        return;
    }

    parameters->used = true;

    int plane_count = 0;

    if (!wayland_dmabuf_validate_params(resource, parameters, width, height, format, &plane_count)) {
        return;
    }

    if ((flags & ZWP_LINUX_BUFFER_PARAMS_V1_FLAGS_INTERLACED) != 0) {
        wl_resource_post_error(resource, ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_INVALID_WL_BUFFER, "interlaced dmabuf buffers are not supported");
        return;
    }

    Wayland_Dmabuf_Buffer *buffer = wayland_dmabuf_build_buffer_from_params(client, parameters, plane_count, width, height, format, flags, buffer_id);

    if (buffer == NULL) {
        wl_resource_post_error(resource, ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_INVALID_WL_BUFFER, "failed to create dmabuf wl_buffer");
    }
}

static const struct zwp_linux_buffer_params_v1_interface wayland_dmabuf_params_implementation = {
    .destroy      = wayland_dmabuf_params_destroy_request,
    .add          = wayland_dmabuf_params_add_request,
    .create       = wayland_dmabuf_params_create_request,
    .create_immed = wayland_dmabuf_params_create_immed_request,
};

static void wayland_dmabuf_feedback_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static const struct zwp_linux_dmabuf_feedback_v1_interface wayland_dmabuf_feedback_implementation = {
    .destroy = wayland_dmabuf_feedback_destroy_request,
};

static void wayland_dmabuf_send_feedback(struct wl_resource *feedback_resource) {
    if (wayland_state->dmabuf_format_table_file_descriptor < 0 || wayland_state->dmabuf_formats.count <= 0) {
        zwp_linux_dmabuf_feedback_v1_send_done(feedback_resource);
        return;
    }

    dev_t device_id = (dev_t)wayland_state->dmabuf_main_device_id;
    struct wl_array device_array;

    wl_array_init(&device_array);
    dev_t *device_slot = wl_array_add(&device_array, sizeof(dev_t));

    if (device_slot != NULL) {
        *device_slot = device_id;
        zwp_linux_dmabuf_feedback_v1_send_main_device(feedback_resource, &device_array);
    }

    zwp_linux_dmabuf_feedback_v1_send_format_table(feedback_resource, wayland_state->dmabuf_format_table_file_descriptor, (uint32_t)wayland_state->dmabuf_format_table_size);

    if (device_slot != NULL) {
        zwp_linux_dmabuf_feedback_v1_send_tranche_target_device(feedback_resource, &device_array);
    }

    struct wl_array indices_array;
    wl_array_init(&indices_array);

    int count = MIN(wayland_state->dmabuf_formats.count, 65535);
    u16 *indices = wl_array_add(&indices_array, (size_t)count * sizeof(u16));

    if (indices != NULL) {
        for (int i = 0; i < count; i++) {
            indices[i] = (u16)i;
        }

        zwp_linux_dmabuf_feedback_v1_send_tranche_formats(feedback_resource, &indices_array);
    }

    zwp_linux_dmabuf_feedback_v1_send_tranche_flags(feedback_resource, 0);
    zwp_linux_dmabuf_feedback_v1_send_tranche_done(feedback_resource);
    zwp_linux_dmabuf_feedback_v1_send_done(feedback_resource);

    wl_array_release(&indices_array);
    wl_array_release(&device_array);
}

static void wayland_dmabuf_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_dmabuf_create_params_request(struct wl_client *client, struct wl_resource *resource, uint32_t params_id) {
    uint32_t version                  = wl_resource_get_version(resource);
    struct wl_resource *params_resource = wl_resource_create(client, &zwp_linux_buffer_params_v1_interface, version, params_id);

    if (params_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Dmabuf_Params *parameters = memory_allocate(default_allocator, sizeof(Wayland_Dmabuf_Params));
    parameters->resource              = params_resource;

    for (int i = 0; i < MAXIMUM_DMABUF_PLANES; i++) {
        parameters->file_descriptors[i] = -1;
    }

    wl_resource_set_implementation(params_resource, &wayland_dmabuf_params_implementation, parameters, wayland_dmabuf_params_destroy_handler);
}

static void wayland_dmabuf_get_default_feedback_request(struct wl_client *client, struct wl_resource *resource, uint32_t feedback_id) {
    uint32_t version                    = wl_resource_get_version(resource);
    struct wl_resource *feedback_resource = wl_resource_create(client, &zwp_linux_dmabuf_feedback_v1_interface, version, feedback_id);

    if (feedback_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    wl_resource_set_implementation(feedback_resource, &wayland_dmabuf_feedback_implementation, NULL, NULL);
    wayland_dmabuf_send_feedback(feedback_resource);
}

static void wayland_dmabuf_get_surface_feedback_request(struct wl_client *client, struct wl_resource *resource, uint32_t feedback_id, struct wl_resource *surface_resource) {
    UNUSED(surface_resource);
    wayland_dmabuf_get_default_feedback_request(client, resource, feedback_id);
}

static const struct zwp_linux_dmabuf_v1_interface wayland_dmabuf_implementation = {
    .destroy              = wayland_dmabuf_destroy_request,
    .create_params        = wayland_dmabuf_create_params_request,
    .get_default_feedback = wayland_dmabuf_get_default_feedback_request,
    .get_surface_feedback = wayland_dmabuf_get_surface_feedback_request,
};

static void wayland_dmabuf_bind(struct wl_client *client, void *data, uint32_t version, uint32_t id) {
    UNUSED(data);

    uint32_t bound_version = MIN(version, 5U);
    struct wl_resource *resource = wl_resource_create(client, &zwp_linux_dmabuf_v1_interface, bound_version, id);

    if (resource == NULL) {
        wl_client_post_no_memory(client);
        return;
    }

    wl_resource_set_implementation(resource, &wayland_dmabuf_implementation, NULL, NULL);

    if (bound_version < 4) {
        for (int i = 0; i < wayland_state->dmabuf_formats.count; i++) {
            Dmabuf_Format_Modifier entry = wayland_state->dmabuf_formats.data[i];

            if (bound_version == 3) {
                zwp_linux_dmabuf_v1_send_modifier(resource, entry.format, (uint32_t)(entry.modifier >> 32), (uint32_t)(entry.modifier & 0xFFFFFFFFULL));
            } else {
                bool already_sent = false;

                for (int previous_index = 0; previous_index < i; previous_index++) {
                    if (wayland_state->dmabuf_formats.data[previous_index].format == entry.format) {
                        already_sent = true;
                        break;
                    }
                }

                if (!already_sent) {
                    zwp_linux_dmabuf_v1_send_format(resource, entry.format);
                }
            }
        }
    }
}

static u64 wayland_dmabuf_resolve_main_device_id(void) {
    char fallback_render_node[256]  = { 0 };
    char fallback_primary_node[256] = { 0 };

    platform_find_drm_render_node_path(fallback_render_node, (int)sizeof(fallback_render_node));
    platform_find_primary_drm_device_path(fallback_primary_node, (int)sizeof(fallback_primary_node));

    const char *candidates[4] = {
        renderer_get_drm_render_node_path(),
        backend_get_drm_device_path(),
        fallback_render_node,
        fallback_primary_node,
    };

    for (int i = 0; i < 4; i++) {
        if (candidates[i] == NULL || candidates[i][0] == '\0') continue;

        struct stat device_status = { 0 };

        if (stat(candidates[i], &device_status) == 0) {
            return (u64)device_status.st_rdev;
        }
    }

    return 0;
}

bool wayland_dmabuf_initialize(void) {
    if (wayland_state->display == NULL) return false;

    wayland_state->dmabuf_formats                    = array_dmabuf_format_modifier_new();
    wayland_state->dmabuf_format_table_file_descriptor = -1;
    wayland_state->dmabuf_format_table_size          = 0;

    renderer_query_dmabuf_formats(&wayland_state->dmabuf_formats);

    if (wayland_state->dmabuf_formats.count == 0) {
        array_dmabuf_format_modifier_add(&wayland_state->dmabuf_formats, (Dmabuf_Format_Modifier) {
            .format   = DRM_FORMAT_ARGB8888,
            .modifier = DRM_FORMAT_MOD_INVALID,
        });
        array_dmabuf_format_modifier_add(&wayland_state->dmabuf_formats, (Dmabuf_Format_Modifier) {
            .format   = DRM_FORMAT_XRGB8888,
            .modifier = DRM_FORMAT_MOD_INVALID,
        });
    } else {
        int write_index = 0;

        for (int i = 0; i < wayland_state->dmabuf_formats.count; i++) {
            Dmabuf_Format_Modifier candidate = wayland_state->dmabuf_formats.data[i];
            bool duplicate = false;

            for (int existing_index = 0; existing_index < write_index; existing_index++) {
                Dmabuf_Format_Modifier existing = wayland_state->dmabuf_formats.data[existing_index];

                if (existing.format == candidate.format && existing.modifier == candidate.modifier) {
                    duplicate = true;
                    break;
                }
            }

            if (!duplicate) {
                wayland_state->dmabuf_formats.data[write_index++] = candidate;
            }
        }

        wayland_state->dmabuf_formats.count = write_index;
    }

    wayland_state->dmabuf_main_device_id = wayland_dmabuf_resolve_main_device_id();

    size_t table_size = (size_t)wayland_state->dmabuf_formats.count * sizeof(Dmabuf_Format_Table_Entry);
    int table_fd      = platform_create_anonymous_file((s64)table_size);

    if (table_fd >= 0 && table_size > 0) {
        Dmabuf_Format_Table_Entry *entries = mmap(NULL, table_size, PROT_READ | PROT_WRITE, MAP_SHARED, table_fd, 0);

        if (entries != MAP_FAILED) {
            for (int i = 0; i < wayland_state->dmabuf_formats.count; i++) {
                entries[i] = (Dmabuf_Format_Table_Entry) {
                    .format   = wayland_state->dmabuf_formats.data[i].format,
                    .padding  = 0,
                    .modifier = wayland_state->dmabuf_formats.data[i].modifier,
                };
            }

            munmap(entries, table_size);
            wayland_state->dmabuf_format_table_file_descriptor = table_fd;
            wayland_state->dmabuf_format_table_size          = table_size;
        } else {
            close(table_fd);
        }
    }

    wayland_state->dmabuf_global = wl_global_create(wayland_state->display, &zwp_linux_dmabuf_v1_interface, 5, NULL, wayland_dmabuf_bind);
    wayland_state->dmabuf_initialized = (wayland_state->dmabuf_global != NULL);

    return wayland_state->dmabuf_initialized;
}

void wayland_dmabuf_shutdown(void) {
    if (wayland_state->dmabuf_global != NULL) {
        wl_global_destroy(wayland_state->dmabuf_global);
        wayland_state->dmabuf_global = NULL;
    }

    if (wayland_state->dmabuf_format_table_file_descriptor >= 0) {
        close(wayland_state->dmabuf_format_table_file_descriptor);
        wayland_state->dmabuf_format_table_file_descriptor = -1;
    }

    wayland_state->dmabuf_format_table_size = 0;
    array_dmabuf_format_modifier_free(&wayland_state->dmabuf_formats);
    wayland_state->dmabuf_initialized = false;
}
