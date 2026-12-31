typedef enum {
    WINDOW_MODE_TILED = 0,
    WINDOW_MODE_FLOATING,
    WINDOW_MODE_MAXIMIZED,
    WINDOW_MODE_FULLSCREEN,
} Window_Mode;

struct managed_window {
    u64 id;
    int workspace_index;
    Window_Mode mode;
    Window_Mode previous_mode_before_fullscreen;
    Window_Mode previous_mode_before_maximized;
    Output *fullscreen_output;
    bool mapped;
    bool closing;
    bool floating_geometry_initialized;

    Wayland_Xdg_Toplevel *toplevel;
    Xwayland_Window *xwayland_window;
    Wayland_Surface *surface;
    char foreign_identifier[33];

    /* Logical layout state (source of truth for window management and configure events). */
    Rectangle_Integer logical_geometry;
    Rectangle_Integer saved_floating_geometry;
    int minimum_width;
    int minimum_height;
    int maximum_width;
    int maximum_height;

    /* Visual presentation state (animation-ready; snapped to logical state for now). */
    Rectangle_Float visual_geometry;
    float32 visual_opacity;
    float32 visual_scale;
    float32 visual_corner_radius;
    bool has_visual_geometry_initialized;
};

ARRAY_OF(Managed_Window *, window_pointer, Window_Pointer)

typedef struct workspace {
    int index;
    float32 master_ratio;
    float32 visual_offset_x;
    u64 last_focused_window_id;
} Workspace;

struct window_state {
    Array_Window_Pointer windows;
    Workspace workspaces[MAXIMUM_WORKSPACE_COUNT];
    int active_workspace_index;
    u64 focused_window_id;
    u64 next_window_id;
};

#define window_state (active_window_manager_context->window_module_state)

void layout_arrange_workspace(Output *output, int workspace_index);
void wayland_xdg_toplevel_send_configure_for_window(Managed_Window *window, bool activated);
void wayland_xdg_toplevel_send_configure_for_window_forced(Managed_Window *window, bool activated);
void wayland_xdg_toplevel_send_close(Wayland_Xdg_Toplevel *toplevel);
void wayland_xdg_client_ping_for_toplevel(Wayland_Xdg_Toplevel *toplevel, bool disconnect_if_unresponsive);
void wayland_xdg_reconstrain_reactive_popups_for_toplevel(Wayland_Xdg_Toplevel *toplevel);
bool wayland_xdg_has_active_popup_grab(void);
void wayland_seat_set_keyboard_focus(Wayland_Surface *surface);
void wayland_seat_clear_surface_focus(Wayland_Surface *surface);
void window_switch_workspace(int workspace_index);

void window_state_initialize(void) {
    window_state->windows                = array_window_pointer_new();
    window_state->active_workspace_index = 0;
    window_state->focused_window_id      = 0;
    window_state->next_window_id         = 1;

    for (int i = 0; i < MAXIMUM_WORKSPACE_COUNT; i++) {
        window_state->workspaces[i] = (Workspace) {
            .index                  = i,
            .master_ratio           = settings.master_ratio,
            .visual_offset_x        = 0.0f,
            .last_focused_window_id = 0,
        };
    }
}

void window_state_shutdown(void) {
    for (int i = 0; i < window_state->windows.count; i++) {
        Managed_Window *window = window_state->windows.data[i];

        if (window->toplevel != NULL) {
            window->toplevel->window = NULL;
        }

        if (window->xwayland_window != NULL) {
            window->xwayland_window->managed_window = NULL;
            window->xwayland_window                 = NULL;
        }

        memory_free(default_allocator, window);
    }

    array_window_pointer_free(&window_state->windows);
    window_state->focused_window_id = 0;
}

Workspace *window_get_active_workspace(void) {
    int index = clamp_integer(window_state->active_workspace_index, 0, settings.workspace_count - 1);
    return &window_state->workspaces[index];
}

