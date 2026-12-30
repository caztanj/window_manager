bool wayland_xdg_surface_validate_commit(Wayland_Xdg_Surface *xdg_surface, bool attaching_non_null_buffer);
void wayland_xdg_surface_handle_commit(Wayland_Xdg_Surface *xdg_surface);
void wayland_xdg_surface_handle_surface_destroy(Wayland_Surface *surface);
bool wayland_session_lock_surface_validate_commit_pre(Wayland_Surface *surface, const Wayland_Surface_State *state);
bool wayland_session_lock_surface_validate_commit_post(Wayland_Surface *surface);
void wayland_session_lock_surface_handle_commit(Wayland_Surface *surface);
Output *wayland_session_lock_surface_get_output(const Wayland_Surface *surface);
void wayland_session_lock_handle_surface_destroy(Wayland_Surface *surface);
void wayland_seat_clear_surface_focus(Wayland_Surface *surface);
void wayland_seat_clear_surface_touch_focus(Wayland_Surface *surface);
void wayland_seat_cancel_drag_for_surface(Wayland_Surface *surface);
void wayland_tablet_clear_surface_focus(Wayland_Surface *surface);
void wayland_tablet_handle_cursor_surface_offset(Wayland_Surface *surface, int offset_x, int offset_y);
bool wayland_tablet_surface_is_active_cursor(const Wayland_Surface *surface);
void wayland_activation_clear_surface(Wayland_Surface *surface);
bool wayland_drm_syncobj_validate_commit(Wayland_Surface *surface, const Wayland_Surface_State *state);
int wayland_drm_syncobj_export_acquire_sync_file(Wayland_Drm_Syncobj_Timeline *timeline, u64 point);
void wayland_drm_syncobj_signal_release_point(Wayland_Drm_Syncobj_Timeline *timeline, u64 point, int render_sync_file_descriptor);
void wayland_drm_syncobj_surface_release_current(Wayland_Surface *surface);
void wayland_drm_syncobj_clear_state(Wayland_Surface_State *state);
Wayland_Drm_Syncobj_Timeline *wayland_drm_syncobj_timeline_ref(Wayland_Drm_Syncobj_Timeline *timeline);
void wayland_drm_syncobj_timeline_unref(Wayland_Drm_Syncobj_Timeline *timeline);
void wayland_output_send_surface_enter(Wayland_Surface *surface, Output *output);
void wayland_output_send_surface_leave(Wayland_Surface *surface, Output *output);
void wayland_presentation_discard_feedback_list(struct wl_list *feedback_list);

static bool wayland_region_rectangles_intersect(Rectangle_Integer a, Rectangle_Integer b) {
    return a.x < b.x + b.width &&
           a.x + a.width > b.x &&
           a.y < b.y + b.height &&
           a.y + a.height > b.y;
}

static void wayland_region_append_rectangle(Wayland_Region_Data *region, Rectangle_Integer rectangle) {
    if (rectangle.width <= 0 || rectangle.height <= 0) return;

    if (region->rectangle_count >= MAXIMUM_REGION_RECTANGLES) return;

    region->rectangles[region->rectangle_count++] = rectangle;
}

static void wayland_region_add_rectangle(Wayland_Region_Data *region, Rectangle_Integer rectangle) {
    if (region == NULL || rectangle.width <= 0 || rectangle.height <= 0) return;

    for (int i = 0; i < region->rectangle_count; i++) {
        Rectangle_Integer existing = region->rectangles[i];

        if (rectangle.x >= existing.x &&
            rectangle.y >= existing.y &&
            rectangle.x + rectangle.width <= existing.x + existing.width &&
            rectangle.y + rectangle.height <= existing.y + existing.height) {
            return;
        }
    }

    wayland_region_append_rectangle(region, rectangle);
}

static void wayland_region_subtract_rectangle(Wayland_Region_Data *region, Rectangle_Integer cut) {
    if (region == NULL || cut.width <= 0 || cut.height <= 0) return;

    Wayland_Region_Data output = { 0 };

    for (int i = 0; i < region->rectangle_count; i++) {
        Rectangle_Integer current = region->rectangles[i];

        if (!wayland_region_rectangles_intersect(current, cut)) {
            wayland_region_append_rectangle(&output, current);
            continue;
        }

        int current_left   = current.x;
        int current_top    = current.y;
        int current_right  = current.x + current.width;
        int current_bottom = current.y + current.height;

        int overlap_left   = MAX(current_left, cut.x);
        int overlap_top    = MAX(current_top, cut.y);
        int overlap_right  = MIN(current_right, cut.x + cut.width);
        int overlap_bottom = MIN(current_bottom, cut.y + cut.height);

        if (overlap_top > current_top) {
            wayland_region_append_rectangle(&output, (Rectangle_Integer) {
                .x      = current_left,
                .y      = current_top,
                .width  = current_right - current_left,
                .height = overlap_top - current_top,
            });
        }

        if (overlap_bottom < current_bottom) {
            wayland_region_append_rectangle(&output, (Rectangle_Integer) {
                .x      = current_left,
                .y      = overlap_bottom,
                .width  = current_right - current_left,
                .height = current_bottom - overlap_bottom,
            });
        }

        if (overlap_left > current_left) {
            wayland_region_append_rectangle(&output, (Rectangle_Integer) {
                .x      = current_left,
                .y      = overlap_top,
                .width  = overlap_left - current_left,
                .height = overlap_bottom - overlap_top,
            });
        }

        if (overlap_right < current_right) {
            wayland_region_append_rectangle(&output, (Rectangle_Integer) {
                .x      = overlap_right,
                .y      = overlap_top,
                .width  = current_right - overlap_right,
                .height = overlap_bottom - overlap_top,
            });
        }
    }

    *region = output;
}

bool wayland_region_contains_point(const Wayland_Region_Data *region, int x, int y) {
    if (region == NULL) return false;

    for (int i = 0; i < region->rectangle_count; i++) {
        if (rectangle_integer_contains_point(region->rectangles[i], x, y)) {
            return true;
        }
    }

    return false;
}

bool wayland_surface_accepts_input_at(const Wayland_Surface *surface, float64 local_x, float64 local_y) {
    if (surface == NULL || !surface->mapped) return false;

    if (local_x < 0.0 || local_y < 0.0 || local_x >= (float64)surface->width || local_y >= (float64)surface->height) {
        return false;
    }

    if (!surface->has_input_region) {
        return true;
    }

    return wayland_region_contains_point(&surface->input_region, (int)local_x, (int)local_y);
}

static bool wayland_buffer_transform_swaps_dimensions(u32 transform) {
    return transform == WL_OUTPUT_TRANSFORM_90 ||
           transform == WL_OUTPUT_TRANSFORM_270 ||
           transform == WL_OUTPUT_TRANSFORM_FLIPPED_90 ||
           transform == WL_OUTPUT_TRANSFORM_FLIPPED_270;
}

