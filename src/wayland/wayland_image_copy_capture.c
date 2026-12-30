#include <sys/stat.h>

static bool wayland_image_copy_capture_is_supported_shm_format(u32 format) {
    return format == WL_SHM_FORMAT_ARGB8888 ||
           format == WL_SHM_FORMAT_XRGB8888 ||
           format == WL_SHM_FORMAT_ABGR8888 ||
           format == WL_SHM_FORMAT_XBGR8888;
}

static bool wayland_image_copy_capture_software_render_to_shm(const Scene_Command_Buffer *command_buffer, int logical_width, int logical_height, void *pixels, int width, int height, int stride, u32 wayland_shm_format) {
    if (command_buffer == NULL || pixels == NULL || width <= 0 || height <= 0 || stride < width * 4) {
        return false;
    }

    if (!wayland_image_copy_capture_is_supported_shm_format(wayland_shm_format)) {
        return false;
    }

    float32 scale_x = (logical_width > 0) ? ((float32)width / (float32)logical_width) : 1.0f;
    float32 scale_y = (logical_height > 0) ? ((float32)height / (float32)logical_height) : 1.0f;

    bool swap_red_blue = (wayland_shm_format == WL_SHM_FORMAT_ARGB8888 || wayland_shm_format == WL_SHM_FORMAT_XRGB8888);
    bool force_opaque  = (wayland_shm_format == WL_SHM_FORMAT_XRGB8888 || wayland_shm_format == WL_SHM_FORMAT_XBGR8888);

    float32 *accumulator = memory_allocate(temporary_allocator, (s64)width * (s64)height * 4 * (s64)sizeof(float32));

    Rectangle_Integer clip_stack[32];
    int clip_depth = 0;

    for (int command_index = 0; command_index < command_buffer->commands.count; command_index++) {
        const Scene_Command *command = &command_buffer->commands.data[command_index];

        switch (command->kind) {
            case SCENE_COMMAND_CLEAR: {
                for (int pixel_index = 0; pixel_index < width * height; pixel_index++) {
                    accumulator[pixel_index * 4 + 0] = command->color.red;
                    accumulator[pixel_index * 4 + 1] = command->color.green;
                    accumulator[pixel_index * 4 + 2] = command->color.blue;
                    accumulator[pixel_index * 4 + 3] = command->color.alpha;
                }

                break;
            }

            case SCENE_COMMAND_PUSH_CLIP: {
                if (clip_depth < 32) {
                    int clip_left   = (int)floorf(command->rectangle.x * scale_x);
                    int clip_top    = (int)floorf(command->rectangle.y * scale_y);
                    int clip_right  = (int)ceilf((command->rectangle.x + command->rectangle.width) * scale_x);
                    int clip_bottom = (int)ceilf((command->rectangle.y + command->rectangle.height) * scale_y);

                    Rectangle_Integer next_clip = {
                        .x      = clip_left,
                        .y      = clip_top,
                        .width  = MAX(0, clip_right - clip_left),
                        .height = MAX(0, clip_bottom - clip_top),
                    };
                    clip_stack[clip_depth++] = next_clip;
                }

                break;
            }

            case SCENE_COMMAND_POP_CLIP: {
                if (clip_depth > 0) {
                    clip_depth -= 1;
                }

                break;
            }

            case SCENE_COMMAND_SOLID_RECTANGLE: {
                int start_x = MAX(0, (int)floorf(command->rectangle.x * scale_x));
                int start_y = MAX(0, (int)floorf(command->rectangle.y * scale_y));
                int end_x   = MIN(width, (int)ceilf((command->rectangle.x + command->rectangle.width) * scale_x));
                int end_y   = MIN(height, (int)ceilf((command->rectangle.y + command->rectangle.height) * scale_y));

                if (clip_depth > 0) {
                    Rectangle_Integer clip = clip_stack[clip_depth - 1];
                    start_x = MAX(start_x, clip.x);
                    start_y = MAX(start_y, clip.y);
                    end_x   = MIN(end_x, clip.x + clip.width);
                    end_y   = MIN(end_y, clip.y + clip.height);
                }

                float32 source_red   = command->premultiplied ? command->color.red * command->opacity : command->color.red * command->color.alpha * command->opacity;
                float32 source_green = command->premultiplied ? command->color.green * command->opacity : command->color.green * command->color.alpha * command->opacity;
                float32 source_blue  = command->premultiplied ? command->color.blue * command->opacity : command->color.blue * command->color.alpha * command->opacity;
                float32 source_alpha = command->color.alpha * command->opacity;
                float32 inverse_alpha = 1.0f - source_alpha;

                for (int y = start_y; y < end_y; y++) {
                    for (int x = start_x; x < end_x; x++) {
                        int offset = (y * width + x) * 4;
                        accumulator[offset + 0] = source_red + accumulator[offset + 0] * inverse_alpha;
                        accumulator[offset + 1] = source_green + accumulator[offset + 1] * inverse_alpha;
                        accumulator[offset + 2] = source_blue + accumulator[offset + 2] * inverse_alpha;
                        accumulator[offset + 3] = source_alpha + accumulator[offset + 3] * inverse_alpha;
                    }
                }

                break;
            }

            case SCENE_COMMAND_SURFACE_TEXTURE:
                break;
        }
    }

    u8 *destination_bytes = pixels;

    for (int y = 0; y < height; y++) {
        u8 *destination_row = destination_bytes + (size_t)y * (size_t)stride;

        for (int x = 0; x < width; x++) {
            int offset    = (y * width + x) * 4;
            float32 red   = accumulator[offset + 0];
            float32 green = accumulator[offset + 1];
            float32 blue  = accumulator[offset + 2];
            float32 alpha = force_opaque ? 1.0f : accumulator[offset + 3];

            if (red < 0.0f) red = 0.0f;
            if (red > 1.0f) red = 1.0f;
            if (green < 0.0f) green = 0.0f;
            if (green > 1.0f) green = 1.0f;
            if (blue < 0.0f) blue = 0.0f;
            if (blue > 1.0f) blue = 1.0f;
            if (alpha < 0.0f) alpha = 0.0f;
            if (alpha > 1.0f) alpha = 1.0f;

            u8 byte_red   = (u8)(red * 255.0f + 0.5f);
            u8 byte_green = (u8)(green * 255.0f + 0.5f);
            u8 byte_blue  = (u8)(blue * 255.0f + 0.5f);
            u8 byte_alpha = (u8)(alpha * 255.0f + 0.5f);

            if (swap_red_blue) {
                destination_row[x * 4 + 0] = byte_blue;
                destination_row[x * 4 + 1] = byte_green;
                destination_row[x * 4 + 2] = byte_red;
                destination_row[x * 4 + 3] = byte_alpha;
            } else {
                destination_row[x * 4 + 0] = byte_red;
                destination_row[x * 4 + 1] = byte_green;
                destination_row[x * 4 + 2] = byte_blue;
                destination_row[x * 4 + 3] = byte_alpha;
            }
        }
    }

    return true;
}