Managed_Window *window_find_by_id(u64 window_id) {
    if (window_id == 0) return NULL;

    for (int i = 0; i < window_state->windows.count; i++) {
        if (window_state->windows.data[i]->id == window_id) {
            return window_state->windows.data[i];
        }
    }

    return NULL;
}

Managed_Window *window_get_focused(void) {
    return window_find_by_id(window_state->focused_window_id);
}

int window_find_index(Managed_Window *target_window) {
    if (target_window == NULL) return -1;

    for (int i = 0; i < window_state->windows.count; i++) {
        if (window_state->windows.data[i] == target_window) {
            return i;
        }
    }

    return -1;
}

bool workspace_has_mapped_windows(int workspace_index) {
    for (int i = 0; i < window_state->windows.count; i++) {
        Managed_Window *window = window_state->windows.data[i];

        if (window->mapped && window->workspace_index == workspace_index) {
            return true;
        }
    }

    return false;
}

const char *window_get_title(const Managed_Window *window) {
    if (window == NULL) return NULL;

    if (window->toplevel != NULL && window->toplevel->has_title) {
        return window->toplevel->title;
    }

    if (window->xwayland_window != NULL && window->xwayland_window->has_title) {
        return window->xwayland_window->title;
    }

    return NULL;
}

const char *window_get_application_id(const Managed_Window *window) {
    if (window == NULL) return NULL;

    if (window->toplevel != NULL && window->toplevel->has_application_id) {
        return window->toplevel->application_id;
    }

    if (window->xwayland_window != NULL && window->xwayland_window->has_application_id) {
        return window->xwayland_window->application_id;
    }

    return NULL;
}

void window_send_configure(Managed_Window *window, bool activated, bool force) {
    if (window == NULL) return;

    if (window->toplevel != NULL) {
        if (force) {
            wayland_xdg_toplevel_send_configure_for_window_forced(window, activated);
        } else {
            wayland_xdg_toplevel_send_configure_for_window(window, activated);
        }
    }

    if (window->xwayland_window != NULL) {
        xwayland_window_configure(window->xwayland_window, window->logical_geometry, force);
    }
}

Managed_Window *window_create(Wayland_Xdg_Toplevel *toplevel, Wayland_Surface *surface) {
    Managed_Window *window = memory_allocate(default_allocator, sizeof(Managed_Window));

    window->id                              = window_state->next_window_id++;
    window->workspace_index                 = window_state->active_workspace_index;

    if (surface != NULL && surface->has_pending_activation && surface->has_pending_activation_workspace) {
        window->workspace_index = clamp_integer(surface->pending_activation_workspace, 0, settings.workspace_count - 1);
    }

    window->mode                            = WINDOW_MODE_TILED;
    window->previous_mode_before_fullscreen = WINDOW_MODE_TILED;
    window->previous_mode_before_maximized  = WINDOW_MODE_TILED;
    window->fullscreen_output               = NULL;
    window->mapped                          = false;
    window->toplevel                        = toplevel;
    window->surface                         = surface;
    window->visual_opacity                  = 1.0f;
    window->visual_scale                    = 1.0f;
    window->visual_corner_radius            = 0.0f;

    array_window_pointer_add(&window_state->windows, window);

    if (toplevel != NULL) {
        toplevel->window = window;
    }

    return window;
}