static void wayland_frame_callback_destroy_handler(struct wl_resource *resource) {
    Wayland_Frame_Callback *callback = wl_resource_get_user_data(resource);

    if (callback == NULL) return;

    wl_list_remove(&callback->link);
    memory_free(default_allocator, callback);
}

static void wayland_callback_list_destroy(struct wl_list *list) {
    Wayland_Frame_Callback *callback = NULL;
    Wayland_Frame_Callback *temporary_callback = NULL;

    wl_list_for_each_safe(callback, temporary_callback, list, link) {
        wl_resource_set_user_data(callback->resource, NULL);
        wl_list_remove(&callback->link);
        memory_free(default_allocator, callback);
    }
}

static void wayland_callback_list_fire_done(struct wl_list *list, u32 callback_data) {
    Wayland_Frame_Callback *callback = NULL;
    Wayland_Frame_Callback *temporary_callback = NULL;

    wl_list_for_each_safe(callback, temporary_callback, list, link) {
        wl_callback_send_done(callback->resource, callback_data);
        wl_resource_destroy(callback->resource);
    }
}

static void wayland_state_buffer_destroy_listener(struct wl_listener *listener, void *data) {
    UNUSED(data);

    Wayland_Surface_State *state       = wl_container_of(listener, state, buffer_destroy_listener);
    state->buffer_resource             = NULL;
    state->has_buffer_destroy_listener = false;
    wl_list_remove(&listener->link);
}

static void wayland_surface_state_initialize(Wayland_Surface_State *state) {
    memset(state, 0, sizeof(*state));
    state->buffer_scale     = 1;
    state->buffer_transform = WL_OUTPUT_TRANSFORM_NORMAL;
    wl_list_init(&state->frame_callbacks);
    wl_list_init(&state->release_callbacks);
    wl_list_init(&state->presentation_feedbacks);
}

static void wayland_surface_state_clear_buffer(Wayland_Surface_State *state) {
    if (state->has_buffer_destroy_listener) {
        wl_list_remove(&state->buffer_destroy_listener.link);
        state->has_buffer_destroy_listener = false;
    }

    state->buffer_resource = NULL;
}

static void wayland_surface_state_reset(Wayland_Surface_State *state) {
    wayland_surface_state_clear_buffer(state);
    wayland_callback_list_destroy(&state->frame_callbacks);
    wayland_callback_list_destroy(&state->release_callbacks);
    wayland_presentation_discard_feedback_list(&state->presentation_feedbacks);
    wayland_drm_syncobj_clear_state(state);
    state->has_new_buffer           = false;
    state->buffer_x                 = 0;
    state->buffer_y                 = 0;
    state->has_offset               = false;
    state->buffer_scale             = 1;
    state->has_buffer_scale         = false;
    state->buffer_transform         = WL_OUTPUT_TRANSFORM_NORMAL;
    state->has_buffer_transform     = false;
    state->has_damage               = false;
    state->has_input_region_update  = false;
    state->has_input_region         = false;
    state->has_opaque_region_update        = false;
    state->has_opaque_region               = false;
    state->has_viewport_source_update      = false;
    state->has_viewport_source             = false;
    state->has_viewport_destination_update = false;
    state->has_viewport_destination        = false;
    state->has_content_type_update         = false;
    state->content_type                    = WP_CONTENT_TYPE_V1_TYPE_NONE;
    state->has_tearing_hint_update         = false;
    state->tearing_hint                    = WP_TEARING_CONTROL_V1_PRESENTATION_HINT_VSYNC;
    state->has_xwayland_serial_update      = false;
    state->xwayland_serial                 = 0;
}

static void wayland_surface_state_merge_into(Wayland_Surface_State *destination, Wayland_Surface_State *source) {
    if (source->has_new_buffer) {
        struct wl_resource *buffer_resource = source->buffer_resource;
        wayland_surface_state_clear_buffer(source);
        source->has_new_buffer = false;

        wayland_surface_state_clear_buffer(destination);
        destination->buffer_resource = buffer_resource;
        destination->has_new_buffer  = true;

        if (buffer_resource != NULL) {
            destination->buffer_destroy_listener.notify = wayland_state_buffer_destroy_listener;
            wl_resource_add_destroy_listener(buffer_resource, &destination->buffer_destroy_listener);
            destination->has_buffer_destroy_listener = true;
        }
    }

    if (source->has_offset) {
        destination->buffer_x   = source->buffer_x;
        destination->buffer_y   = source->buffer_y;
        destination->has_offset = true;
        source->buffer_x        = 0;
        source->buffer_y        = 0;
        source->has_offset      = false;
    }

    if (source->has_buffer_scale) {
        destination->buffer_scale     = source->buffer_scale;
        destination->has_buffer_scale = true;
        source->has_buffer_scale      = false;
    }

    if (source->has_buffer_transform) {
        destination->buffer_transform     = source->buffer_transform;
        destination->has_buffer_transform = true;
        source->has_buffer_transform      = false;
    }

    if (source->has_damage) {
        destination->has_damage = true;
        source->has_damage      = false;
    }

    if (source->has_input_region_update) {
        destination->has_input_region_update = true;
        destination->has_input_region        = source->has_input_region;
        destination->input_region            = source->input_region;
        source->has_input_region_update      = false;
    }

    if (source->has_opaque_region_update) {
        destination->has_opaque_region_update = true;
        destination->has_opaque_region        = source->has_opaque_region;
        destination->opaque_region            = source->opaque_region;
        source->has_opaque_region_update      = false;
    }

    if (!wl_list_empty(&source->frame_callbacks)) {
        wl_list_insert_list(destination->frame_callbacks.prev, &source->frame_callbacks);
        wl_list_init(&source->frame_callbacks);
    }

    if (!wl_list_empty(&source->release_callbacks)) {
        wayland_callback_list_fire_done(&destination->release_callbacks, 0);
        wl_list_insert_list(destination->release_callbacks.prev, &source->release_callbacks);
        wl_list_init(&source->release_callbacks);
    }

    if (!wl_list_empty(&source->presentation_feedbacks) || source->has_new_buffer) {
        wayland_presentation_discard_feedback_list(&destination->presentation_feedbacks);

        if (!wl_list_empty(&source->presentation_feedbacks)) {
            wl_list_insert_list(destination->presentation_feedbacks.prev, &source->presentation_feedbacks);
            wl_list_init(&source->presentation_feedbacks);
        }
    }

    if (source->has_viewport_source_update) {
        destination->has_viewport_source_update = true;
        destination->has_viewport_source        = source->has_viewport_source;
        destination->viewport_source_x          = source->viewport_source_x;
        destination->viewport_source_y          = source->viewport_source_y;
        destination->viewport_source_width      = source->viewport_source_width;
        destination->viewport_source_height     = source->viewport_source_height;
        source->has_viewport_source_update      = false;
    }

    if (source->has_viewport_destination_update) {
        destination->has_viewport_destination_update = true;
        destination->has_viewport_destination        = source->has_viewport_destination;
        destination->viewport_destination_width      = source->viewport_destination_width;
        destination->viewport_destination_height     = source->viewport_destination_height;
        source->has_viewport_destination_update      = false;
    }

    if (source->has_content_type_update) {
        destination->has_content_type_update = true;
        destination->content_type            = source->content_type;
        source->has_content_type_update      = false;
    }

    if (source->has_tearing_hint_update) {
        destination->has_tearing_hint_update = true;
        destination->tearing_hint            = source->tearing_hint;
        source->has_tearing_hint_update      = false;
    }

    if (source->has_xwayland_serial_update) {
        destination->has_xwayland_serial_update = true;
        destination->xwayland_serial            = source->xwayland_serial;
        source->has_xwayland_serial_update      = false;
    }

    if (source->has_acquire_point) {
        if (destination->acquire_timeline != NULL) {
            wayland_drm_syncobj_timeline_unref(destination->acquire_timeline);
        }

        destination->acquire_timeline  = source->acquire_timeline;
        destination->acquire_point     = source->acquire_point;
        destination->has_acquire_point = true;
        source->acquire_timeline       = NULL;
        source->acquire_point          = 0;
        source->has_acquire_point      = false;
    }

    if (source->has_release_point) {
        if (destination->release_timeline != NULL) {
            wayland_drm_syncobj_timeline_unref(destination->release_timeline);
        }

        destination->release_timeline  = source->release_timeline;
        destination->release_point     = source->release_point;
        destination->has_release_point = true;
        source->release_timeline       = NULL;
        source->release_point          = 0;
        source->has_release_point      = false;
    }
}