static bool wayland_image_copy_capture_is_renderable_dmabuf_format_modifier(u32 format, u64 modifier) {
    if (drm_format_is_yuv(format)) {
        return false;
    }

    for (int i = 0; i < wayland_state->dmabuf_formats.count; i++) {
        Dmabuf_Format_Modifier entry = wayland_state->dmabuf_formats.data[i];

        if (entry.format == format && entry.modifier == modifier && !entry.external_only) {
            return true;
        }
    }

    return false;
}

static bool wayland_image_copy_capture_get_target_dimensions(Wayland_Image_Capture_Source_Kind kind, Output *output, Managed_Window *window, bool stopped, int *output_width, int *output_height) {
    if (stopped) return false;

    if (kind == WAYLAND_IMAGE_CAPTURE_SOURCE_KIND_OUTPUT) {
        if (output == NULL || !output->enabled) return false;

        if (output_width != NULL) *output_width = MAX(1, output->physical_width);
        if (output_height != NULL) *output_height = MAX(1, output->physical_height);
        return true;
    }

    if (kind == WAYLAND_IMAGE_CAPTURE_SOURCE_KIND_TOPLEVEL) {
        if (window == NULL || !window->mapped) return false;

        return scene_get_window_capture_geometry(window, NULL, NULL, output_width, output_height);
    }

    if (kind == WAYLAND_IMAGE_CAPTURE_SOURCE_KIND_CURSOR) {
        scene_get_cursor_capture_info(output_width, output_height, NULL, NULL);
        return true;
    }

    return false;
}

static bool wayland_image_copy_capture_get_session_dimensions(Wayland_Image_Copy_Capture_Session *session, int *output_width, int *output_height) {
    if (session == NULL) return false;

    return wayland_image_copy_capture_get_target_dimensions(session->kind, session->output, session->window, session->stopped, output_width, output_height);
}

static void wayland_image_copy_capture_send_dmabuf_constraints(struct wl_resource *session_resource) {
    if (session_resource == NULL || active_renderer == NULL) return;

    bool has_renderable_format = false;

    for (int i = 0; i < wayland_state->dmabuf_formats.count; i++) {
        Dmabuf_Format_Modifier entry = wayland_state->dmabuf_formats.data[i];

        if (!drm_format_is_yuv(entry.format) && !entry.external_only) {
            has_renderable_format = true;
            break;
        }
    }

    if (!has_renderable_format) return;

    dev_t device_identifier = (dev_t)wayland_state->dmabuf_main_device_id;

    if (device_identifier == 0) {
        const char *render_node_path = renderer_get_drm_render_node_path();

        if (render_node_path == NULL || render_node_path[0] == '\0') return;

        struct stat node_status;

        if (stat(render_node_path, &node_status) != 0) return;

        device_identifier = node_status.st_rdev;
    }

    struct wl_array device_array;
    wl_array_init(&device_array);

    void *device_destination = wl_array_add(&device_array, sizeof(device_identifier));

    if (device_destination == NULL) {
        wl_array_release(&device_array);
        return;
    }

    memcpy(device_destination, &device_identifier, sizeof(device_identifier));
    ext_image_copy_capture_session_v1_send_dmabuf_device(session_resource, &device_array);
    wl_array_release(&device_array);

    for (int i = 0; i < wayland_state->dmabuf_formats.count; i++) {
        Dmabuf_Format_Modifier candidate = wayland_state->dmabuf_formats.data[i];

        if (drm_format_is_yuv(candidate.format) || candidate.external_only) continue;

        bool already_sent = false;

        for (int previous_index = 0; previous_index < i; previous_index++) {
            Dmabuf_Format_Modifier previous = wayland_state->dmabuf_formats.data[previous_index];

            if (previous.format == candidate.format && !drm_format_is_yuv(previous.format) && !previous.external_only) {
                already_sent = true;
                break;
            }
        }

        if (already_sent) continue;

        struct wl_array modifiers_array;
        wl_array_init(&modifiers_array);

        for (int modifier_index = i; modifier_index < wayland_state->dmabuf_formats.count; modifier_index++) {
            Dmabuf_Format_Modifier entry = wayland_state->dmabuf_formats.data[modifier_index];

            if (entry.format != candidate.format || entry.external_only) continue;

            u64 *modifier_entry = wl_array_add(&modifiers_array, sizeof(u64));

            if (modifier_entry != NULL) {
                *modifier_entry = entry.modifier;
            }
        }

        if (modifiers_array.size > 0) {
            ext_image_copy_capture_session_v1_send_dmabuf_format(session_resource, candidate.format, &modifiers_array);
        }

        wl_array_release(&modifiers_array);
    }
}

static void wayland_image_copy_capture_send_constraints(Wayland_Image_Copy_Capture_Session *session) {
    if (session == NULL || session->resource == NULL || session->stopped) return;

    int width  = 0;
    int height = 0;

    if (!wayland_image_copy_capture_get_session_dimensions(session, &width, &height)) {
        session->stopped = true;
        ext_image_copy_capture_session_v1_send_stopped(session->resource);
        return;
    }

    session->last_advertised_width  = width;
    session->last_advertised_height = height;

    ext_image_copy_capture_session_v1_send_buffer_size(session->resource, (uint32_t)width, (uint32_t)height);
    ext_image_copy_capture_session_v1_send_shm_format(session->resource, WL_SHM_FORMAT_ARGB8888);
    ext_image_copy_capture_session_v1_send_shm_format(session->resource, WL_SHM_FORMAT_XRGB8888);
    ext_image_copy_capture_session_v1_send_shm_format(session->resource, WL_SHM_FORMAT_ABGR8888);
    ext_image_copy_capture_session_v1_send_shm_format(session->resource, WL_SHM_FORMAT_XBGR8888);
    wayland_image_copy_capture_send_dmabuf_constraints(session->resource);
    ext_image_copy_capture_session_v1_send_done(session->resource);
}

static void wayland_image_copy_capture_frame_cancel_idle(Wayland_Image_Copy_Capture_Frame *frame) {
    if (frame != NULL && frame->capture_idle_source != NULL) {
        wl_event_source_remove(frame->capture_idle_source);
        frame->capture_idle_source = NULL;
    }
}

static void wayland_image_copy_capture_frame_clear_buffer(Wayland_Image_Copy_Capture_Frame *frame) {
    if (frame == NULL) return;

    if (frame->has_buffer_destroy_listener) {
        wl_list_remove(&frame->buffer_destroy_listener.link);
        frame->has_buffer_destroy_listener = false;
    }

    frame->buffer_resource = NULL;
}

static void wayland_image_copy_capture_frame_fail(Wayland_Image_Copy_Capture_Frame *frame, uint32_t reason) {
    if (frame == NULL || frame->finished || frame->resource == NULL) return;

    wayland_image_copy_capture_frame_cancel_idle(frame);
    frame->finished = true;
    ext_image_copy_capture_frame_v1_send_failed(frame->resource, reason);
}