Managed_Window *window_create_xwayland(Xwayland_Window *xwayland_window, Wayland_Surface *surface) {
    Managed_Window *window = memory_allocate(default_allocator, sizeof(Managed_Window));

    window->id              = window_state->next_window_id++;
    window->workspace_index = window_state->active_workspace_index;

    if (surface != NULL && surface->has_pending_activation && surface->has_pending_activation_workspace) {
        window->workspace_index = clamp_integer(surface->pending_activation_workspace, 0, settings.workspace_count - 1);
    }

    window->mode                            = (xwayland_window != NULL && xwayland_window->floating_hint) ? WINDOW_MODE_FLOATING : WINDOW_MODE_TILED;
    window->previous_mode_before_fullscreen = window->mode;
    window->previous_mode_before_maximized  = window->mode;
    window->fullscreen_output               = NULL;
    window->mapped                          = false;
    window->toplevel                        = NULL;
    window->xwayland_window                 = xwayland_window;
    window->surface                         = surface;
    window->visual_opacity                  = 1.0f;
    window->visual_scale                    = 1.0f;
    window->visual_corner_radius            = 0.0f;

    if (xwayland_window != NULL) {
        window->minimum_width  = xwayland_window->minimum_width;
        window->minimum_height = xwayland_window->minimum_height;
        window->maximum_width  = xwayland_window->maximum_width;
        window->maximum_height = xwayland_window->maximum_height;

        if (xwayland_window->geometry.width > 0 && xwayland_window->geometry.height > 0 && xwayland_window->floating_hint) {
            window->saved_floating_geometry     = xwayland_window->geometry;
            window->logical_geometry            = xwayland_window->geometry;
            window->floating_geometry_initialized = true;
        }

        if (xwayland_window->fullscreen) {
            window->mode = WINDOW_MODE_FULLSCREEN;
        } else if (xwayland_window->maximized) {
            window->mode = WINDOW_MODE_MAXIMIZED;
        }

        xwayland_window->managed_window = window;
    }

    array_window_pointer_add(&window_state->windows, window);

    return window;
}

bool window_is_suspended(const Managed_Window *window) {
    if (window == NULL) return true;

    if (session_is_locked()) return true;

    if (window->workspace_index != window_state->active_workspace_index) return true;

    if (window->mode != WINDOW_MODE_FULLSCREEN) {
        for (int i = 0; i < window_state->windows.count; i++) {
            Managed_Window *candidate = window_state->windows.data[i];

            if (candidate->mapped && candidate->workspace_index == window_state->active_workspace_index && candidate->mode == WINDOW_MODE_FULLSCREEN) {
                return true;
            }
        }
    }

    return false;
}

void window_reconfigure_all_in_workspace(int workspace_index) {
    for (int i = 0; i < window_state->windows.count; i++) {
        Managed_Window *window = window_state->windows.data[i];

        if (window->workspace_index == workspace_index && window->mapped) {
            bool activated = (window->id == window_state->focused_window_id);
            window_send_configure(window, activated, false);
        }
    }
}

void window_reconfigure_all_mapped(void) {
    for (int i = 0; i < window_state->windows.count; i++) {
        Managed_Window *window = window_state->windows.data[i];

        if (window->mapped) {
            bool activated = (window->id == window_state->focused_window_id);
            window_send_configure(window, activated, false);
        }
    }
}

void window_clamp_floating_size(const Managed_Window *window, int width, int height, int *output_width, int *output_height) {
    int clamped_width  = MAX(64, width);
    int clamped_height = MAX(64, height);

    if (window != NULL) {
        int border_overhead = (window->mode == WINDOW_MODE_FULLSCREEN || window->mode == WINDOW_MODE_MAXIMIZED) ? 0 : (settings.border_width * 2);

        if (window->minimum_width > 0) {
            clamped_width = MAX(clamped_width, window->minimum_width + border_overhead);
        }

        if (window->minimum_height > 0) {
            clamped_height = MAX(clamped_height, window->minimum_height + border_overhead);
        }

        if (window->maximum_width > 0) {
            clamped_width = MIN(clamped_width, MAX(64, window->maximum_width + border_overhead));
        }

        if (window->maximum_height > 0) {
            clamped_height = MIN(clamped_height, MAX(64, window->maximum_height + border_overhead));
        }
    }

    if (output_width != NULL) *output_width = clamped_width;
    if (output_height != NULL) *output_height = clamped_height;
}