static void wayland_current_buffer_destroy_listener(struct wl_listener *listener, void *data) {
    UNUSED(data);

    Wayland_Surface *surface                     = wl_container_of(listener, surface, current_buffer_destroy_listener);
    surface->current_buffer_resource             = NULL;
    surface->has_current_buffer_destroy_listener = false;
    surface->current_buffer_is_dmabuf            = false;
    wl_list_remove(&listener->link);
    wayland_callback_list_fire_done(&surface->current_release_callbacks, 0);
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
    wayland_drm_syncobj_surface_release_current(surface);
    wayland_callback_list_fire_done(&surface->current_release_callbacks, 0);
}

void wayland_surface_send_preferred_buffer_properties(Wayland_Surface *surface, Output *output) {
    if (surface == NULL || output == NULL) return;

    wayland_fractional_scale_send_preferred_scale(surface, output);

#ifdef WL_SURFACE_PREFERRED_BUFFER_SCALE_SINCE_VERSION
    if (surface->resource == NULL) return;

    uint32_t version = wl_resource_get_version(surface->resource);

    if (version < WL_SURFACE_PREFERRED_BUFFER_SCALE_SINCE_VERSION) return;

    int preferred_scale     = backend_output_get_integer_scale(output);
    u32 preferred_transform = WL_OUTPUT_TRANSFORM_NORMAL;

    if (surface->last_preferred_buffer_scale != preferred_scale) {
        surface->last_preferred_buffer_scale = preferred_scale;
        wl_surface_send_preferred_buffer_scale(surface->resource, preferred_scale);
    }

    if (surface->last_preferred_buffer_transform != preferred_transform) {
        surface->last_preferred_buffer_transform = preferred_transform;
        wl_surface_send_preferred_buffer_transform(surface->resource, preferred_transform);
    }
#endif
}

static void wayland_surface_update_entered_output(Wayland_Surface *surface, Output *output) {
    if (surface == NULL) return;

    if (surface->entered_output == output) return;

    if (surface->entered_output != NULL) {
        wayland_output_send_surface_leave(surface, surface->entered_output);
        surface->entered_output = NULL;
    }

    if (output != NULL) {
        surface->entered_output = output;
        wayland_output_send_surface_enter(surface, output);
        wayland_surface_send_preferred_buffer_properties(surface, output);
    }
}

static bool wayland_surface_is_effectively_synchronized(Wayland_Surface *surface) {
    Wayland_Surface *current = surface;
    int depth                = 0;

    while (current != NULL && current->subsurface_data != NULL && depth < 64) {
        if (current->subsurface_data->synchronized) {
            return true;
        }

        current = current->subsurface_data->parent;
        depth += 1;
    }

    return false;
}

static void wayland_surface_detach_child_subsurfaces(struct wl_list *list) {
    Wayland_Subsurface *subsurface = NULL;
    Wayland_Subsurface *temporary_subsurface = NULL;

    wl_list_for_each_safe(subsurface, temporary_subsurface, list, link) {
        wl_list_remove(&subsurface->link);
        wl_list_init(&subsurface->link);
        wl_list_remove(&subsurface->pending_link);
        wl_list_init(&subsurface->pending_link);
        subsurface->parent = NULL;
    }
}

static void wayland_surface_apply_state(Wayland_Surface *surface, Wayland_Surface_State *state);

static void wayland_surface_sync_subsurface_list(struct wl_list *active_list, struct wl_list *pending_list) {
    wl_list_init(active_list);

    Wayland_Subsurface *subsurface = NULL;

    wl_list_for_each(subsurface, pending_list, pending_link) {
        wl_list_remove(&subsurface->link);
        wl_list_insert(active_list->prev, &subsurface->link);
        subsurface->position_x   = subsurface->pending_position_x;
        subsurface->position_y   = subsurface->pending_position_y;
        subsurface->above_parent = subsurface->pending_above_parent;
    }
}

static void wayland_surface_apply_cached_children(Wayland_Surface *parent, struct wl_list *active_list) {
    Wayland_Subsurface *subsurface = NULL;

    wl_list_for_each(subsurface, active_list, link) {
        if (subsurface->parent != parent || subsurface->surface == NULL) continue;

        if (subsurface->has_cached_state) {
            subsurface->has_cached_state = false;
            wayland_surface_apply_state(subsurface->surface, &subsurface->cached);
        }
    }
}