static bool wayland_image_copy_capture_validate_buffer(struct wl_resource *buffer_resource, int expected_width, int expected_height) {
    if (buffer_resource == NULL || expected_width <= 0 || expected_height <= 0) {
        return false;
    }

    struct wl_shm_buffer *shm_buffer = wl_shm_buffer_get(buffer_resource);

    if (shm_buffer != NULL) {
        int buffer_width  = wl_shm_buffer_get_width(shm_buffer);
        int buffer_height = wl_shm_buffer_get_height(shm_buffer);
        int buffer_stride = wl_shm_buffer_get_stride(shm_buffer);
        u32 buffer_format = wl_shm_buffer_get_format(shm_buffer);

        return buffer_width == expected_width &&
               buffer_height == expected_height &&
               buffer_stride >= buffer_width * 4 &&
               wayland_image_copy_capture_is_supported_shm_format(buffer_format);
    }

    Wayland_Dmabuf_Buffer *dmabuf_buffer = wayland_dmabuf_buffer_from_resource(buffer_resource);

    if (dmabuf_buffer != NULL && active_renderer != NULL) {
        return dmabuf_buffer->width == expected_width &&
               dmabuf_buffer->height == expected_height &&
               dmabuf_buffer->plane_count > 0 &&
               wayland_image_copy_capture_is_renderable_dmabuf_format_modifier(dmabuf_buffer->format, dmabuf_buffer->modifiers[0]);
    }

    return false;
}

static void wayland_image_copy_capture_frame_execute(void *user_data) {
    Wayland_Image_Copy_Capture_Frame *frame = user_data;

    if (frame == NULL) return;

    frame->capture_idle_source = NULL;

    if (frame->finished || frame->resource == NULL) return;

    Wayland_Image_Copy_Capture_Session *session = frame->session;
    bool stopped                                = (session != NULL) ? session->stopped : frame->source_stopped;

    if (stopped) {
        wayland_image_copy_capture_frame_fail(frame, EXT_IMAGE_COPY_CAPTURE_FRAME_V1_FAILURE_REASON_STOPPED);
        return;
    }

    if (frame->buffer_resource == NULL) {
        wayland_image_copy_capture_frame_fail(frame, EXT_IMAGE_COPY_CAPTURE_FRAME_V1_FAILURE_REASON_UNKNOWN);
        return;
    }

    Wayland_Image_Capture_Source_Kind kind = (session != NULL) ? session->kind : frame->kind;
    Output *output                         = (session != NULL) ? session->output : frame->output;
    Managed_Window *window                 = (session != NULL) ? session->window : frame->window;
    bool paint_cursors                     = (session != NULL) ? session->paint_cursors : frame->paint_cursors;
    int advertised_width                   = (session != NULL) ? session->last_advertised_width : frame->expected_width;
    int advertised_height                  = (session != NULL) ? session->last_advertised_height : frame->expected_height;

    int expected_width  = 0;
    int expected_height = 0;

    if (!wayland_image_copy_capture_get_target_dimensions(kind, output, window, stopped, &expected_width, &expected_height)) {
        wayland_image_copy_capture_frame_fail(frame, EXT_IMAGE_COPY_CAPTURE_FRAME_V1_FAILURE_REASON_STOPPED);
        return;
    }

    if (expected_width != advertised_width || expected_height != advertised_height) {
        if (session != NULL) {
            wayland_image_copy_capture_send_constraints(session);
        }

        wayland_image_copy_capture_frame_fail(frame, EXT_IMAGE_COPY_CAPTURE_FRAME_V1_FAILURE_REASON_BUFFER_CONSTRAINTS);
        return;
    }

    if (!wayland_image_copy_capture_validate_buffer(frame->buffer_resource, expected_width, expected_height)) {
        wayland_image_copy_capture_frame_fail(frame, EXT_IMAGE_COPY_CAPTURE_FRAME_V1_FAILURE_REASON_BUFFER_CONSTRAINTS);
        return;
    }

    Scene_Command_Buffer command_buffer = { 0 };
    int rendered_width                  = expected_width;
    int rendered_height                 = expected_height;
    int logical_width                   = expected_width;
    int logical_height                  = expected_height;

    if (kind == WAYLAND_IMAGE_CAPTURE_SOURCE_KIND_OUTPUT) {
        logical_width  = MAX(1, output->width);
        logical_height = MAX(1, output->height);
        scene_build_for_output_with_options(output, &command_buffer, paint_cursors);
    } else if (kind == WAYLAND_IMAGE_CAPTURE_SOURCE_KIND_TOPLEVEL) {
        if (!scene_build_for_window(window, &command_buffer, paint_cursors, &rendered_width, &rendered_height)) {
            wayland_image_copy_capture_frame_fail(frame, EXT_IMAGE_COPY_CAPTURE_FRAME_V1_FAILURE_REASON_STOPPED);
            return;
        }

        logical_width  = rendered_width;
        logical_height = rendered_height;
    } else if (kind == WAYLAND_IMAGE_CAPTURE_SOURCE_KIND_CURSOR) {
        scene_build_for_cursor(&command_buffer, &rendered_width, &rendered_height);
        logical_width  = rendered_width;
        logical_height = rendered_height;
    } else {
        wayland_image_copy_capture_frame_fail(frame, EXT_IMAGE_COPY_CAPTURE_FRAME_V1_FAILURE_REASON_STOPPED);
        return;
    }

    bool render_succeeded            = false;
    struct wl_shm_buffer *shm_buffer = wl_shm_buffer_get(frame->buffer_resource);

    if (shm_buffer != NULL) {
        wl_shm_buffer_begin_access(shm_buffer);
        int buffer_stride = wl_shm_buffer_get_stride(shm_buffer);
        u32 buffer_format = wl_shm_buffer_get_format(shm_buffer);
        void *pixels      = wl_shm_buffer_get_data(shm_buffer);

        if (active_renderer != NULL) {
            render_succeeded = renderer_render_scene_to_shm_scaled(&command_buffer, logical_width, logical_height, pixels, rendered_width, rendered_height, buffer_stride, buffer_format);
        } else {
            render_succeeded = wayland_image_copy_capture_software_render_to_shm(&command_buffer, logical_width, logical_height, pixels, rendered_width, rendered_height, buffer_stride, buffer_format);
        }

        wl_shm_buffer_end_access(shm_buffer);
    } else {
        Wayland_Dmabuf_Buffer *dmabuf_buffer = wayland_dmabuf_buffer_from_resource(frame->buffer_resource);

        if (dmabuf_buffer != NULL) {
            render_succeeded = renderer_render_scene_to_dmabuf_scaled(&command_buffer, logical_width, logical_height, dmabuf_buffer);
        }
    }

    if (!render_succeeded) {
        wayland_image_copy_capture_frame_fail(frame, EXT_IMAGE_COPY_CAPTURE_FRAME_V1_FAILURE_REASON_UNKNOWN);
        return;
    }

    u64 timestamp_nanoseconds = platform_get_time_nanoseconds();
    u64 timestamp_seconds     = timestamp_nanoseconds / 1000000000ULL;
    u32 timestamp_sec_high    = (u32)(timestamp_seconds >> 32);
    u32 timestamp_sec_low     = (u32)(timestamp_seconds & 0xFFFFFFFFULL);
    u32 timestamp_nsec        = (u32)(timestamp_nanoseconds % 1000000000ULL);

    ext_image_copy_capture_frame_v1_send_transform(frame->resource, WL_OUTPUT_TRANSFORM_NORMAL);
    ext_image_copy_capture_frame_v1_send_damage(frame->resource, 0, 0, rendered_width, rendered_height);
    ext_image_copy_capture_frame_v1_send_presentation_time(frame->resource, timestamp_sec_high, timestamp_sec_low, timestamp_nsec);
    ext_image_copy_capture_frame_v1_send_ready(frame->resource);

    frame->finished = true;

    if (session != NULL) {
        session->has_captured_frame = true;
        session->dirty              = false;
    }
}