static void window_raise_with_descendants_recursive(Managed_Window *window, int depth) {
    if (window == NULL || depth > 32) return;

    if (window->mode == WINDOW_MODE_FLOATING) {
        int index = window_find_index(window);

        if (index >= 0 && index < window_state->windows.count - 1) {
            array_window_pointer_remove(&window_state->windows, index);
            array_window_pointer_add(&window_state->windows, window);
        }
    }

    if (window->toplevel == NULL) return;

    Array_Window_Pointer child_windows = array_window_pointer_new_with_allocator(temporary_allocator);

    for (int i = 0; i < window_state->windows.count; i++) {
        Managed_Window *candidate = window_state->windows.data[i];

        if (candidate != window && candidate->mapped && candidate->toplevel != NULL && candidate->toplevel->parent == window->toplevel) {
            array_window_pointer_add(&child_windows, candidate);
        }
    }

    for (int i = 0; i < child_windows.count; i++) {
        window_raise_with_descendants_recursive(child_windows.data[i], depth + 1);
    }
}

void window_raise_with_descendants(Managed_Window *window) {
    window_raise_with_descendants_recursive(window, 0);
}

void window_focus(Managed_Window *target_window) {
    Managed_Window *previous_window = window_get_focused();

    if (previous_window == target_window) {
        if (target_window != NULL && target_window->surface != NULL && !session_is_locked() && !launcher_is_open() && !wayland_xdg_has_active_popup_grab()) {
            wayland_seat_set_keyboard_focus(target_window->surface);
        }

        return;
    }

    window_state->focused_window_id = (target_window != NULL) ? target_window->id : 0;

    if (target_window != NULL) {
        int workspace_index = clamp_integer(target_window->workspace_index, 0, settings.workspace_count - 1);
        window_state->workspaces[workspace_index].last_focused_window_id = target_window->id;

        window_raise_with_descendants(target_window);
    }

    if (previous_window != NULL && previous_window->mapped) {
        window_send_configure(previous_window, false, false);
    }

    if (target_window != NULL && target_window->mapped) {
        window_send_configure(target_window, true, false);

        if (target_window->toplevel != NULL) {
            wayland_xdg_client_ping_for_toplevel(target_window->toplevel, false);
        }

        if (!session_is_locked() && !launcher_is_open() && !wayland_xdg_has_active_popup_grab()) {
            wayland_seat_set_keyboard_focus(target_window->surface);

            if (target_window->xwayland_window != NULL) {
                xwayland_window_set_focused(target_window->xwayland_window);
            } else {
                xwayland_clear_focus();
            }
        }
    } else if (!session_is_locked() && !wayland_xdg_has_active_popup_grab()) {
        wayland_seat_set_keyboard_focus(NULL);
        xwayland_clear_focus();
    }

    backend_schedule_all_outputs();
}

static Managed_Window *window_find_fallback_focus(int workspace_index, Managed_Window *excluded_window) {
    Workspace *workspace = &window_state->workspaces[clamp_integer(workspace_index, 0, settings.workspace_count - 1)];
    Managed_Window *last_focused = window_find_by_id(workspace->last_focused_window_id);

    if (last_focused != NULL && last_focused != excluded_window && last_focused->mapped && last_focused->workspace_index == workspace_index) {
        return last_focused;
    }

    for (int i = window_state->windows.count - 1; i >= 0; i--) {
        Managed_Window *candidate = window_state->windows.data[i];

        if (candidate != excluded_window && candidate->mapped && candidate->workspace_index == workspace_index) {
            return candidate;
        }
    }

    return NULL;
}