static bool wayland_surface_update_viewport_geometry(Wayland_Surface *surface) {
    if (surface->has_viewport_source && !surface->has_viewport_destination) {
        if ((surface->viewport_source_width & 0xFF) != 0 || (surface->viewport_source_height & 0xFF) != 0) {
            if (surface->viewport != NULL && surface->viewport->resource != NULL) {
                wl_resource_post_error(surface->viewport->resource, WP_VIEWPORT_ERROR_BAD_SIZE, "source size must be integer when destination is unset");
            }

            return false;
        }
    }

    if (!surface->mapped || surface->buffer_width <= 0 || surface->buffer_height <= 0) {
        surface->source_rectangle = (Rectangle_Float) { 0.0f, 0.0f, 1.0f, 1.0f };
        return true;
    }

    int transformed_width  = surface->buffer_width;
    int transformed_height = surface->buffer_height;

    if (wayland_buffer_transform_swaps_dimensions(surface->buffer_transform)) {
        int temporary      = transformed_width;
        transformed_width  = transformed_height;
        transformed_height = temporary;
    }

    int scale = MAX(1, surface->buffer_scale);

    if (surface->has_viewport_source) {
        s64 source_right_scaled  = ((s64)surface->viewport_source_x + (s64)surface->viewport_source_width) * (s64)scale;
        s64 source_bottom_scaled = ((s64)surface->viewport_source_y + (s64)surface->viewport_source_height) * (s64)scale;

        if (source_right_scaled > (s64)transformed_width * 256 ||
            source_bottom_scaled > (s64)transformed_height * 256) {
            if (surface->viewport != NULL && surface->viewport->resource != NULL) {
                wl_resource_post_error(surface->viewport->resource, WP_VIEWPORT_ERROR_OUT_OF_BUFFER, "viewport source extends outside buffer");
            }

            return false;
        }

        float64 content_width  = (float64)transformed_width / (float64)scale;
        float64 content_height = (float64)transformed_height / (float64)scale;

        surface->source_rectangle = (Rectangle_Float) {
            .x      = (float32)(wl_fixed_to_double(surface->viewport_source_x) / content_width),
            .y      = (float32)(wl_fixed_to_double(surface->viewport_source_y) / content_height),
            .width  = (float32)(wl_fixed_to_double(surface->viewport_source_width) / content_width),
            .height = (float32)(wl_fixed_to_double(surface->viewport_source_height) / content_height),
        };
    } else {
        surface->source_rectangle = (Rectangle_Float) { 0.0f, 0.0f, 1.0f, 1.0f };
    }

    if (surface->has_viewport_destination) {
        surface->width  = MAX(1, surface->viewport_destination_width);
        surface->height = MAX(1, surface->viewport_destination_height);
    } else if (surface->has_viewport_source) {
        surface->width  = MAX(1, wl_fixed_to_int(surface->viewport_source_width));
        surface->height = MAX(1, wl_fixed_to_int(surface->viewport_source_height));
    } else {
        surface->width  = MAX(1, transformed_width / scale);
        surface->height = MAX(1, transformed_height / scale);
    }

    return true;
}

