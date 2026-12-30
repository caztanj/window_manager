#if defined(WINDOW_MANAGER_LIBDRM_HAS_SYNCOBJ_TIMELINE)
#include <xf86drm.h>
#endif

Wayland_Drm_Syncobj_Timeline *wayland_drm_syncobj_timeline_ref(Wayland_Drm_Syncobj_Timeline *timeline) {
    if (timeline != NULL) {
        timeline->reference_count += 1;
    }

    return timeline;
}

void wayland_drm_syncobj_timeline_unref(Wayland_Drm_Syncobj_Timeline *timeline) {
    if (timeline == NULL) return;

    timeline->reference_count -= 1;

    if (timeline->reference_count > 0) return;

#if defined(WINDOW_MANAGER_LIBDRM_HAS_SYNCOBJ_TIMELINE)
    if (timeline->has_kernel_handle && wayland_state != NULL && wayland_state->drm_syncobj_file_descriptor >= 0) {
        drmSyncobjDestroy(wayland_state->drm_syncobj_file_descriptor, timeline->syncobj_handle);
    }
#endif

    wl_list_remove(&timeline->link);
    memory_free(default_allocator, timeline);
}

static void wayland_drm_syncobj_timeline_destroy_handler(struct wl_resource *resource) {
    Wayland_Drm_Syncobj_Timeline_Resource *timeline_resource = wl_resource_get_user_data(resource);

    if (timeline_resource == NULL) return;

    wayland_drm_syncobj_timeline_unref(timeline_resource->timeline);
    memory_free(default_allocator, timeline_resource);
}

static void wayland_drm_syncobj_timeline_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static const struct wp_linux_drm_syncobj_timeline_v1_interface wayland_drm_syncobj_timeline_implementation = {
    .destroy = wayland_drm_syncobj_timeline_destroy_request,
};

static void wayland_drm_syncobj_surface_destroy_handler(struct wl_resource *resource) {
    Wayland_Drm_Syncobj_Surface *syncobj_surface = wl_resource_get_user_data(resource);

    if (syncobj_surface == NULL) return;

    if (syncobj_surface->surface != NULL) {
        Wayland_Surface *surface = syncobj_surface->surface;

        if (surface->syncobj_surface == syncobj_surface) {
            surface->syncobj_surface = NULL;
        }

        if (surface->pending.acquire_timeline != NULL) {
            wayland_drm_syncobj_timeline_unref(surface->pending.acquire_timeline);
            surface->pending.acquire_timeline = NULL;
        }

        surface->pending.has_acquire_point = false;
        surface->pending.acquire_point     = 0;

        if (surface->pending.release_timeline != NULL) {
            wayland_drm_syncobj_timeline_unref(surface->pending.release_timeline);
            surface->pending.release_timeline = NULL;
        }

        surface->pending.has_release_point = false;
        surface->pending.release_point     = 0;
    }

    memory_free(default_allocator, syncobj_surface);
}

static void wayland_drm_syncobj_surface_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_drm_syncobj_surface_set_acquire_point_request(struct wl_client *client, struct wl_resource *resource, struct wl_resource *timeline_wl_resource, uint32_t point_high, uint32_t point_low) {
    UNUSED(client);

    Wayland_Drm_Syncobj_Surface *syncobj_surface = wl_resource_get_user_data(resource);

    if (syncobj_surface == NULL || syncobj_surface->surface == NULL) {
        wl_resource_post_error(resource, WP_LINUX_DRM_SYNCOBJ_SURFACE_V1_ERROR_NO_SURFACE, "associated wl_surface was destroyed");
        return;
    }

    Wayland_Drm_Syncobj_Timeline_Resource *timeline_resource = wl_resource_get_user_data(timeline_wl_resource);

    if (timeline_resource == NULL || timeline_resource->timeline == NULL) return;

    Wayland_Surface *surface = syncobj_surface->surface;

    if (surface->pending.acquire_timeline != NULL) {
        wayland_drm_syncobj_timeline_unref(surface->pending.acquire_timeline);
    }

    surface->pending.acquire_timeline  = wayland_drm_syncobj_timeline_ref(timeline_resource->timeline);
    surface->pending.acquire_point     = ((u64)point_high << 32) | (u64)point_low;
    surface->pending.has_acquire_point = true;
}