void window_map(Managed_Window *window) {
    if (window == NULL || window->mapped) return;

    bool should_activate = false;

    if (window->surface != NULL && window->surface->has_pending_activation) {
        should_activate = true;

        if (window->surface->has_pending_activation_workspace) {
            window->workspace_index = clamp_integer(window->surface->pending_activation_workspace, 0, settings.workspace_count - 1);
        }

        window->surface->has_pending_activation           = false;
        window->surface->has_pending_activation_workspace = false;
    }

    window->mapped = true;
    wayland_toplevel_drag_handle_window_mapped(window);

    Output *output = backend_get_primary_output();

    if (output != NULL) {
        layout_arrange_workspace(output, window->workspace_index);
    }

    if (should_activate && window->workspace_index != window_state->active_workspace_index) {
        window_switch_workspace(window->workspace_index);
    }

    if (window->workspace_index == window_state->active_workspace_index) {
        if (window->toplevel != NULL && window->toplevel->parent != NULL) {
            window_raise_with_descendants(window);
        }

        window_focus(window);
    }

    window_reconfigure_all_mapped();
    wayland_foreign_toplevel_notify_mapped(window);
    backend_schedule_all_outputs();
}

void window_unmap(Managed_Window *window) {
    if (window == NULL || !window->mapped) return;

    window->mapped = false;
    wayland_toplevel_drag_handle_window_unmapped(window);
    wayland_foreign_toplevel_notify_closed(window);
    wayland_image_capture_source_handle_window_closed(window);

    if (window->surface != NULL) {
        wayland_seat_clear_surface_focus(window->surface);
    }

    bool was_focused = (window->id == window_state->focused_window_id);

    if (was_focused) {
        Managed_Window *fallback = window_find_fallback_focus(window->workspace_index, window);
        window_state->focused_window_id = 0;

        if (fallback != NULL) {
            window_focus(fallback);
        } else if (!session_is_locked() && !wayland_xdg_has_active_popup_grab()) {
            wayland_seat_set_keyboard_focus(NULL);
        }
    }

    Output *output = backend_get_primary_output();

    if (output != NULL) {
        layout_arrange_workspace(output, window->workspace_index);
    }

    window_reconfigure_all_mapped();
    backend_schedule_all_outputs();
}

void window_destroy(Managed_Window *window) {
    if (window == NULL) return;

    if (window->mapped) {
        window_unmap(window);
    } else {
        if (window->surface != NULL) {
            wayland_seat_clear_surface_focus(window->surface);
        }

        wayland_foreign_toplevel_notify_closed(window);
        wayland_image_capture_source_handle_window_closed(window);
    }

    int index = window_find_index(window);

    if (index >= 0) {
        array_window_pointer_remove(&window_state->windows, index);
    }

    if (window->toplevel != NULL) {
        window->toplevel->window = NULL;
    }

    if (window->xwayland_window != NULL) {
        window->xwayland_window->managed_window = NULL;
        window->xwayland_window                 = NULL;
    }

    if (window_state->focused_window_id == window->id) {
        Managed_Window *fallback = window_find_fallback_focus(window_state->active_workspace_index, NULL);
        window_state->focused_window_id = 0;

        if (fallback != NULL) {
            window_focus(fallback);
        } else if (!session_is_locked()) {
            wayland_seat_set_keyboard_focus(NULL);
        }
    }

    memory_free(default_allocator, window);

    Output *output = backend_get_primary_output();

    if (output != NULL) {
        layout_arrange_workspace(output, window_state->active_workspace_index);
    }

    backend_schedule_all_outputs();
}

void window_close_focused(void) {
    Managed_Window *focused = window_get_focused();

    if (focused == NULL) return;

    if (focused->toplevel != NULL) {
        focused->closing = true;
        wayland_xdg_client_ping_for_toplevel(focused->toplevel, true);
        wayland_xdg_toplevel_send_close(focused->toplevel);
        return;
    }

    if (focused->xwayland_window != NULL) {
        focused->closing = true;
        xwayland_window_request_close(focused->xwayland_window);
    }
}