static void wayland_surface_apply_state(Wayland_Surface *surface, Wayland_Surface_State *state) {
    if (surface == NULL || state == NULL) return;

    bool attaching_non_null_buffer = state->has_new_buffer && state->buffer_resource != NULL;

#ifdef WL_SURFACE_GET_RELEASE_SINCE_VERSION
    if (!wl_list_empty(&state->release_callbacks) && !attaching_non_null_buffer) {
        wl_resource_post_error(surface->resource, WL_SURFACE_ERROR_NO_BUFFER, "get_release requires a non-null buffer");
        wayland_callback_list_destroy(&state->release_callbacks);
        return;
    }
#endif

    if (surface->xdg_surface != NULL) {
        if (!wayland_xdg_surface_validate_commit(surface->xdg_surface, attaching_non_null_buffer)) {
            return;
        }
    }

    if (!wayland_session_lock_surface_validate_commit_pre(surface, state)) {
        return;
    }

    if (!wayland_drm_syncobj_validate_commit(surface, state)) {
        return;
    }

    if (!wayland_xwayland_surface_handle_commit(surface, state)) {
        return;
    }

    bool has_explicit_sync                        = state->has_acquire_point && state->has_release_point;
    Wayland_Drm_Syncobj_Timeline *acquire_timeline = NULL;
    u64 acquire_point                             = 0;
    Wayland_Drm_Syncobj_Timeline *release_timeline = NULL;
    u64 release_point                             = 0;

    if (has_explicit_sync) {
        acquire_timeline         = state->acquire_timeline;
        acquire_point            = state->acquire_point;
        release_timeline         = state->release_timeline;
        release_point            = state->release_point;
        state->acquire_timeline  = NULL;
        state->acquire_point     = 0;
        state->has_acquire_point = false;
        state->release_timeline  = NULL;
        state->release_point     = 0;
        state->has_release_point = false;
    } else {
        wayland_drm_syncobj_clear_state(state);
    }

    if (state->has_buffer_scale) {
        surface->buffer_scale   = state->buffer_scale;
        state->has_buffer_scale = false;
    }

    if (state->has_buffer_transform) {
        surface->buffer_transform   = state->buffer_transform;
        state->has_buffer_transform = false;
    }

    if (state->has_viewport_source_update) {
        surface->has_viewport_source      = state->has_viewport_source;
        surface->viewport_source_x        = state->viewport_source_x;
        surface->viewport_source_y        = state->viewport_source_y;
        surface->viewport_source_width    = state->viewport_source_width;
        surface->viewport_source_height   = state->viewport_source_height;
        state->has_viewport_source_update = false;
    }

    if (state->has_viewport_destination_update) {
        surface->has_viewport_destination      = state->has_viewport_destination;
        surface->viewport_destination_width    = state->viewport_destination_width;
        surface->viewport_destination_height   = state->viewport_destination_height;
        state->has_viewport_destination_update = false;
    }

    if (state->has_content_type_update) {
        surface->current_content_type  = state->content_type;
        state->has_content_type_update = false;
    }

    if (state->has_tearing_hint_update) {
        surface->current_tearing_hint  = state->tearing_hint;
        state->has_tearing_hint_update = false;
    }

    if (state->has_offset) {
        if (surface->role == WAYLAND_SURFACE_ROLE_TABLET_TOOL_CURSOR) {
            wayland_tablet_handle_cursor_surface_offset(surface, state->buffer_x, state->buffer_y);
        } else {
            surface->buffer_offset_x += state->buffer_x;
            surface->buffer_offset_y += state->buffer_y;
        }

        state->buffer_x   = 0;
        state->buffer_y   = 0;
        state->has_offset = false;
    }

    if (state->has_input_region_update) {
        surface->has_input_region      = state->has_input_region;
        surface->input_region          = state->input_region;
        state->has_input_region_update = false;
    }

    if (state->has_opaque_region_update) {
        surface->has_opaque_region      = state->has_opaque_region;
        surface->opaque_region          = state->opaque_region;
        state->has_opaque_region_update = false;
    }

    if (state->has_new_buffer) {
        struct wl_resource *buffer_resource = state->buffer_resource;
        wayland_surface_state_clear_buffer(state);
        state->has_new_buffer = false;

        if (buffer_resource == NULL) {
            wayland_surface_release_current_buffer(surface);
            renderer_destroy_texture(&surface->texture);
            surface->has_single_pixel_color = false;
            surface->single_pixel_color     = (Color_Rgba) { 0 };
            surface->buffer_width           = 0;
            surface->buffer_height          = 0;
            surface->width                  = 0;
            surface->height                 = 0;
            surface->buffer_offset_x        = 0;
            surface->buffer_offset_y        = 0;
            surface->mapped                 = false;
        } else {
            bool has_viewport                = (surface->has_viewport_source || surface->has_viewport_destination);
            int scale                        = MAX(1, surface->buffer_scale);
            struct wl_shm_buffer *shm_buffer = wl_shm_buffer_get(buffer_resource);

            if (shm_buffer != NULL) {
                int buffer_width  = wl_shm_buffer_get_width(shm_buffer);
                int buffer_height = wl_shm_buffer_get_height(shm_buffer);

                if (!has_viewport && surface->resource != NULL && ((buffer_width % scale) != 0 || (buffer_height % scale) != 0)) {
                    wl_resource_post_error(surface->resource, WL_SURFACE_ERROR_INVALID_SIZE, "buffer size is not divisible by buffer_scale");
                    return;
                }

                wayland_surface_release_current_buffer(surface);
                surface->has_single_pixel_color = false;
                surface->single_pixel_color     = (Color_Rgba) { 0 };

                wl_shm_buffer_begin_access(shm_buffer);
                int buffer_stride  = wl_shm_buffer_get_stride(shm_buffer);
                u32 buffer_format  = wl_shm_buffer_get_format(shm_buffer);
                const void *pixels = wl_shm_buffer_get_data(shm_buffer);

                bool uploaded = renderer_upload_shm_texture(&surface->texture, pixels, buffer_width, buffer_height, buffer_stride, buffer_format);
                wl_shm_buffer_end_access(shm_buffer);

                wl_buffer_send_release(buffer_resource);
                wayland_callback_list_fire_done(&state->release_callbacks, 0);

                if (uploaded) {
                    surface->buffer_width  = buffer_width;
                    surface->buffer_height = buffer_height;
                    surface->mapped        = true;
                }
            } else {
                Wayland_Dmabuf_Buffer *dmabuf_buffer = wayland_dmabuf_buffer_from_resource(buffer_resource);

                if (dmabuf_buffer != NULL) {
                    if (!has_viewport && surface->resource != NULL && ((dmabuf_buffer->width % scale) != 0 || (dmabuf_buffer->height % scale) != 0)) {
                        wl_resource_post_error(surface->resource, WL_SURFACE_ERROR_INVALID_SIZE, "dmabuf size is not divisible by buffer_scale");
                        return;
                    }

                    Renderer_Texture next_texture = { 0 };
                    bool imported = renderer_import_dmabuf_texture(&next_texture, dmabuf_buffer);

                    if (imported) {
                        struct wl_resource *previous_buffer = surface->current_buffer_resource;
                        bool previous_was_dmabuf            = surface->current_buffer_is_dmabuf;

                        if (surface->has_current_buffer_destroy_listener) {
                            wl_list_remove(&surface->current_buffer_destroy_listener.link);
                            surface->has_current_buffer_destroy_listener = false;
                        }

                        wayland_callback_list_fire_done(&surface->current_release_callbacks, 0);

                        if (!wl_list_empty(&state->release_callbacks)) {
                            wl_list_insert_list(surface->current_release_callbacks.prev, &state->release_callbacks);
                            wl_list_init(&state->release_callbacks);
                        }

                        renderer_destroy_texture(&surface->texture);
                        surface->texture                  = next_texture;
                        surface->has_single_pixel_color   = false;
                        surface->single_pixel_color       = (Color_Rgba) { 0 };
                        surface->current_buffer_resource  = buffer_resource;
                        surface->current_buffer_is_dmabuf = true;

                        surface->current_buffer_destroy_listener.notify = wayland_current_buffer_destroy_listener;
                        wl_resource_add_destroy_listener(buffer_resource, &surface->current_buffer_destroy_listener);
                        surface->has_current_buffer_destroy_listener = true;

                        if (previous_buffer != NULL && previous_buffer != buffer_resource && previous_was_dmabuf) {
                            wl_buffer_send_release(previous_buffer);
                        }

                        wayland_drm_syncobj_surface_release_current(surface);

                        if (surface->pending_acquire_sync_file_descriptor >= 0) {
                            close(surface->pending_acquire_sync_file_descriptor);
                            surface->pending_acquire_sync_file_descriptor = -1;
                        }

                        if (has_explicit_sync) {
                            surface->pending_acquire_sync_file_descriptor = wayland_drm_syncobj_export_acquire_sync_file(acquire_timeline, acquire_point);
                            surface->current_release_timeline             = wayland_drm_syncobj_timeline_ref(release_timeline);
                            surface->current_release_point                = release_point;
                            surface->has_current_release_point            = true;
                            has_explicit_sync                             = false;
                        }

                        surface->buffer_width  = dmabuf_buffer->width;
                        surface->buffer_height = dmabuf_buffer->height;
                        surface->mapped        = true;
                    } else {
                        if (has_explicit_sync) {
                            wayland_drm_syncobj_signal_release_point(release_timeline, release_point, -1);
                            has_explicit_sync = false;
                        }

                        wl_buffer_send_release(buffer_resource);
                        wayland_callback_list_fire_done(&state->release_callbacks, 0);
                    }
                } else {
                    Wayland_Single_Pixel_Buffer *single_pixel_buffer = wayland_single_pixel_buffer_from_resource(buffer_resource);

                    if (single_pixel_buffer != NULL) {
                        if (!has_viewport && surface->resource != NULL && (1 % scale) != 0) {
                            wl_resource_post_error(surface->resource, WL_SURFACE_ERROR_INVALID_SIZE, "single-pixel buffer size is not divisible by buffer_scale");
                            return;
                        }

                        wayland_surface_release_current_buffer(surface);
                        renderer_destroy_texture(&surface->texture);

                        surface->has_single_pixel_color = true;
                        surface->single_pixel_color     = (Color_Rgba) {
                            .red   = (float32)((float64)single_pixel_buffer->red / 4294967295.0),
                            .green = (float32)((float64)single_pixel_buffer->green / 4294967295.0),
                            .blue  = (float32)((float64)single_pixel_buffer->blue / 4294967295.0),
                            .alpha = (float32)((float64)single_pixel_buffer->alpha / 4294967295.0),
                        };
                        surface->buffer_width  = 1;
                        surface->buffer_height = 1;
                        surface->mapped        = true;

                        wl_buffer_send_release(buffer_resource);
                        wayland_callback_list_fire_done(&state->release_callbacks, 0);
                    } else {
                        wl_buffer_send_release(buffer_resource);
                        wayland_callback_list_fire_done(&state->release_callbacks, 0);
                    }
                }
            }
        }
    }

    if (acquire_timeline != NULL) {
        wayland_drm_syncobj_timeline_unref(acquire_timeline);
    }

    if (release_timeline != NULL) {
        if (has_explicit_sync) {
            wayland_drm_syncobj_signal_release_point(release_timeline, release_point, -1);
        }

        wayland_drm_syncobj_timeline_unref(release_timeline);
    }

    if (!wayland_surface_update_viewport_geometry(surface)) {
        return;
    }

    if (!wayland_session_lock_surface_validate_commit_post(surface)) {
        return;
    }

    state->has_damage = false;

    if (!wl_list_empty(&state->frame_callbacks)) {
        wl_list_insert_list(surface->active_frame_callbacks.prev, &state->frame_callbacks);
        wl_list_init(&state->frame_callbacks);
    }

    wayland_presentation_discard_feedback_list(&surface->committed_presentation_feedbacks);

    if (surface->mapped) {
        if (!wl_list_empty(&state->presentation_feedbacks)) {
            wl_list_insert_list(surface->committed_presentation_feedbacks.prev, &state->presentation_feedbacks);
            wl_list_init(&state->presentation_feedbacks);
        }
    } else {
        wayland_presentation_discard_feedback_list(&state->presentation_feedbacks);
    }

    if (surface->mapped) {
        Output *lock_output = wayland_session_lock_surface_get_output(surface);
        wayland_surface_update_entered_output(surface, lock_output != NULL ? lock_output : backend_get_primary_output());
    } else {
        wayland_surface_update_entered_output(surface, NULL);
    }

    wayland_surface_sync_subsurface_list(&surface->subsurfaces_below, &surface->pending_subsurfaces_below);
    wayland_surface_sync_subsurface_list(&surface->subsurfaces_above, &surface->pending_subsurfaces_above);
    wayland_surface_apply_cached_children(surface, &surface->subsurfaces_below);
    wayland_surface_apply_cached_children(surface, &surface->subsurfaces_above);

    if (surface->xdg_surface != NULL) {
        wayland_xdg_surface_handle_commit(surface->xdg_surface);
    }

    if (surface->role == WAYLAND_SURFACE_ROLE_SESSION_LOCK) {
        wayland_session_lock_surface_handle_commit(surface);
    }

    if (surface->role == WAYLAND_SURFACE_ROLE_XWAYLAND) {
        xwayland_handle_surface_committed(surface);
    }

    wayland_image_copy_capture_handle_surface_committed(surface);
    backend_schedule_all_outputs();
}