static void wayland_drm_syncobj_surface_set_release_point_request(struct wl_client *client, struct wl_resource *resource, struct wl_resource *timeline_wl_resource, uint32_t point_high, uint32_t point_low) {
    UNUSED(client);

    Wayland_Drm_Syncobj_Surface *syncobj_surface = wl_resource_get_user_data(resource);

    if (syncobj_surface == NULL || syncobj_surface->surface == NULL) {
        wl_resource_post_error(resource, WP_LINUX_DRM_SYNCOBJ_SURFACE_V1_ERROR_NO_SURFACE, "associated wl_surface was destroyed");
        return;
    }

    Wayland_Drm_Syncobj_Timeline_Resource *timeline_resource = wl_resource_get_user_data(timeline_wl_resource);

    if (timeline_resource == NULL || timeline_resource->timeline == NULL) return;

    Wayland_Surface *surface = syncobj_surface->surface;

    if (surface->pending.release_timeline != NULL) {
        wayland_drm_syncobj_timeline_unref(surface->pending.release_timeline);
    }

    surface->pending.release_timeline  = wayland_drm_syncobj_timeline_ref(timeline_resource->timeline);
    surface->pending.release_point     = ((u64)point_high << 32) | (u64)point_low;
    surface->pending.has_release_point = true;
}

static const struct wp_linux_drm_syncobj_surface_v1_interface wayland_drm_syncobj_surface_implementation = {
    .destroy           = wayland_drm_syncobj_surface_destroy_request,
    .set_acquire_point = wayland_drm_syncobj_surface_set_acquire_point_request,
    .set_release_point = wayland_drm_syncobj_surface_set_release_point_request,
};