void window_cycle_focus(int direction) {
    int workspace_index = window_state->active_workspace_index;
    int mapped_count    = 0;

    for (int i = 0; i < window_state->windows.count; i++) {
        Managed_Window *window = window_state->windows.data[i];

        if (window->mapped && window->workspace_index == workspace_index) {
            mapped_count += 1;
        }
    }

    if (mapped_count == 0) return;

    Managed_Window *focused = window_get_focused();

    if (focused == NULL || focused->workspace_index != workspace_index || !focused->mapped) {
        window_focus(window_find_fallback_focus(workspace_index, NULL));
        return;
    }

    int focused_slot = 0;
    int current_slot = 0;

    for (int i = 0; i < window_state->windows.count; i++) {
        Managed_Window *window = window_state->windows.data[i];

        if (!window->mapped || window->workspace_index != workspace_index) continue;

        if (window == focused) {
            focused_slot = current_slot;
            break;
        }

        current_slot += 1;
    }

    int step        = (direction >= 0) ? 1 : -1;
    int target_slot = (focused_slot + step + mapped_count) % mapped_count;

    current_slot = 0;

    for (int i = 0; i < window_state->windows.count; i++) {
        Managed_Window *window = window_state->windows.data[i];

        if (!window->mapped || window->workspace_index != workspace_index) continue;

        if (current_slot == target_slot) {
            window_focus(window);
            return;
        }

        current_slot += 1;
    }
}

void window_swap_tiled_in_workspace(int direction) {
    Managed_Window *focused = window_get_focused();

    if (focused == NULL || focused->mode != WINDOW_MODE_TILED) return;

    int workspace_index = focused->workspace_index;
    int focused_index   = window_find_index(focused);

    if (focused_index < 0) return;

    int neighbor_index = -1;

    if (direction > 0) {
        for (int i = focused_index + 1; i < window_state->windows.count; i++) {
            Managed_Window *candidate = window_state->windows.data[i];

            if (candidate->mapped && candidate->workspace_index == workspace_index && candidate->mode == WINDOW_MODE_TILED) {
                neighbor_index = i;
                break;
            }
        }
    } else {
        for (int i = focused_index - 1; i >= 0; i--) {
            Managed_Window *candidate = window_state->windows.data[i];

            if (candidate->mapped && candidate->workspace_index == workspace_index && candidate->mode == WINDOW_MODE_TILED) {
                neighbor_index = i;
                break;
            }
        }
    }

    if (neighbor_index < 0) return;

    Managed_Window *temporary                = window_state->windows.data[focused_index];
    window_state->windows.data[focused_index]  = window_state->windows.data[neighbor_index];
    window_state->windows.data[neighbor_index] = temporary;

    Output *output = backend_get_primary_output();

    if (output != NULL) {
        layout_arrange_workspace(output, workspace_index);
    }

    backend_schedule_all_outputs();
}

void window_promote_focused_to_master(void) {
    Managed_Window *focused = window_get_focused();

    if (focused == NULL || focused->mode != WINDOW_MODE_TILED) return;

    int focused_index = window_find_index(focused);

    if (focused_index < 0) return;

    int first_tiled_index = -1;

    for (int i = 0; i < window_state->windows.count; i++) {
        Managed_Window *candidate = window_state->windows.data[i];

        if (candidate->mapped && candidate->workspace_index == focused->workspace_index && candidate->mode == WINDOW_MODE_TILED) {
            first_tiled_index = i;
            break;
        }
    }

    if (first_tiled_index < 0 || first_tiled_index == focused_index) return;

    array_window_pointer_remove(&window_state->windows, focused_index);
    array_window_pointer_insert(&window_state->windows, focused, first_tiled_index);

    Output *output = backend_get_primary_output();

    if (output != NULL) {
        layout_arrange_workspace(output, focused->workspace_index);
    }

    backend_schedule_all_outputs();
}

void window_adjust_master_ratio(float32 delta) {
    Workspace *workspace    = window_get_active_workspace();
    workspace->master_ratio = clamp_float32(workspace->master_ratio + delta, 0.2f, 0.8f);

    Output *output = backend_get_primary_output();

    if (output != NULL) {
        layout_arrange_workspace(output, workspace->index);
    }

    backend_schedule_all_outputs();
}