static void wayland_image_copy_capture_schedule_frame(Wayland_Image_Copy_Capture_Frame *frame) {
    if (frame == NULL || !frame->captured || frame->finished || frame->capture_idle_source != NULL || wayland_state->event_loop == NULL) {
        return;
    }

    bool stopped = (frame->session != NULL) ? frame->session->stopped : frame->source_stopped;

    if (stopped) return;

    frame->capture_idle_source = wl_event_loop_add_idle(wayland_state->event_loop, wayland_image_copy_capture_frame_execute, frame);
}

static void wayland_image_copy_capture_schedule_frame_if_ready(Wayland_Image_Copy_Capture_Session *session) {
    if (session == NULL || session->stopped || session->active_frame == NULL) return;

    wayland_image_copy_capture_schedule_frame(session->active_frame);
}

static void wayland_image_copy_capture_mark_session_dirty(Wayland_Image_Copy_Capture_Session *session) {
    if (session == NULL || session->stopped) return;

    session->dirty = true;
    wayland_image_copy_capture_schedule_frame_if_ready(session);
}

static void wayland_image_copy_capture_stop_session(Wayland_Image_Copy_Capture_Session *session) {
    if (session == NULL || session->stopped) return;

    session->stopped = true;

    if (session->active_frame != NULL && !session->active_frame->finished) {
        wayland_image_copy_capture_frame_fail(session->active_frame, EXT_IMAGE_COPY_CAPTURE_FRAME_V1_FAILURE_REASON_STOPPED);
    }

    if (session->resource != NULL) {
        ext_image_copy_capture_session_v1_send_stopped(session->resource);
    }
}

static void wayland_image_copy_capture_frame_buffer_destroy_listener(struct wl_listener *listener, void *data) {
    UNUSED(data);

    Wayland_Image_Copy_Capture_Frame *frame = wl_container_of(listener, frame, buffer_destroy_listener);

    if (frame == NULL) return;

    frame->has_buffer_destroy_listener = false;
    frame->buffer_resource             = NULL;

    if (frame->captured && !frame->finished) {
        wayland_image_copy_capture_frame_fail(frame, EXT_IMAGE_COPY_CAPTURE_FRAME_V1_FAILURE_REASON_UNKNOWN);
    }
}

static void wayland_image_copy_capture_frame_destroy_handler(struct wl_resource *resource) {
    Wayland_Image_Copy_Capture_Frame *frame = wl_resource_get_user_data(resource);

    if (frame == NULL) return;

    wayland_image_copy_capture_frame_cancel_idle(frame);
    wayland_image_copy_capture_frame_clear_buffer(frame);

    if (frame->session != NULL && frame->session->active_frame == frame) {
        frame->session->active_frame = NULL;
    }

    wl_list_remove(&frame->link);
    memory_free(default_allocator, frame);
}

static void wayland_image_copy_capture_frame_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_image_copy_capture_frame_attach_buffer_request(struct wl_client *client, struct wl_resource *resource, struct wl_resource *buffer_resource) {
    UNUSED(client);

    Wayland_Image_Copy_Capture_Frame *frame = wl_resource_get_user_data(resource);

    if (frame == NULL) return;

    if (frame->captured) {
        wl_resource_post_error(resource, EXT_IMAGE_COPY_CAPTURE_FRAME_V1_ERROR_ALREADY_CAPTURED, "attach_buffer sent after capture");
        return;
    }

    wayland_image_copy_capture_frame_clear_buffer(frame);

    if (buffer_resource != NULL) {
        frame->buffer_resource                = buffer_resource;
        frame->buffer_destroy_listener.notify = wayland_image_copy_capture_frame_buffer_destroy_listener;
        wl_resource_add_destroy_listener(buffer_resource, &frame->buffer_destroy_listener);
        frame->has_buffer_destroy_listener = true;
    }
}

static void wayland_image_copy_capture_frame_damage_buffer_request(struct wl_client *client, struct wl_resource *resource, int32_t x, int32_t y, int32_t width, int32_t height) {
    UNUSED(client);

    Wayland_Image_Copy_Capture_Frame *frame = wl_resource_get_user_data(resource);

    if (frame == NULL) return;

    if (frame->captured) {
        wl_resource_post_error(resource, EXT_IMAGE_COPY_CAPTURE_FRAME_V1_ERROR_ALREADY_CAPTURED, "damage_buffer sent after capture");
        return;
    }

    if (x < 0 || y < 0 || width <= 0 || height <= 0) {
        wl_resource_post_error(resource, EXT_IMAGE_COPY_CAPTURE_FRAME_V1_ERROR_INVALID_BUFFER_DAMAGE, "invalid buffer damage rectangle");
        return;
    }

    frame->has_buffer_damage = true;
}

static void wayland_image_copy_capture_frame_capture_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);

    Wayland_Image_Copy_Capture_Frame *frame = wl_resource_get_user_data(resource);

    if (frame == NULL) return;

    if (frame->captured) {
        wl_resource_post_error(resource, EXT_IMAGE_COPY_CAPTURE_FRAME_V1_ERROR_ALREADY_CAPTURED, "capture sent more than once");
        return;
    }

    if (frame->buffer_resource == NULL) {
        wl_resource_post_error(resource, EXT_IMAGE_COPY_CAPTURE_FRAME_V1_ERROR_NO_BUFFER, "capture sent without attach_buffer");
        return;
    }

    frame->captured = true;

    Wayland_Image_Copy_Capture_Session *session = frame->session;
    bool stopped                                = (session != NULL) ? session->stopped : frame->source_stopped;

    if (stopped) {
        wayland_image_copy_capture_frame_fail(frame, EXT_IMAGE_COPY_CAPTURE_FRAME_V1_FAILURE_REASON_STOPPED);
        return;
    }

    Wayland_Image_Capture_Source_Kind kind = (session != NULL) ? session->kind : frame->kind;
    Output *output                         = (session != NULL) ? session->output : frame->output;
    Managed_Window *window                 = (session != NULL) ? session->window : frame->window;
    int advertised_width                   = (session != NULL) ? session->last_advertised_width : frame->expected_width;
    int advertised_height                  = (session != NULL) ? session->last_advertised_height : frame->expected_height;
    bool had_captured_frame                = (session != NULL) ? session->has_captured_frame : frame->session_had_captured_frame;
    bool is_dirty                          = (session != NULL) ? session->dirty : false;

    int expected_width  = 0;
    int expected_height = 0;

    if (!wayland_image_copy_capture_get_target_dimensions(kind, output, window, stopped, &expected_width, &expected_height)) {
        if (session != NULL) {
            wayland_image_copy_capture_stop_session(session);
        } else {
            frame->source_stopped = true;
            wayland_image_copy_capture_frame_fail(frame, EXT_IMAGE_COPY_CAPTURE_FRAME_V1_FAILURE_REASON_STOPPED);
        }

        return;
    }

    if (expected_width != advertised_width || expected_height != advertised_height) {
        if (session != NULL) {
            wayland_image_copy_capture_send_constraints(session);
        }

        wayland_image_copy_capture_frame_fail(frame, EXT_IMAGE_COPY_CAPTURE_FRAME_V1_FAILURE_REASON_BUFFER_CONSTRAINTS);
        return;
    }

    if (!wayland_image_copy_capture_validate_buffer(frame->buffer_resource, expected_width, expected_height)) {
        wayland_image_copy_capture_frame_fail(frame, EXT_IMAGE_COPY_CAPTURE_FRAME_V1_FAILURE_REASON_BUFFER_CONSTRAINTS);
        return;
    }

    if (!had_captured_frame || frame->has_buffer_damage || is_dirty) {
        wayland_image_copy_capture_schedule_frame(frame);
    }
}