static void wayland_surface_destroy_handler(struct wl_resource *resource) {
    Wayland_Surface *surface = wl_resource_get_user_data(resource);

    if (surface == NULL) return;

    wayland_seat_clear_surface_focus(surface);
    wayland_seat_clear_surface_touch_focus(surface);
    wayland_seat_cancel_drag_for_surface(surface);
    wayland_tablet_clear_surface_focus(surface);
    wayland_activation_clear_surface(surface);

    if (surface->entered_output != NULL) {
        wayland_output_send_surface_leave(surface, surface->entered_output);
        surface->entered_output = NULL;
    }

    if (wayland_state->cursor_surface == surface) {
        wayland_state->cursor_surface   = NULL;
        wayland_state->cursor_hotspot_x = 0;
        wayland_state->cursor_hotspot_y = 0;
        wayland_image_copy_capture_handle_cursor_changed();
    }

    if (wayland_state->drag_icon == surface) {
        wayland_state->drag_icon = NULL;
    }

    if (surface->viewport != NULL) {
        surface->viewport->surface = NULL;
        surface->viewport          = NULL;
    }

    wayland_fractional_scale_handle_surface_destroy(surface);

    if (surface->content_type != NULL) {
        surface->content_type->surface = NULL;
        surface->content_type          = NULL;
    }

    if (surface->tearing_control != NULL) {
        surface->tearing_control->surface = NULL;
        surface->tearing_control          = NULL;
    }

    if (surface->syncobj_surface != NULL) {
        surface->syncobj_surface->surface = NULL;
        surface->syncobj_surface          = NULL;
    }

    if (surface->pending_acquire_sync_file_descriptor >= 0) {
        close(surface->pending_acquire_sync_file_descriptor);
        surface->pending_acquire_sync_file_descriptor = -1;
    }

    if (surface->xdg_surface != NULL) {
        wayland_xdg_surface_handle_surface_destroy(surface);
    }

    if (surface->xwayland_surface != NULL || surface->role == WAYLAND_SURFACE_ROLE_XWAYLAND) {
        wayland_xwayland_surface_handle_surface_destroy(surface);
    }

    if (surface->role == WAYLAND_SURFACE_ROLE_SESSION_LOCK) {
        wayland_session_lock_handle_surface_destroy(surface);
    }

    if (surface->subsurface_data != NULL) {
        wayland_surface_state_reset(&surface->subsurface_data->cached);
        surface->subsurface_data->has_cached_state = false;
        surface->subsurface_data->surface          = NULL;
        surface->subsurface_data                   = NULL;
    }

    wayland_surface_detach_child_subsurfaces(&surface->subsurfaces_below);
    wayland_surface_detach_child_subsurfaces(&surface->subsurfaces_above);

    wayland_surface_state_reset(&surface->pending);
    wayland_callback_list_destroy(&surface->pending_frame_callbacks);
    wayland_callback_list_destroy(&surface->active_frame_callbacks);
    wayland_callback_list_destroy(&surface->current_release_callbacks);
    wayland_presentation_discard_feedback_list(&surface->committed_presentation_feedbacks);

    wayland_surface_release_current_buffer(surface);
    renderer_destroy_texture(&surface->texture);
    surface->has_single_pixel_color = false;

    wl_list_remove(&surface->link);
    memory_free(default_allocator, surface);
}

static void wayland_surface_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_surface_attach_request(struct wl_client *client, struct wl_resource *resource, struct wl_resource *buffer_resource, int32_t x, int32_t y) {
    UNUSED(client);

    uint32_t version = wl_resource_get_version(resource);

    if (version >= WL_SURFACE_OFFSET_SINCE_VERSION && (x != 0 || y != 0)) {
        wl_resource_post_error(resource, WL_SURFACE_ERROR_INVALID_OFFSET, "non-zero offset in wl_surface.attach is invalid on version 5+");
        return;
    }

    Wayland_Surface *surface = wl_resource_get_user_data(resource);

    wayland_surface_state_clear_buffer(&surface->pending);

    surface->pending.buffer_resource = buffer_resource;
    surface->pending.has_new_buffer  = true;

    if (version < WL_SURFACE_OFFSET_SINCE_VERSION && (x != 0 || y != 0)) {
        surface->pending.buffer_x   = x;
        surface->pending.buffer_y   = y;
        surface->pending.has_offset = true;
    }

    if (buffer_resource != NULL) {
        surface->pending.buffer_destroy_listener.notify = wayland_state_buffer_destroy_listener;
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

    Wayland_Surface *surface    = wl_resource_get_user_data(resource);
    surface->pending.has_damage = true;
}

static void wayland_surface_frame_request(struct wl_client *client, struct wl_resource *resource, uint32_t callback_id) {
    Wayland_Surface *surface              = wl_resource_get_user_data(resource);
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

    Wayland_Surface *surface                  = wl_resource_get_user_data(resource);
    surface->pending.has_opaque_region_update = true;

    if (region_resource == NULL) {
        surface->pending.has_opaque_region = false;
        memset(&surface->pending.opaque_region, 0, sizeof(surface->pending.opaque_region));
    } else {
        Wayland_Region *region             = wl_resource_get_user_data(region_resource);
        surface->pending.has_opaque_region = true;
        surface->pending.opaque_region     = region->data;
    }
}

static void wayland_surface_set_input_region_request(struct wl_client *client, struct wl_resource *resource, struct wl_resource *region_resource) {
    UNUSED(client);

    Wayland_Surface *surface = wl_resource_get_user_data(resource);

    if (wayland_tablet_surface_is_active_cursor(surface)) {
        return;
    }

    surface->pending.has_input_region_update = true;

    if (region_resource == NULL) {
        surface->pending.has_input_region = false;
        memset(&surface->pending.input_region, 0, sizeof(surface->pending.input_region));
    } else {
        Wayland_Region *region            = wl_resource_get_user_data(region_resource);
        surface->pending.has_input_region = true;
        surface->pending.input_region     = region->data;
    }
}

static void wayland_surface_commit_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);

    Wayland_Surface *surface = wl_resource_get_user_data(resource);

    if (surface->subsurface_data != NULL && wayland_surface_is_effectively_synchronized(surface)) {
        Wayland_Subsurface *subsurface = surface->subsurface_data;
        wayland_surface_state_merge_into(&subsurface->cached, &surface->pending);
        subsurface->has_cached_state = true;
        return;
    }

    wayland_surface_apply_state(surface, &surface->pending);
}