void window_set_maximized(Managed_Window *window, bool maximized) {
    if (window == NULL) return;

    if (window->mode == WINDOW_MODE_FULLSCREEN) {
        if (maximized) {
            window->previous_mode_before_fullscreen = WINDOW_MODE_MAXIMIZED;
        } else if (window->previous_mode_before_fullscreen == WINDOW_MODE_MAXIMIZED) {
            window->previous_mode_before_fullscreen = window->previous_mode_before_maximized;
        }

        window_send_configure(window, window->id == window_state->focused_window_id, true);

        if (window->xwayland_window != NULL) {
            xwayland_window_update_maximized_state(window->xwayland_window, maximized);
        }

        return;
    }

    if (maximized) {
        if (window->mode != WINDOW_MODE_MAXIMIZED) {
            if (window->mode == WINDOW_MODE_FLOATING) {
                window->saved_floating_geometry     = window->logical_geometry;
                window->floating_geometry_initialized = true;
            }

            window->previous_mode_before_maximized = window->mode;
            window->mode                           = WINDOW_MODE_MAXIMIZED;
        }
    } else if (window->mode == WINDOW_MODE_MAXIMIZED) {
        window->mode = window->previous_mode_before_maximized;

        if (window->mode == WINDOW_MODE_FLOATING && window->floating_geometry_initialized) {
            window->logical_geometry = window->saved_floating_geometry;
        }
    }

    Output *output = backend_get_primary_output();

    if (output != NULL) {
        layout_arrange_workspace(output, window->workspace_index);
    }

    window_send_configure(window, window->id == window_state->focused_window_id, true);

    if (window->xwayland_window != NULL) {
        xwayland_window_update_maximized_state(window->xwayland_window, window->mode == WINDOW_MODE_MAXIMIZED);
    }

    backend_schedule_all_outputs();
}

void window_set_fullscreen(Managed_Window *window, bool fullscreen, Output *preferred_output) {
    if (window == NULL) return;

    window->fullscreen_output = fullscreen ? preferred_output : NULL;

    if (fullscreen) {
        if (window->mode != WINDOW_MODE_FULLSCREEN) {
            if (window->mode == WINDOW_MODE_FLOATING) {
                window->saved_floating_geometry     = window->logical_geometry;
                window->floating_geometry_initialized = true;
            }

            window->previous_mode_before_fullscreen = window->mode;
            window->mode                            = WINDOW_MODE_FULLSCREEN;
        }
    } else if (window->mode == WINDOW_MODE_FULLSCREEN) {
        window->mode = window->previous_mode_before_fullscreen;

        if (window->mode == WINDOW_MODE_FLOATING && window->floating_geometry_initialized) {
            window->logical_geometry = window->saved_floating_geometry;
        }
    }

    Output *output = backend_get_primary_output();

    if (output != NULL) {
        layout_arrange_workspace(output, window->workspace_index);
    }

    window_reconfigure_all_mapped();
    window_send_configure(window, window->id == window_state->focused_window_id, true);

    if (window->xwayland_window != NULL) {
        xwayland_window_update_fullscreen_state(window->xwayland_window, window->mode == WINDOW_MODE_FULLSCREEN);
    }

    backend_schedule_all_outputs();
}

void window_toggle_floating(Managed_Window *window) {
    if (window == NULL) return;

    if (window->mode == WINDOW_MODE_FULLSCREEN || window->mode == WINDOW_MODE_MAXIMIZED) {
        window->fullscreen_output = NULL;
        window->mode              = WINDOW_MODE_FLOATING;

        if (window->floating_geometry_initialized) {
            window->logical_geometry = window->saved_floating_geometry;
        }
    } else if (window->mode == WINDOW_MODE_TILED) {
        window->mode = WINDOW_MODE_FLOATING;

        if (!window->floating_geometry_initialized) {
            window->saved_floating_geometry     = window->logical_geometry;
            window->floating_geometry_initialized = true;
        } else {
            window->logical_geometry = window->saved_floating_geometry;
        }
    } else {
        window->saved_floating_geometry     = window->logical_geometry;
        window->floating_geometry_initialized = true;
        window->mode                          = WINDOW_MODE_TILED;
    }

    Output *output = backend_get_primary_output();

    if (output != NULL) {
        layout_arrange_workspace(output, window->workspace_index);
    }

    window_reconfigure_all_mapped();
    backend_schedule_all_outputs();
}