static const struct ext_image_copy_capture_frame_v1_interface wayland_image_copy_capture_frame_implementation = {
    .destroy       = wayland_image_copy_capture_frame_destroy_request,
    .attach_buffer = wayland_image_copy_capture_frame_attach_buffer_request,
    .damage_buffer = wayland_image_copy_capture_frame_damage_buffer_request,
    .capture       = wayland_image_copy_capture_frame_capture_request,
};

static void wayland_image_copy_capture_session_destroy_handler(struct wl_resource *resource) {
    Wayland_Image_Copy_Capture_Session *session = wl_resource_get_user_data(resource);

    if (session == NULL) return;

    if (session->active_frame != NULL) {
        Wayland_Image_Copy_Capture_Frame *frame = session->active_frame;
        session->active_frame                   = NULL;
        frame->session                          = NULL;
        frame->kind                             = session->kind;
        frame->output                           = session->output;
        frame->window                           = session->window;
        frame->paint_cursors                    = session->paint_cursors;
        frame->source_stopped                   = session->stopped;
        frame->session_had_captured_frame       = session->has_captured_frame;
        frame->expected_width                   = session->last_advertised_width;
        frame->expected_height                  = session->last_advertised_height;
    }

    if (session->cursor_session != NULL && session->cursor_session->capture_session == session) {
        session->cursor_session->capture_session = NULL;
    }

    wl_list_remove(&session->link);
    memory_free(default_allocator, session);
}