static void wayland_surface_set_buffer_transform_request(struct wl_client *client, struct wl_resource *resource, int32_t transform) {
    UNUSED(client);

    if (transform < WL_OUTPUT_TRANSFORM_NORMAL || transform > WL_OUTPUT_TRANSFORM_FLIPPED_270) {
        wl_resource_post_error(resource, WL_SURFACE_ERROR_INVALID_TRANSFORM, "invalid buffer transform");
        return;
    }

    Wayland_Surface *surface              = wl_resource_get_user_data(resource);
    surface->pending.buffer_transform     = (u32)transform;
    surface->pending.has_buffer_transform = true;
}

static void wayland_surface_set_buffer_scale_request(struct wl_client *client, struct wl_resource *resource, int32_t scale) {
    UNUSED(client);

    if (scale <= 0) {
        wl_resource_post_error(resource, WL_SURFACE_ERROR_INVALID_SCALE, "buffer scale must be positive");
        return;
    }

    Wayland_Surface *surface          = wl_resource_get_user_data(resource);
    surface->pending.buffer_scale     = scale;
    surface->pending.has_buffer_scale = true;
}

static void wayland_surface_damage_buffer_request(struct wl_client *client, struct wl_resource *resource, int32_t x, int32_t y, int32_t width, int32_t height) {
    UNUSED(client);
    UNUSED(x);
    UNUSED(y);
    UNUSED(width);
    UNUSED(height);

    Wayland_Surface *surface    = wl_resource_get_user_data(resource);
    surface->pending.has_damage = true;
}

static void wayland_surface_offset_request(struct wl_client *client, struct wl_resource *resource, int32_t x, int32_t y) {
    UNUSED(client);

    Wayland_Surface *surface    = wl_resource_get_user_data(resource);
    surface->pending.buffer_x   = x;
    surface->pending.buffer_y   = y;
    surface->pending.has_offset = true;
}

#ifdef WL_SURFACE_GET_RELEASE_SINCE_VERSION
static void wayland_surface_get_release_request(struct wl_client *client, struct wl_resource *resource, uint32_t callback_id) {
    Wayland_Surface *surface              = wl_resource_get_user_data(resource);
    struct wl_resource *callback_resource = wl_resource_create(client, &wl_callback_interface, 1, callback_id);

    if (callback_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Frame_Callback *callback = memory_allocate(default_allocator, sizeof(Wayland_Frame_Callback));
    callback->resource               = callback_resource;

    wl_list_insert(surface->pending.release_callbacks.prev, &callback->link);
    wl_resource_set_implementation(callback_resource, NULL, callback, wayland_frame_callback_destroy_handler);
}
#endif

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
#ifdef WL_SURFACE_GET_RELEASE_SINCE_VERSION
    .get_release          = wayland_surface_get_release_request,
#endif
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
    wayland_region_add_rectangle(&region->data, (Rectangle_Integer) { x, y, width, height });
}

static void wayland_region_subtract_request(struct wl_client *client, struct wl_resource *resource, int32_t x, int32_t y, int32_t width, int32_t height) {
    UNUSED(client);

    Wayland_Region *region = wl_resource_get_user_data(resource);
    wayland_region_subtract_rectangle(&region->data, (Rectangle_Integer) { x, y, width, height });
}

static const struct wl_region_interface wayland_region_implementation = {
    .destroy  = wayland_region_destroy_request,
    .add      = wayland_region_add_request,
    .subtract = wayland_region_subtract_request,
};