static void wayland_drm_syncobj_manager_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_drm_syncobj_manager_get_surface_request(struct wl_client *client, struct wl_resource *resource, uint32_t syncobj_surface_identifier, struct wl_resource *surface_resource) {
    Wayland_Surface *surface = wl_resource_get_user_data(surface_resource);

    if (surface == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    if (surface->syncobj_surface != NULL) {
        wl_resource_post_error(resource, WP_LINUX_DRM_SYNCOBJ_MANAGER_V1_ERROR_SURFACE_EXISTS, "wl_surface already has a wp_linux_drm_syncobj_surface_v1");
        return;
    }

    uint32_t version                            = wl_resource_get_version(resource);
    struct wl_resource *syncobj_surface_wl_item = wl_resource_create(client, &wp_linux_drm_syncobj_surface_v1_interface, version, syncobj_surface_identifier);

    if (syncobj_surface_wl_item == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Drm_Syncobj_Surface *syncobj_surface = memory_allocate(default_allocator, sizeof(Wayland_Drm_Syncobj_Surface));
    syncobj_surface->resource                    = syncobj_surface_wl_item;
    syncobj_surface->surface                     = surface;
    surface->syncobj_surface                     = syncobj_surface;

    wl_resource_set_implementation(syncobj_surface_wl_item, &wayland_drm_syncobj_surface_implementation, syncobj_surface, wayland_drm_syncobj_surface_destroy_handler);
}

static void wayland_drm_syncobj_manager_import_timeline_request(struct wl_client *client, struct wl_resource *resource, uint32_t timeline_identifier, int32_t file_descriptor) {
    u32 syncobj_handle     = 0;
    bool has_kernel_handle = false;

    if (wayland_state->drm_syncobj_use_synthetic_handles) {
        if (file_descriptor >= 0) close(file_descriptor);
        syncobj_handle    = ++wayland_state->drm_syncobj_synthetic_handle_counter;
        has_kernel_handle = false;
    } else {
#if defined(WINDOW_MANAGER_LIBDRM_HAS_SYNCOBJ_TIMELINE)
        if (wayland_state->drm_syncobj_file_descriptor < 0 || file_descriptor < 0) {
            if (file_descriptor >= 0) close(file_descriptor);
            wl_resource_post_error(resource, WP_LINUX_DRM_SYNCOBJ_MANAGER_V1_ERROR_INVALID_TIMELINE, "DRM syncobj device is unavailable");
            return;
        }

        int import_result = drmSyncobjFDToHandle(wayland_state->drm_syncobj_file_descriptor, file_descriptor, &syncobj_handle);
        close(file_descriptor);

        if (import_result != 0 || syncobj_handle == 0) {
            wl_resource_post_error(resource, WP_LINUX_DRM_SYNCOBJ_MANAGER_V1_ERROR_INVALID_TIMELINE, "failed to import DRM syncobj timeline");
            return;
        }

        has_kernel_handle = true;
#else
        if (file_descriptor >= 0) close(file_descriptor);
        wl_resource_post_error(resource, WP_LINUX_DRM_SYNCOBJ_MANAGER_V1_ERROR_INVALID_TIMELINE, "DRM syncobj support is unavailable");
        return;
#endif
    }

    Wayland_Drm_Syncobj_Timeline *timeline = NULL;

    if (has_kernel_handle) {
        Wayland_Drm_Syncobj_Timeline *candidate = NULL;

        wl_list_for_each(candidate, &wayland_state->drm_syncobj_timelines, link) {
            if (candidate->has_kernel_handle && candidate->syncobj_handle == syncobj_handle) {
                timeline = wayland_drm_syncobj_timeline_ref(candidate);
                break;
            }
        }
    }

    if (timeline == NULL) {
        timeline                    = memory_allocate(default_allocator, sizeof(Wayland_Drm_Syncobj_Timeline));
        timeline->reference_count   = 1;
        timeline->syncobj_handle    = syncobj_handle;
        timeline->has_kernel_handle = has_kernel_handle;
        wl_list_insert(&wayland_state->drm_syncobj_timelines, &timeline->link);
    }

    uint32_t version                     = wl_resource_get_version(resource);
    struct wl_resource *timeline_wl_item = wl_resource_create(client, &wp_linux_drm_syncobj_timeline_v1_interface, version, timeline_identifier);

    if (timeline_wl_item == NULL) {
        wayland_drm_syncobj_timeline_unref(timeline);
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Drm_Syncobj_Timeline_Resource *timeline_resource = memory_allocate(default_allocator, sizeof(Wayland_Drm_Syncobj_Timeline_Resource));
    timeline_resource->resource                              = timeline_wl_item;
    timeline_resource->timeline                              = timeline;

    wl_resource_set_implementation(timeline_wl_item, &wayland_drm_syncobj_timeline_implementation, timeline_resource, wayland_drm_syncobj_timeline_destroy_handler);
}

static const struct wp_linux_drm_syncobj_manager_v1_interface wayland_drm_syncobj_manager_implementation = {
    .destroy         = wayland_drm_syncobj_manager_destroy_request,
    .get_surface     = wayland_drm_syncobj_manager_get_surface_request,
    .import_timeline = wayland_drm_syncobj_manager_import_timeline_request,
};

static void wayland_drm_syncobj_manager_bind(struct wl_client *client, void *data, uint32_t version, uint32_t identifier) {
    UNUSED(data);

    uint32_t bound_version       = MIN(version, 1U);
    struct wl_resource *resource = wl_resource_create(client, &wp_linux_drm_syncobj_manager_v1_interface, bound_version, identifier);

    if (resource == NULL) {
        wl_client_post_no_memory(client);
        return;
    }

    wl_resource_set_implementation(resource, &wayland_drm_syncobj_manager_implementation, NULL, NULL);
}

bool wayland_drm_syncobj_validate_commit(Wayland_Surface *surface, const Wayland_Surface_State *state) {
    if (surface == NULL || state == NULL) return true;

    bool attaching_non_null_buffer = state->has_new_buffer && state->buffer_resource != NULL;
    bool has_acquire               = state->has_acquire_point;
    bool has_release               = state->has_release_point;
    bool has_syncobj_surface       = (surface->syncobj_surface != NULL && surface->syncobj_surface->resource != NULL);

    if ((has_acquire || has_release) && !attaching_non_null_buffer) {
        struct wl_resource *error_resource = has_syncobj_surface ? surface->syncobj_surface->resource : surface->resource;
        wl_resource_post_error(error_resource, WP_LINUX_DRM_SYNCOBJ_SURFACE_V1_ERROR_NO_BUFFER, "explicit sync points require a non-null buffer");
        return false;
    }

    if (!attaching_non_null_buffer) return true;

    bool is_dmabuf = (wayland_dmabuf_buffer_from_resource(state->buffer_resource) != NULL);

    if ((has_acquire || has_release) && !is_dmabuf) {
        struct wl_resource *error_resource = has_syncobj_surface ? surface->syncobj_surface->resource : surface->resource;
        wl_resource_post_error(error_resource, WP_LINUX_DRM_SYNCOBJ_SURFACE_V1_ERROR_UNSUPPORTED_BUFFER, "buffer does not support explicit synchronization");
        return false;
    }

    if (has_syncobj_surface && is_dmabuf) {
        if (!has_acquire) {
            wl_resource_post_error(surface->syncobj_surface->resource, WP_LINUX_DRM_SYNCOBJ_SURFACE_V1_ERROR_NO_ACQUIRE_POINT, "missing acquire timeline point");
            return false;
        }

        if (!has_release) {
            wl_resource_post_error(surface->syncobj_surface->resource, WP_LINUX_DRM_SYNCOBJ_SURFACE_V1_ERROR_NO_RELEASE_POINT, "missing release timeline point");
            return false;
        }
    }

    if (has_acquire && has_release && state->acquire_timeline == state->release_timeline && state->acquire_point >= state->release_point) {
        struct wl_resource *error_resource = has_syncobj_surface ? surface->syncobj_surface->resource : surface->resource;
        wl_resource_post_error(error_resource, WP_LINUX_DRM_SYNCOBJ_SURFACE_V1_ERROR_CONFLICTING_POINTS, "acquire point must be less than release point on the same timeline");
        return false;
    }

    return true;
}

int wayland_drm_syncobj_export_acquire_sync_file(Wayland_Drm_Syncobj_Timeline *timeline, u64 point) {
#if defined(WINDOW_MANAGER_LIBDRM_HAS_SYNCOBJ_TIMELINE)
    if (timeline == NULL || !timeline->has_kernel_handle || wayland_state == NULL || wayland_state->drm_syncobj_file_descriptor < 0) {
        return -1;
    }

    int drm_file_descriptor = wayland_state->drm_syncobj_file_descriptor;
    u32 temporary_handle    = 0;

    if (drmSyncobjCreate(drm_file_descriptor, 0, &temporary_handle) != 0) {
        return -1;
    }

    int transfer_result = drmSyncobjTransfer(drm_file_descriptor, temporary_handle, 0, timeline->syncobj_handle, point, 0);

    if (transfer_result != 0) {
        u32 handle_value      = timeline->syncobj_handle;
        u64 point_value       = point;
        s64 timeout_nanos     = (s64)platform_get_time_nanoseconds() + 50000000LL;
        int wait_result       = drmSyncobjTimelineWait(drm_file_descriptor, &handle_value, &point_value, 1, timeout_nanos, DRM_SYNCOBJ_WAIT_FLAGS_WAIT_AVAILABLE, NULL);

        if (wait_result == 0) {
            transfer_result = drmSyncobjTransfer(drm_file_descriptor, temporary_handle, 0, timeline->syncobj_handle, point, 0);
        }
    }

    int sync_file_descriptor = -1;

    if (transfer_result == 0) {
        if (drmSyncobjExportSyncFile(drm_file_descriptor, temporary_handle, &sync_file_descriptor) != 0) {
            sync_file_descriptor = -1;
        }
    }

    drmSyncobjDestroy(drm_file_descriptor, temporary_handle);
    return sync_file_descriptor;
#else
    UNUSED(timeline);
    UNUSED(point);
    return -1;
#endif
}

void wayland_drm_syncobj_signal_release_point(Wayland_Drm_Syncobj_Timeline *timeline, u64 point, int render_sync_file_descriptor) {
#if defined(WINDOW_MANAGER_LIBDRM_HAS_SYNCOBJ_TIMELINE)
    if (timeline == NULL || !timeline->has_kernel_handle || wayland_state == NULL || wayland_state->drm_syncobj_file_descriptor < 0) {
        return;
    }

    int drm_file_descriptor = wayland_state->drm_syncobj_file_descriptor;
    bool transferred        = false;

    if (render_sync_file_descriptor >= 0) {
        u32 temporary_handle = 0;

        if (drmSyncobjCreate(drm_file_descriptor, 0, &temporary_handle) == 0) {
            if (drmSyncobjImportSyncFile(drm_file_descriptor, temporary_handle, render_sync_file_descriptor) == 0) {
                if (drmSyncobjTransfer(drm_file_descriptor, timeline->syncobj_handle, point, temporary_handle, 0, 0) == 0) {
                    transferred = true;
                }
            }

            drmSyncobjDestroy(drm_file_descriptor, temporary_handle);
        }
    }

    if (!transferred) {
        u32 handle_value = timeline->syncobj_handle;
        u64 point_value  = point;
        drmSyncobjTimelineSignal(drm_file_descriptor, &handle_value, &point_value, 1);
    }
#else
    UNUSED(timeline);
    UNUSED(point);
    UNUSED(render_sync_file_descriptor);
#endif
}

void wayland_drm_syncobj_wait_for_surface_acquire(Wayland_Surface *surface) {
    if (surface == NULL || surface->pending_acquire_sync_file_descriptor < 0) return;

    renderer_wait_sync_file(surface->pending_acquire_sync_file_descriptor);
    close(surface->pending_acquire_sync_file_descriptor);
    surface->pending_acquire_sync_file_descriptor = -1;
}

void wayland_drm_syncobj_record_rendered_surfaces_sync_file(void) {
    if (wayland_state == NULL) return;

    bool any_surface_needs_fence = false;
    Wayland_Surface *surface     = NULL;

    wl_list_for_each(surface, &wayland_state->surfaces, link) {
        if (surface->rendered_in_current_frame && surface->has_current_release_point) {
            any_surface_needs_fence = true;
            break;
        }
    }

    if (!any_surface_needs_fence) return;

    int render_sync_file_descriptor = renderer_create_release_sync_file();

    if (render_sync_file_descriptor < 0) return;

    wl_list_for_each(surface, &wayland_state->surfaces, link) {
        if (!surface->rendered_in_current_frame || !surface->has_current_release_point) continue;

        if (surface->last_render_sync_file_descriptor >= 0) {
            close(surface->last_render_sync_file_descriptor);
            surface->last_render_sync_file_descriptor = -1;
        }

        surface->last_render_sync_file_descriptor = dup(render_sync_file_descriptor);
    }

    close(render_sync_file_descriptor);
}

void wayland_drm_syncobj_surface_release_current(Wayland_Surface *surface) {
    if (surface == NULL) return;

    if (surface->has_current_release_point) {
        wayland_drm_syncobj_signal_release_point(surface->current_release_timeline,
                                                 surface->current_release_point,
                                                 surface->last_render_sync_file_descriptor);
        wayland_drm_syncobj_timeline_unref(surface->current_release_timeline);
        surface->current_release_timeline  = NULL;
        surface->current_release_point     = 0;
        surface->has_current_release_point = false;
    }

    if (surface->last_render_sync_file_descriptor >= 0) {
        close(surface->last_render_sync_file_descriptor);
        surface->last_render_sync_file_descriptor = -1;
    }
}

void wayland_drm_syncobj_clear_state(Wayland_Surface_State *state) {
    if (state == NULL) return;

    if (state->acquire_timeline != NULL) {
        wayland_drm_syncobj_timeline_unref(state->acquire_timeline);
        state->acquire_timeline = NULL;
    }

    state->acquire_point     = 0;
    state->has_acquire_point = false;

    if (state->release_timeline != NULL) {
        wayland_drm_syncobj_timeline_unref(state->release_timeline);
        state->release_timeline = NULL;
    }

    state->release_point     = 0;
    state->has_release_point = false;
}

static bool wayland_drm_syncobj_open_device(void) {
#if defined(WINDOW_MANAGER_LIBDRM_HAS_SYNCOBJ_TIMELINE)
    const char *candidate_paths[2] = {
        renderer_get_drm_render_node_path(),
        backend_get_drm_device_path(),
    };

    for (int i = 0; i < 2; i++) {
        const char *device_path = candidate_paths[i];

        if (device_path == NULL || device_path[0] == '\0') continue;

        int file_descriptor = open(device_path, O_RDWR | O_CLOEXEC);

        if (file_descriptor < 0) continue;

        uint64_t syncobj_capability  = 0;
        uint64_t timeline_capability = 0;

        if (drmGetCap(file_descriptor, DRM_CAP_SYNCOBJ, &syncobj_capability) == 0 && syncobj_capability != 0 &&
            drmGetCap(file_descriptor, DRM_CAP_SYNCOBJ_TIMELINE, &timeline_capability) == 0 && timeline_capability != 0) {
            wayland_state->drm_syncobj_file_descriptor = file_descriptor;
            return true;
        }

        close(file_descriptor);
    }
#endif

    return false;
}

bool wayland_drm_syncobj_initialize(void) {
    if (wayland_state == NULL || wayland_state->display == NULL) return false;

    if (!wayland_state->drm_syncobj_use_synthetic_handles && wayland_state->drm_syncobj_file_descriptor < 0) {
        if (!wayland_drm_syncobj_open_device()) {
            return false;
        }
    }

    wayland_state->drm_syncobj_manager_global = wl_global_create(wayland_state->display, &wp_linux_drm_syncobj_manager_v1_interface, 1, NULL, wayland_drm_syncobj_manager_bind);

    if (wayland_state->drm_syncobj_manager_global == NULL) {
        if (wayland_state->drm_syncobj_file_descriptor >= 0) {
            close(wayland_state->drm_syncobj_file_descriptor);
            wayland_state->drm_syncobj_file_descriptor = -1;
        }

        return false;
    }

    wayland_state->drm_syncobj_initialized = true;
    return true;
}

void wayland_drm_syncobj_shutdown(void) {
    if (wayland_state == NULL) return;

    if (wayland_state->drm_syncobj_manager_global != NULL) {
        wl_global_destroy(wayland_state->drm_syncobj_manager_global);
        wayland_state->drm_syncobj_manager_global = NULL;
    }

    if (wayland_state->drm_syncobj_file_descriptor >= 0) {
        close(wayland_state->drm_syncobj_file_descriptor);
        wayland_state->drm_syncobj_file_descriptor = -1;
    }

    wayland_state->drm_syncobj_initialized = false;
}