static void wayland_image_copy_capture_session_create_frame_request(struct wl_client *client, struct wl_resource *resource, uint32_t frame_identifier) {
    Wayland_Image_Copy_Capture_Session *session = wl_resource_get_user_data(resource);

    if (session == NULL) return;

    if (session->active_frame != NULL) {
        wl_resource_post_error(resource, EXT_IMAGE_COPY_CAPTURE_SESSION_V1_ERROR_DUPLICATE_FRAME, "previous frame has not been destroyed");
        return;
    }

    uint32_t version                   = wl_resource_get_version(resource);
    struct wl_resource *frame_resource = wl_resource_create(client, &ext_image_copy_capture_frame_v1_interface, version, frame_identifier);

    if (frame_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Image_Copy_Capture_Frame *frame = memory_allocate(default_allocator, sizeof(Wayland_Image_Copy_Capture_Frame));
    frame->resource                         = frame_resource;
    frame->session                          = session;
    frame->kind                             = session->kind;
    frame->output                           = session->output;
    frame->window                           = session->window;
    frame->paint_cursors                    = session->paint_cursors;
    frame->source_stopped                   = session->stopped;
    frame->session_had_captured_frame       = session->has_captured_frame;
    frame->expected_width                   = session->last_advertised_width;
    frame->expected_height                  = session->last_advertised_height;
    session->active_frame                   = frame;

    wl_list_insert(&wayland_state->image_copy_capture_frames, &frame->link);
    wl_resource_set_implementation(frame_resource, &wayland_image_copy_capture_frame_implementation, frame, wayland_image_copy_capture_frame_destroy_handler);
}

static void wayland_image_copy_capture_session_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static const struct ext_image_copy_capture_session_v1_interface wayland_image_copy_capture_session_implementation = {
    .create_frame = wayland_image_copy_capture_session_create_frame_request,
    .destroy      = wayland_image_copy_capture_session_destroy_request,
};

static bool wayland_image_copy_capture_evaluate_cursor(Wayland_Image_Copy_Capture_Cursor_Session *cursor_session, int *output_position_x, int *output_position_y, int *output_hotspot_x, int *output_hotspot_y) {
    if (cursor_session == NULL || cursor_session->stopped) return false;

    int cursor_width  = 16;
    int cursor_height = 16;
    int hotspot_x     = 1;
    int hotspot_y     = 0;

    scene_get_cursor_capture_info(&cursor_width, &cursor_height, &hotspot_x, &hotspot_y);

    float32 pointer_x = 0.0f;
    float32 pointer_y = 0.0f;

    input_get_pointer_position(&pointer_x, &pointer_y);

    float32 source_origin_x = 0.0f;
    float32 source_origin_y = 0.0f;
    int source_width        = 0;
    int source_height       = 0;

    if (cursor_session->kind == WAYLAND_IMAGE_CAPTURE_SOURCE_KIND_OUTPUT) {
        if (cursor_session->output == NULL || !cursor_session->output->enabled) return false;

        if (wayland_session_lock_is_locked() && wayland_state->session_lock_abandoned) {
            return false;
        }

        source_origin_x = 0.0f;
        source_origin_y = 0.0f;
        source_width    = cursor_session->output->width;
        source_height   = cursor_session->output->height;
    } else if (cursor_session->kind == WAYLAND_IMAGE_CAPTURE_SOURCE_KIND_TOPLEVEL) {
        if (session_is_locked()) return false;
        if (cursor_session->window == NULL || !cursor_session->window->mapped) return false;
        if (cursor_session->window->workspace_index != window_state->active_workspace_index) return false;

        if (!scene_get_window_capture_geometry(cursor_session->window, &source_origin_x, &source_origin_y, &source_width, &source_height)) {
            return false;
        }
    } else {
        return false;
    }

    float32 local_x      = pointer_x - source_origin_x;
    float32 local_y      = pointer_y - source_origin_y;
    float32 cursor_left  = local_x - (float32)hotspot_x;
    float32 cursor_top   = local_y - (float32)hotspot_y;
    float32 cursor_right = cursor_left + (float32)cursor_width;
    float32 cursor_down  = cursor_top + (float32)cursor_height;

    bool intersects = cursor_right > 0.0f && cursor_down > 0.0f &&
                      cursor_left < (float32)source_width && cursor_top < (float32)source_height;

    if (!intersects) return false;

    if (cursor_session->kind == WAYLAND_IMAGE_CAPTURE_SOURCE_KIND_OUTPUT && cursor_session->output != NULL) {
        float32 scale_x = (cursor_session->output->width > 0) ? ((float32)cursor_session->output->physical_width / (float32)cursor_session->output->width) : 1.0f;
        float32 scale_y = (cursor_session->output->height > 0) ? ((float32)cursor_session->output->physical_height / (float32)cursor_session->output->height) : 1.0f;

        if (output_position_x != NULL) *output_position_x = (int)(local_x * scale_x + 0.5f);
        if (output_position_y != NULL) *output_position_y = (int)(local_y * scale_y + 0.5f);
    } else {
        if (output_position_x != NULL) *output_position_x = (int)local_x;
        if (output_position_y != NULL) *output_position_y = (int)local_y;
    }

    if (output_hotspot_x != NULL) *output_hotspot_x = hotspot_x;
    if (output_hotspot_y != NULL) *output_hotspot_y = hotspot_y;

    return true;
}

static void wayland_image_copy_capture_update_cursor_session(Wayland_Image_Copy_Capture_Cursor_Session *cursor_session) {
    if (cursor_session == NULL || cursor_session->resource == NULL || cursor_session->stopped) {
        return;
    }

    int position_x = 0;
    int position_y = 0;
    int hotspot_x  = 0;
    int hotspot_y  = 0;
    bool entered   = wayland_image_copy_capture_evaluate_cursor(cursor_session, &position_x, &position_y, &hotspot_x, &hotspot_y);

    if (entered && !cursor_session->entered) {
        cursor_session->entered         = true;
        cursor_session->last_position_x = position_x;
        cursor_session->last_position_y = position_y;
        cursor_session->last_hotspot_x  = hotspot_x;
        cursor_session->last_hotspot_y  = hotspot_y;

        ext_image_copy_capture_cursor_session_v1_send_enter(cursor_session->resource);
        ext_image_copy_capture_cursor_session_v1_send_position(cursor_session->resource, position_x, position_y);
        ext_image_copy_capture_cursor_session_v1_send_hotspot(cursor_session->resource, hotspot_x, hotspot_y);
    } else if (!entered && cursor_session->entered) {
        cursor_session->entered = false;
        ext_image_copy_capture_cursor_session_v1_send_leave(cursor_session->resource);
    } else if (entered) {
        if (position_x != cursor_session->last_position_x || position_y != cursor_session->last_position_y) {
            cursor_session->last_position_x = position_x;
            cursor_session->last_position_y = position_y;
            ext_image_copy_capture_cursor_session_v1_send_position(cursor_session->resource, position_x, position_y);
        }

        if (hotspot_x != cursor_session->last_hotspot_x || hotspot_y != cursor_session->last_hotspot_y) {
            cursor_session->last_hotspot_x = hotspot_x;
            cursor_session->last_hotspot_y = hotspot_y;
            ext_image_copy_capture_cursor_session_v1_send_hotspot(cursor_session->resource, hotspot_x, hotspot_y);
        }
    }
}

static void wayland_image_copy_capture_cursor_session_destroy_handler(struct wl_resource *resource) {
    Wayland_Image_Copy_Capture_Cursor_Session *cursor_session = wl_resource_get_user_data(resource);

    if (cursor_session == NULL) return;

    if (cursor_session->capture_session != NULL && cursor_session->capture_session->cursor_session == cursor_session) {
        cursor_session->capture_session->cursor_session = NULL;
    }

    wl_list_remove(&cursor_session->link);
    memory_free(default_allocator, cursor_session);
}

static void wayland_image_copy_capture_cursor_session_get_capture_session_request(struct wl_client *client, struct wl_resource *resource, uint32_t session_identifier) {
    Wayland_Image_Copy_Capture_Cursor_Session *cursor_session = wl_resource_get_user_data(resource);

    if (cursor_session == NULL) return;

    if (cursor_session->has_capture_session) {
        wl_resource_post_error(resource, EXT_IMAGE_COPY_CAPTURE_CURSOR_SESSION_V1_ERROR_DUPLICATE_SESSION, "get_capture_session sent twice");
        return;
    }

    uint32_t version                     = wl_resource_get_version(resource);
    struct wl_resource *session_resource = wl_resource_create(client, &ext_image_copy_capture_session_v1_interface, version, session_identifier);

    if (session_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Image_Copy_Capture_Session *session = memory_allocate(default_allocator, sizeof(Wayland_Image_Copy_Capture_Session));
    session->resource                           = session_resource;
    session->cursor_session                     = cursor_session;
    session->kind                               = WAYLAND_IMAGE_CAPTURE_SOURCE_KIND_CURSOR;
    session->stopped                            = cursor_session->stopped;
    session->dirty                              = true;

    cursor_session->capture_session     = session;
    cursor_session->has_capture_session = true;

    wl_list_insert(&wayland_state->image_copy_capture_sessions, &session->link);
    wl_resource_set_implementation(session_resource, &wayland_image_copy_capture_session_implementation, session, wayland_image_copy_capture_session_destroy_handler);

    if (session->stopped) {
        ext_image_copy_capture_session_v1_send_stopped(session_resource);
    } else {
        wayland_image_copy_capture_send_constraints(session);
    }
}

static void wayland_image_copy_capture_cursor_session_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static const struct ext_image_copy_capture_cursor_session_v1_interface wayland_image_copy_capture_cursor_session_implementation = {
    .destroy             = wayland_image_copy_capture_cursor_session_destroy_request,
    .get_capture_session = wayland_image_copy_capture_cursor_session_get_capture_session_request,
};

static void wayland_image_copy_capture_manager_create_session_request(struct wl_client *client, struct wl_resource *resource, uint32_t session_identifier, struct wl_resource *source_resource, uint32_t options) {
    if ((options & ~EXT_IMAGE_COPY_CAPTURE_MANAGER_V1_OPTIONS_PAINT_CURSORS) != 0) {
        wl_resource_post_error(resource, EXT_IMAGE_COPY_CAPTURE_MANAGER_V1_ERROR_INVALID_OPTION, "invalid image copy capture option flags");
        return;
    }

    Wayland_Image_Capture_Source *source = wayland_image_capture_source_from_resource(source_resource);
    uint32_t version                     = wl_resource_get_version(resource);
    struct wl_resource *session_resource = wl_resource_create(client, &ext_image_copy_capture_session_v1_interface, version, session_identifier);

    if (session_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    bool valid = (source != NULL && source->valid);

    Wayland_Image_Copy_Capture_Session *session = memory_allocate(default_allocator, sizeof(Wayland_Image_Copy_Capture_Session));
    session->resource                           = session_resource;
    session->kind                               = valid ? source->kind : WAYLAND_IMAGE_CAPTURE_SOURCE_KIND_NONE;
    session->output                             = valid ? source->output : NULL;
    session->window                             = valid ? source->window : NULL;
    session->paint_cursors                      = (options & EXT_IMAGE_COPY_CAPTURE_MANAGER_V1_OPTIONS_PAINT_CURSORS) != 0;
    session->stopped                            = !valid;
    session->dirty                              = true;

    wl_list_insert(&wayland_state->image_copy_capture_sessions, &session->link);
    wl_resource_set_implementation(session_resource, &wayland_image_copy_capture_session_implementation, session, wayland_image_copy_capture_session_destroy_handler);

    if (session->stopped) {
        ext_image_copy_capture_session_v1_send_stopped(session_resource);
    } else {
        wayland_image_copy_capture_send_constraints(session);
    }
}

static void wayland_image_copy_capture_manager_create_pointer_cursor_session_request(struct wl_client *client, struct wl_resource *resource, uint32_t session_identifier, struct wl_resource *source_resource, struct wl_resource *pointer_resource) {
    UNUSED(pointer_resource);

    Wayland_Image_Capture_Source *source = wayland_image_capture_source_from_resource(source_resource);
    uint32_t version                     = wl_resource_get_version(resource);
    struct wl_resource *cursor_resource  = wl_resource_create(client, &ext_image_copy_capture_cursor_session_v1_interface, version, session_identifier);

    if (cursor_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    bool valid = (source != NULL && source->valid);

    Wayland_Image_Copy_Capture_Cursor_Session *cursor_session = memory_allocate(default_allocator, sizeof(Wayland_Image_Copy_Capture_Cursor_Session));
    cursor_session->resource                                  = cursor_resource;
    cursor_session->kind                                      = valid ? source->kind : WAYLAND_IMAGE_CAPTURE_SOURCE_KIND_NONE;
    cursor_session->output                                    = valid ? source->output : NULL;
    cursor_session->window                                    = valid ? source->window : NULL;
    cursor_session->stopped                                   = !valid;

    wl_list_insert(&wayland_state->image_copy_capture_cursor_sessions, &cursor_session->link);
    wl_resource_set_implementation(cursor_resource, &wayland_image_copy_capture_cursor_session_implementation, cursor_session, wayland_image_copy_capture_cursor_session_destroy_handler);

    if (!cursor_session->stopped) {
        wayland_image_copy_capture_update_cursor_session(cursor_session);
    }
}

static void wayland_image_copy_capture_manager_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static const struct ext_image_copy_capture_manager_v1_interface wayland_image_copy_capture_manager_implementation = {
    .create_session                = wayland_image_copy_capture_manager_create_session_request,
    .create_pointer_cursor_session = wayland_image_copy_capture_manager_create_pointer_cursor_session_request,
    .destroy                       = wayland_image_copy_capture_manager_destroy_request,
};

static void wayland_image_copy_capture_manager_bind(struct wl_client *client, void *data, uint32_t version, uint32_t identifier) {
    UNUSED(data);

    uint32_t bound_version       = MIN(version, 1U);
    struct wl_resource *resource = wl_resource_create(client, &ext_image_copy_capture_manager_v1_interface, bound_version, identifier);

    if (resource == NULL) {
        wl_client_post_no_memory(client);
        return;
    }

    wl_resource_set_implementation(resource, &wayland_image_copy_capture_manager_implementation, NULL, NULL);
}

void wayland_image_copy_capture_handle_output_removed(Output *output) {
    if (wayland_state == NULL || output == NULL) return;

    Wayland_Image_Copy_Capture_Session *session = NULL;

    wl_list_for_each(session, &wayland_state->image_copy_capture_sessions, link) {
        if (session->kind == WAYLAND_IMAGE_CAPTURE_SOURCE_KIND_OUTPUT && session->output == output) {
            session->output = NULL;
            wayland_image_copy_capture_stop_session(session);
        }
    }

    Wayland_Image_Copy_Capture_Cursor_Session *cursor_session = NULL;

    wl_list_for_each(cursor_session, &wayland_state->image_copy_capture_cursor_sessions, link) {
        if (cursor_session->kind == WAYLAND_IMAGE_CAPTURE_SOURCE_KIND_OUTPUT && cursor_session->output == output) {
            cursor_session->output  = NULL;
            cursor_session->stopped = true;

            if (cursor_session->entered && cursor_session->resource != NULL) {
                cursor_session->entered = false;
                ext_image_copy_capture_cursor_session_v1_send_leave(cursor_session->resource);
            }

            if (cursor_session->capture_session != NULL) {
                wayland_image_copy_capture_stop_session(cursor_session->capture_session);
            }
        }
    }

    Wayland_Image_Copy_Capture_Frame *frame = NULL;

    wl_list_for_each(frame, &wayland_state->image_copy_capture_frames, link) {
        if (frame->session == NULL && frame->kind == WAYLAND_IMAGE_CAPTURE_SOURCE_KIND_OUTPUT && frame->output == output) {
            frame->output         = NULL;
            frame->source_stopped = true;

            if (frame->captured && !frame->finished) {
                wayland_image_copy_capture_frame_fail(frame, EXT_IMAGE_COPY_CAPTURE_FRAME_V1_FAILURE_REASON_STOPPED);
            }
        }
    }
}

void wayland_image_copy_capture_handle_output_resized(Output *output) {
    if (wayland_state == NULL || output == NULL) return;

    Wayland_Image_Copy_Capture_Session *session = NULL;

    wl_list_for_each(session, &wayland_state->image_copy_capture_sessions, link) {
        if (!session->stopped && session->kind == WAYLAND_IMAGE_CAPTURE_SOURCE_KIND_OUTPUT && session->output == output) {
            wayland_image_copy_capture_send_constraints(session);
            wayland_image_copy_capture_mark_session_dirty(session);
        }
    }

    Wayland_Image_Copy_Capture_Frame *frame = NULL;

    wl_list_for_each(frame, &wayland_state->image_copy_capture_frames, link) {
        if (frame->session == NULL && !frame->source_stopped && frame->captured && !frame->finished &&
            frame->kind == WAYLAND_IMAGE_CAPTURE_SOURCE_KIND_OUTPUT && frame->output == output) {
            wayland_image_copy_capture_schedule_frame(frame);
        }
    }

    wayland_image_copy_capture_handle_cursor_changed();
}

void wayland_image_copy_capture_handle_output_frame(Output *output) {
    if (wayland_state == NULL || output == NULL) return;

    Wayland_Image_Copy_Capture_Session *session = NULL;

    wl_list_for_each(session, &wayland_state->image_copy_capture_sessions, link) {
        if (!session->stopped && session->kind == WAYLAND_IMAGE_CAPTURE_SOURCE_KIND_OUTPUT && session->output == output) {
            wayland_image_copy_capture_mark_session_dirty(session);
        }
    }

    Wayland_Image_Copy_Capture_Frame *frame = NULL;

    wl_list_for_each(frame, &wayland_state->image_copy_capture_frames, link) {
        if (frame->session == NULL && !frame->source_stopped && frame->captured && !frame->finished &&
            frame->kind == WAYLAND_IMAGE_CAPTURE_SOURCE_KIND_OUTPUT && frame->output == output) {
            wayland_image_copy_capture_schedule_frame(frame);
        }
    }
}

void wayland_image_copy_capture_handle_window_closed(Managed_Window *window) {
    if (wayland_state == NULL || window == NULL) return;

    Wayland_Image_Copy_Capture_Session *session = NULL;

    wl_list_for_each(session, &wayland_state->image_copy_capture_sessions, link) {
        if (session->kind == WAYLAND_IMAGE_CAPTURE_SOURCE_KIND_TOPLEVEL && session->window == window) {
            session->window = NULL;
            wayland_image_copy_capture_stop_session(session);
        }
    }

    Wayland_Image_Copy_Capture_Cursor_Session *cursor_session = NULL;

    wl_list_for_each(cursor_session, &wayland_state->image_copy_capture_cursor_sessions, link) {
        if (cursor_session->kind == WAYLAND_IMAGE_CAPTURE_SOURCE_KIND_TOPLEVEL && cursor_session->window == window) {
            cursor_session->window  = NULL;
            cursor_session->stopped = true;

            if (cursor_session->entered && cursor_session->resource != NULL) {
                cursor_session->entered = false;
                ext_image_copy_capture_cursor_session_v1_send_leave(cursor_session->resource);
            }

            if (cursor_session->capture_session != NULL) {
                wayland_image_copy_capture_stop_session(cursor_session->capture_session);
            }
        }
    }

    Wayland_Image_Copy_Capture_Frame *frame = NULL;

    wl_list_for_each(frame, &wayland_state->image_copy_capture_frames, link) {
        if (frame->session == NULL && frame->kind == WAYLAND_IMAGE_CAPTURE_SOURCE_KIND_TOPLEVEL && frame->window == window) {
            frame->window         = NULL;
            frame->source_stopped = true;

            if (frame->captured && !frame->finished) {
                wayland_image_copy_capture_frame_fail(frame, EXT_IMAGE_COPY_CAPTURE_FRAME_V1_FAILURE_REASON_STOPPED);
            }
        }
    }
}

static bool wayland_image_copy_capture_surface_belongs_to_tree(const Wayland_Surface *root, const Wayland_Surface *target, int depth) {
    if (root == NULL || target == NULL || depth > 32) return false;
    if (root == target) return true;

    Wayland_Subsurface *subsurface = NULL;

    wl_list_for_each(subsurface, &root->subsurfaces_below, link) {
        if (wayland_image_copy_capture_surface_belongs_to_tree(subsurface->surface, target, depth + 1)) {
            return true;
        }
    }

    wl_list_for_each(subsurface, &root->subsurfaces_above, link) {
        if (wayland_image_copy_capture_surface_belongs_to_tree(subsurface->surface, target, depth + 1)) {
            return true;
        }
    }

    return false;
}

void wayland_image_copy_capture_handle_surface_committed(Wayland_Surface *surface) {
    if (wayland_state == NULL || !wayland_state->initialized || surface == NULL) return;

    if (surface == wayland_state->cursor_surface) {
        wayland_image_copy_capture_handle_cursor_changed();
    }

    Wayland_Image_Copy_Capture_Session *session = NULL;

    wl_list_for_each(session, &wayland_state->image_copy_capture_sessions, link) {
        if (session->stopped) continue;

        if (session->kind == WAYLAND_IMAGE_CAPTURE_SOURCE_KIND_OUTPUT) {
            wayland_image_copy_capture_mark_session_dirty(session);
        } else if (session->kind == WAYLAND_IMAGE_CAPTURE_SOURCE_KIND_TOPLEVEL && session->window != NULL &&
                   wayland_image_copy_capture_surface_belongs_to_tree(session->window->surface, surface, 0)) {
            int width  = 0;
            int height = 0;

            if (wayland_image_copy_capture_get_session_dimensions(session, &width, &height) &&
                (width != session->last_advertised_width || height != session->last_advertised_height)) {
                wayland_image_copy_capture_send_constraints(session);
            }

            wayland_image_copy_capture_mark_session_dirty(session);
        }
    }

    Wayland_Image_Copy_Capture_Frame *frame = NULL;

    wl_list_for_each(frame, &wayland_state->image_copy_capture_frames, link) {
        if (frame->session != NULL || frame->source_stopped || !frame->captured || frame->finished) continue;

        if (frame->kind == WAYLAND_IMAGE_CAPTURE_SOURCE_KIND_OUTPUT) {
            wayland_image_copy_capture_schedule_frame(frame);
        } else if (frame->kind == WAYLAND_IMAGE_CAPTURE_SOURCE_KIND_TOPLEVEL && frame->window != NULL &&
                   wayland_image_copy_capture_surface_belongs_to_tree(frame->window->surface, surface, 0)) {
            wayland_image_copy_capture_schedule_frame(frame);
        }
    }
}

void wayland_image_copy_capture_handle_cursor_changed(void) {
    if (wayland_state == NULL || !wayland_state->initialized) return;

    Wayland_Image_Copy_Capture_Cursor_Session *cursor_session = NULL;

    wl_list_for_each(cursor_session, &wayland_state->image_copy_capture_cursor_sessions, link) {
        wayland_image_copy_capture_update_cursor_session(cursor_session);
    }

    Wayland_Image_Copy_Capture_Session *session = NULL;

    wl_list_for_each(session, &wayland_state->image_copy_capture_sessions, link) {
        if (session->stopped) continue;

        if (session->kind == WAYLAND_IMAGE_CAPTURE_SOURCE_KIND_CURSOR) {
            int width  = 0;
            int height = 0;

            if (wayland_image_copy_capture_get_session_dimensions(session, &width, &height) &&
                (width != session->last_advertised_width || height != session->last_advertised_height)) {
                wayland_image_copy_capture_send_constraints(session);
            }

            wayland_image_copy_capture_mark_session_dirty(session);
        } else if (session->paint_cursors) {
            wayland_image_copy_capture_mark_session_dirty(session);
        }
    }

    Wayland_Image_Copy_Capture_Frame *frame = NULL;

    wl_list_for_each(frame, &wayland_state->image_copy_capture_frames, link) {
        if (frame->session != NULL || frame->source_stopped || !frame->captured || frame->finished) continue;

        if (frame->kind == WAYLAND_IMAGE_CAPTURE_SOURCE_KIND_CURSOR || frame->paint_cursors) {
            wayland_image_copy_capture_schedule_frame(frame);
        }
    }
}

void wayland_image_copy_capture_mark_all_dirty(void) {
    if (wayland_state == NULL || !wayland_state->initialized) return;

    Wayland_Image_Copy_Capture_Session *session = NULL;

    wl_list_for_each(session, &wayland_state->image_copy_capture_sessions, link) {
        if (!session->stopped) {
            wayland_image_copy_capture_mark_session_dirty(session);
        }
    }

    Wayland_Image_Copy_Capture_Frame *frame = NULL;

    wl_list_for_each(frame, &wayland_state->image_copy_capture_frames, link) {
        if (frame->session == NULL && !frame->source_stopped && frame->captured && !frame->finished) {
            wayland_image_copy_capture_schedule_frame(frame);
        }
    }

    wayland_image_copy_capture_handle_cursor_changed();
}

bool wayland_image_copy_capture_initialize(void) {
    if (wayland_state->display == NULL) return false;

    wayland_state->image_copy_capture_manager_global = wl_global_create(wayland_state->display,
                                                                        &ext_image_copy_capture_manager_v1_interface,
                                                                        1,
                                                                        NULL,
                                                                        wayland_image_copy_capture_manager_bind);
    return wayland_state->image_copy_capture_manager_global != NULL;
}

void wayland_image_copy_capture_shutdown(void) {
    if (wayland_state == NULL) return;

    Wayland_Image_Copy_Capture_Frame *frame = NULL;

    wl_list_for_each(frame, &wayland_state->image_copy_capture_frames, link) {
        wayland_image_copy_capture_frame_cancel_idle(frame);
    }

    if (wayland_state->image_copy_capture_manager_global != NULL) {
        wl_global_destroy(wayland_state->image_copy_capture_manager_global);
        wayland_state->image_copy_capture_manager_global = NULL;
    }
}