static void wayland_compositor_create_surface_request(struct wl_client *client, struct wl_resource *resource, uint32_t surface_id) {
    uint32_t version                     = wl_resource_get_version(resource);
    struct wl_resource *surface_resource = wl_resource_create(client, &wl_surface_interface, version, surface_id);

    if (surface_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Surface *surface                 = memory_allocate(default_allocator, sizeof(Wayland_Surface));
    surface->resource                        = surface_resource;
    surface->buffer_scale                    = 1;
    surface->buffer_transform                = WL_OUTPUT_TRANSFORM_NORMAL;
    surface->source_rectangle                = (Rectangle_Float) { 0.0f, 0.0f, 1.0f, 1.0f };
    surface->last_preferred_buffer_scale         = 1;
    surface->last_preferred_buffer_transform     = WL_OUTPUT_TRANSFORM_NORMAL;
    surface->pending_acquire_sync_file_descriptor = -1;
    surface->last_render_sync_file_descriptor     = -1;

    wayland_surface_state_initialize(&surface->pending);
    wl_list_init(&surface->pending_frame_callbacks);
    wl_list_init(&surface->active_frame_callbacks);
    wl_list_init(&surface->current_release_callbacks);
    wl_list_init(&surface->committed_presentation_feedbacks);
    wl_list_init(&surface->subsurfaces_below);
    wl_list_init(&surface->subsurfaces_above);
    wl_list_init(&surface->pending_subsurfaces_below);
    wl_list_init(&surface->pending_subsurfaces_above);
    wl_list_insert(&wayland_state->surfaces, &surface->link);

    wl_resource_set_implementation(surface_resource, &wayland_surface_implementation, surface, wayland_surface_destroy_handler);
}

static void wayland_compositor_create_region_request(struct wl_client *client, struct wl_resource *resource, uint32_t region_id) {
    uint32_t version                    = wl_resource_get_version(resource);
    struct wl_resource *region_resource = wl_resource_create(client, &wl_region_interface, version, region_id);

    if (region_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Region *region = memory_allocate(default_allocator, sizeof(Wayland_Region));
    region->resource       = region_resource;

    wl_resource_set_implementation(region_resource, &wayland_region_implementation, region, wayland_region_destroy_handler);
}

#ifdef WL_COMPOSITOR_RELEASE_SINCE_VERSION
static void wayland_compositor_release_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}
#endif

static const struct wl_compositor_interface wayland_compositor_implementation = {
    .create_surface = wayland_compositor_create_surface_request,
    .create_region  = wayland_compositor_create_region_request,
#ifdef WL_COMPOSITOR_RELEASE_SINCE_VERSION
    .release        = wayland_compositor_release_request,
#endif
};

static uint32_t wayland_compositor_supported_version(void) {
#ifdef WL_COMPOSITOR_RELEASE_SINCE_VERSION
    return 7U;
#elif defined(WL_SURFACE_PREFERRED_BUFFER_SCALE_SINCE_VERSION)
    return 6U;
#else
    return 5U;
#endif
}

static void wayland_compositor_bind(struct wl_client *client, void *data, uint32_t version, uint32_t id) {
    UNUSED(data);

    uint32_t bound_version       = MIN(version, wayland_compositor_supported_version());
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

    wayland_surface_state_reset(&subsurface->cached);
    subsurface->has_cached_state = false;

    if (subsurface->surface != NULL) {
        if (subsurface->surface->role == WAYLAND_SURFACE_ROLE_SUBSURFACE) {
            subsurface->surface->role = WAYLAND_SURFACE_ROLE_NONE;
        }

        subsurface->surface->subsurface_data = NULL;
    }

    wl_list_remove(&subsurface->link);
    wl_list_remove(&subsurface->pending_link);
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

    Wayland_Subsurface *subsurface = wl_resource_get_user_data(resource);
    Wayland_Surface *sibling       = (sibling_resource != NULL) ? wl_resource_get_user_data(sibling_resource) : NULL;

    if (subsurface->parent == NULL || sibling == NULL) {
        wl_resource_post_error(resource, WL_SUBSURFACE_ERROR_BAD_SURFACE, "invalid subsurface sibling");
        return;
    }

    if (sibling == subsurface->surface) return;

    if (sibling == subsurface->parent) {
        wl_list_remove(&subsurface->pending_link);
        wl_list_insert(&subsurface->parent->pending_subsurfaces_above, &subsurface->pending_link);
        subsurface->pending_above_parent = true;
        return;
    }

    Wayland_Subsurface *sibling_subsurface = sibling->subsurface_data;

    if (sibling_subsurface == NULL || sibling_subsurface->parent != subsurface->parent) {
        wl_resource_post_error(resource, WL_SUBSURFACE_ERROR_BAD_SURFACE, "sibling surface does not share parent");
        return;
    }

    wl_list_remove(&subsurface->pending_link);
    wl_list_insert(&sibling_subsurface->pending_link, &subsurface->pending_link);
    subsurface->pending_above_parent = sibling_subsurface->pending_above_parent;
}

static void wayland_subsurface_place_below_request(struct wl_client *client, struct wl_resource *resource, struct wl_resource *sibling_resource) {
    UNUSED(client);

    Wayland_Subsurface *subsurface = wl_resource_get_user_data(resource);
    Wayland_Surface *sibling       = (sibling_resource != NULL) ? wl_resource_get_user_data(sibling_resource) : NULL;

    if (subsurface->parent == NULL || sibling == NULL) {
        wl_resource_post_error(resource, WL_SUBSURFACE_ERROR_BAD_SURFACE, "invalid subsurface sibling");
        return;
    }

    if (sibling == subsurface->surface) return;

    if (sibling == subsurface->parent) {
        wl_list_remove(&subsurface->pending_link);
        wl_list_insert(subsurface->parent->pending_subsurfaces_below.prev, &subsurface->pending_link);
        subsurface->pending_above_parent = false;
        return;
    }

    Wayland_Subsurface *sibling_subsurface = sibling->subsurface_data;

    if (sibling_subsurface == NULL || sibling_subsurface->parent != subsurface->parent) {
        wl_resource_post_error(resource, WL_SUBSURFACE_ERROR_BAD_SURFACE, "sibling surface does not share parent");
        return;
    }

    wl_list_remove(&subsurface->pending_link);
    wl_list_insert(sibling_subsurface->pending_link.prev, &subsurface->pending_link);
    subsurface->pending_above_parent = sibling_subsurface->pending_above_parent;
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

    if (subsurface->surface != NULL && subsurface->has_cached_state &&
        !wayland_surface_is_effectively_synchronized(subsurface->surface)) {
        subsurface->has_cached_state = false;
        wayland_surface_apply_state(subsurface->surface, &subsurface->cached);
    }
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

static bool wayland_surface_is_ancestor_of(Wayland_Surface *possible_ancestor, Wayland_Surface *surface) {
    Wayland_Surface *current = surface;
    int depth                = 0;

    while (current != NULL && current->subsurface_data != NULL && depth < 64) {
        if (current->subsurface_data->parent == possible_ancestor) {
            return true;
        }

        current = current->subsurface_data->parent;
        depth += 1;
    }

    return false;
}

static void wayland_subcompositor_get_subsurface_request(struct wl_client *client, struct wl_resource *resource, uint32_t subsurface_id, struct wl_resource *surface_resource, struct wl_resource *parent_resource) {
    Wayland_Surface *surface = wl_resource_get_user_data(surface_resource);
    Wayland_Surface *parent  = wl_resource_get_user_data(parent_resource);

    if (surface == NULL || parent == NULL || surface == parent ||
        surface->role != WAYLAND_SURFACE_ROLE_NONE || surface->xdg_surface != NULL ||
        wayland_surface_is_ancestor_of(surface, parent)) {
        wl_resource_post_error(resource, WL_SUBCOMPOSITOR_ERROR_BAD_SURFACE, "invalid subsurface");
        return;
    }

    struct wl_resource *subsurface_resource = wl_resource_create(client, &wl_subsurface_interface, 1, subsurface_id);

    if (subsurface_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Subsurface *subsurface   = memory_allocate(default_allocator, sizeof(Wayland_Subsurface));
    subsurface->resource             = subsurface_resource;
    subsurface->surface              = surface;
    subsurface->parent               = parent;
    subsurface->above_parent         = true;
    subsurface->pending_above_parent = true;
    subsurface->synchronized         = true;
    wayland_surface_state_initialize(&subsurface->cached);

    surface->role            = WAYLAND_SURFACE_ROLE_SUBSURFACE;
    surface->subsurface_data = subsurface;

    wl_list_insert(parent->subsurfaces_above.prev, &subsurface->link);
    wl_list_insert(parent->pending_subsurfaces_above.prev, &subsurface->pending_link);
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
        wayland_callback_list_fire_done(&surface->active_frame_callbacks, time_milliseconds);
    }
}

bool wayland_compositor_initialize(void) {
    wl_display_init_shm(wayland_state->display);
    wl_display_add_shm_format(wayland_state->display, WL_SHM_FORMAT_ABGR8888);
    wl_display_add_shm_format(wayland_state->display, WL_SHM_FORMAT_XBGR8888);

    uint32_t compositor_version         = wayland_compositor_supported_version();
    wayland_state->compositor_global    = wl_global_create(wayland_state->display, &wl_compositor_interface, compositor_version, NULL, wayland_compositor_bind);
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