void window_toggle_fullscreen(Managed_Window *window) {
    if (window == NULL) return;

    window_set_fullscreen(window, window->mode != WINDOW_MODE_FULLSCREEN, NULL);
}

void window_switch_workspace(int workspace_index) {
    int target_index = clamp_integer(workspace_index, 0, settings.workspace_count - 1);

    if (target_index == window_state->active_workspace_index) return;

    window_state->active_workspace_index = target_index;

    Output *output = backend_get_primary_output();

    if (output != NULL) {
        layout_arrange_workspace(output, target_index);
    }

    Managed_Window *fallback = window_find_fallback_focus(target_index, NULL);
    window_focus(fallback);
    window_reconfigure_all_mapped();
    wayland_image_copy_capture_mark_all_dirty();
    backend_schedule_all_outputs();
}

void window_move_focused_to_workspace(int workspace_index) {
    Managed_Window *focused = window_get_focused();

    if (focused == NULL) return;

    int target_index = clamp_integer(workspace_index, 0, settings.workspace_count - 1);

    if (target_index == focused->workspace_index) return;

    int previous_workspace   = focused->workspace_index;
    focused->workspace_index = target_index;

    window_state->workspaces[target_index].last_focused_window_id = focused->id;

    Output *output = backend_get_primary_output();

    if (output != NULL) {
        layout_arrange_workspace(output, previous_workspace);
        layout_arrange_workspace(output, target_index);
    }

    Managed_Window *fallback = window_find_fallback_focus(previous_workspace, focused);
    window_focus(fallback);
    window_reconfigure_all_mapped();
    wayland_image_copy_capture_mark_all_dirty();
    backend_schedule_all_outputs();
}

Managed_Window *window_hit_test(int x, int y) {
    int workspace_index = window_state->active_workspace_index;

    for (int i = window_state->windows.count - 1; i >= 0; i--) {
        Managed_Window *window = window_state->windows.data[i];

        if (!window->mapped || window->workspace_index != workspace_index) continue;
        if (window->mode != WINDOW_MODE_FULLSCREEN) continue;

        if (rectangle_integer_contains_point(window->logical_geometry, x, y)) {
            return window;
        }
    }

    for (int i = window_state->windows.count - 1; i >= 0; i--) {
        Managed_Window *window = window_state->windows.data[i];

        if (!window->mapped || window->workspace_index != workspace_index) continue;
        if (window->mode != WINDOW_MODE_FLOATING) continue;

        if (rectangle_integer_contains_point(window->logical_geometry, x, y)) {
            return window;
        }
    }

    for (int i = window_state->windows.count - 1; i >= 0; i--) {
        Managed_Window *window = window_state->windows.data[i];

        if (!window->mapped || window->workspace_index != workspace_index) continue;
        if (window->mode != WINDOW_MODE_MAXIMIZED) continue;

        if (rectangle_integer_contains_point(window->logical_geometry, x, y)) {
            return window;
        }
    }

    for (int i = window_state->windows.count - 1; i >= 0; i--) {
        Managed_Window *window = window_state->windows.data[i];

        if (!window->mapped || window->workspace_index != workspace_index) continue;
        if (window->mode != WINDOW_MODE_TILED) continue;

        if (rectangle_integer_contains_point(window->logical_geometry, x, y)) {
            return window;
        }
    }

    return NULL;
}
