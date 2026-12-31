#include <xkbcommon/xkbcommon-keysyms.h>

typedef enum {
    INTERACTIVE_GRAB_NONE = 0,
    INTERACTIVE_GRAB_MOVE,
    INTERACTIVE_GRAB_RESIZE,
} Interactive_Grab_Mode;

struct input_state {
    float64 pointer_x;
    float64 pointer_y;

    bool active_cursor_is_tablet_tool;
    Wayland_Tablet_Tool *active_cursor_tool;

    Interactive_Grab_Mode grab_mode;
    u64 grabbed_window_id;
    u32 grab_resize_edges;
    float64 grab_start_pointer_x;
    float64 grab_start_pointer_y;
    Rectangle_Integer grab_start_geometry;
};

#define input_state (active_window_manager_context->input_module_state)

void wayland_seat_set_keyboard_focus(Wayland_Surface *surface);
void wayland_seat_send_key(u32 time_milliseconds, u32 evdev_keycode, bool pressed);
void wayland_seat_track_key_state(u32 evdev_keycode, bool pressed);
void wayland_seat_send_modifiers(void);
void wayland_seat_send_pointer_motion(Wayland_Surface *surface, u32 time_milliseconds, float64 surface_x, float64 surface_y);
void wayland_seat_send_pointer_button(u32 time_milliseconds, u32 button_code, bool pressed);
void wayland_seat_send_pointer_axis(u32 time_milliseconds, bool horizontal, float64 delta_value);
void wayland_seat_send_pointer_axis_detailed(u32 time_milliseconds, bool horizontal, float64 delta_value, s32 value120, u32 axis_source, bool is_stop);
void wayland_seat_update_pointer_focus(Wayland_Surface *surface, float64 surface_x, float64 surface_y);
bool wayland_seat_drag_is_active(void);
void wayland_seat_drag_handle_motion(Wayland_Surface *surface, u32 time_milliseconds, float64 surface_x, float64 surface_y);
void wayland_seat_drag_handle_drop(void);
void wayland_seat_cancel_drag(void);
void wayland_seat_send_touch_down(Wayland_Surface *surface, u32 time_milliseconds, s32 touch_id, float64 surface_x, float64 surface_y);
void wayland_seat_send_touch_motion(u32 time_milliseconds, s32 touch_id, float64 surface_x, float64 surface_y);
void wayland_seat_send_touch_up(u32 time_milliseconds, s32 touch_id);
void wayland_seat_send_touch_frame(void);
void wayland_seat_send_touch_cancel(void);
bool wayland_tablet_client_has_tool_resource(struct wl_client *client, Wayland_Tablet_Tool *tool);
void wayland_tablet_tool_leave_focus(Wayland_Tablet_Tool *tool, u32 time_milliseconds, bool release_buttons);
void wayland_tablet_tool_send_frame(Wayland_Tablet *tablet, Wayland_Tablet_Tool *tool, Wayland_Surface *target_surface, float64 surface_x, float64 surface_y, const Tablet_Tool_Frame_Event *frame_event);
void wayland_tablet_pad_send_button(Wayland_Tablet_Pad *pad, u32 time_milliseconds, u32 group_index, u32 mode, u32 button_index, bool pressed, bool is_mode_toggle);
void wayland_tablet_pad_send_mode_switch(Wayland_Tablet_Pad *pad, u32 time_milliseconds, u32 group_index, u32 mode);
void wayland_tablet_pad_send_ring(Wayland_Tablet_Pad *pad, u32 time_milliseconds, u32 ring_index, bool has_angle, float64 angle_degrees, bool is_stop, bool is_finger_source);
void wayland_tablet_pad_send_strip(Wayland_Tablet_Pad *pad, u32 time_milliseconds, u32 strip_index, bool has_position, u32 position_value, bool is_stop, bool is_finger_source);
void wayland_tablet_pad_send_dial(Wayland_Tablet_Pad *pad, u32 time_milliseconds, u32 dial_index, s32 delta_value120);
bool wayland_surface_accepts_input_at(const Wayland_Surface *surface, float64 local_x, float64 local_y);
void wayland_xdg_dismiss_popups(void);
void wayland_xdg_dismiss_grabbed_popups(void);
bool wayland_xdg_popup_get_global_geometry(Wayland_Xdg_Popup *popup, Rectangle_Integer *output_geometry);
bool wayland_xdg_popup_is_on_active_workspace(Wayland_Xdg_Popup *popup);
bool wayland_xdg_has_active_popup_grab(void);
struct wl_client *wayland_xdg_get_popup_grab_client(void);
void wayland_xdg_reconstrain_reactive_popups_for_toplevel(Wayland_Xdg_Toplevel *toplevel);
void wayland_xdg_toplevel_send_configure_for_window_forced(Managed_Window *window, bool activated);
void wayland_send_frame_callbacks(u32 time_milliseconds);
void wayland_presentation_queue_rendered_feedbacks(Output *output);
void wayland_presentation_finish_output_frame(Output *output, u64 timestamp_nanoseconds, u32 refresh_nanoseconds, u64 sequence, u32 flags);
void wayland_presentation_discard_output_feedbacks(Output *output);
void wayland_drm_syncobj_record_rendered_surfaces_sync_file(void);

bool input_is_window_resizing(const Managed_Window *window) {
    if (window == NULL || input_state == NULL) return false;

    return input_state->grab_mode == INTERACTIVE_GRAB_RESIZE && input_state->grabbed_window_id == window->id;
}

void input_state_initialize(void) {
    input_state->pointer_x                    = 640.0;
    input_state->pointer_y                    = 360.0;
    input_state->active_cursor_is_tablet_tool = false;
    input_state->active_cursor_tool           = NULL;
    input_state->grab_mode                    = INTERACTIVE_GRAB_NONE;
}

void input_state_shutdown(void) {
    input_state->active_cursor_is_tablet_tool = false;
    input_state->active_cursor_tool           = NULL;
    input_state->grab_mode                    = INTERACTIVE_GRAB_NONE;
    input_state->grabbed_window_id            = 0;
}

void input_clear_active_tablet_cursor(Wayland_Tablet_Tool *tool) {
    if (input_state == NULL) return;

    if (tool == NULL || input_state->active_cursor_tool == tool) {
        input_state->active_cursor_is_tablet_tool = false;
        input_state->active_cursor_tool           = NULL;
    }
}

Wayland_Tablet_Tool *input_get_active_cursor_tablet_tool(void) {
    if (input_state == NULL || !input_state->active_cursor_is_tablet_tool) return NULL;

    Wayland_Tablet_Tool *tool = input_state->active_cursor_tool;

    if (tool == NULL || tool->removed || !tool->in_proximity) return NULL;

    return tool;
}

void input_get_pointer_position(float32 *output_x, float32 *output_y) {
    if (output_x != NULL) *output_x = (float32)input_state->pointer_x;
    if (output_y != NULL) *output_y = (float32)input_state->pointer_y;
}

void input_cancel_interactive_grab(void) {
    Managed_Window *resized_window = NULL;

    if (input_state->grab_mode == INTERACTIVE_GRAB_RESIZE) {
        resized_window = window_find_by_id(input_state->grabbed_window_id);
    }

    input_state->grab_mode         = INTERACTIVE_GRAB_NONE;
    input_state->grabbed_window_id = 0;
    input_state->grab_resize_edges = XDG_TOPLEVEL_RESIZE_EDGE_NONE;

    if (resized_window != NULL && resized_window->mapped) {
        window_send_configure(resized_window, resized_window->id == window_state->focused_window_id, true);
    }
}

void input_begin_interactive_move(Managed_Window *window) {
    if (window == NULL || window->mode == WINDOW_MODE_FULLSCREEN || window->mode == WINDOW_MODE_MAXIMIZED) return;

    if (window->mode == WINDOW_MODE_TILED) {
        window_toggle_floating(window);
    }

    input_state->grab_mode            = INTERACTIVE_GRAB_MOVE;
    input_state->grabbed_window_id    = window->id;
    input_state->grab_resize_edges    = XDG_TOPLEVEL_RESIZE_EDGE_NONE;
    input_state->grab_start_pointer_x = input_state->pointer_x;
    input_state->grab_start_pointer_y = input_state->pointer_y;
    input_state->grab_start_geometry  = window->logical_geometry;

    wayland_seat_update_pointer_focus(NULL, 0.0, 0.0);
}

void input_begin_interactive_resize_with_edges(Managed_Window *window, u32 edges) {
    if (window == NULL || window->mode == WINDOW_MODE_FULLSCREEN || window->mode == WINDOW_MODE_MAXIMIZED) return;

    if (window->mode == WINDOW_MODE_TILED) {
        window_toggle_floating(window);
    }

    input_state->grab_mode            = INTERACTIVE_GRAB_RESIZE;
    input_state->grabbed_window_id    = window->id;
    input_state->grab_resize_edges    = (edges == XDG_TOPLEVEL_RESIZE_EDGE_NONE) ? XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM_RIGHT : edges;
    input_state->grab_start_pointer_x = input_state->pointer_x;
    input_state->grab_start_pointer_y = input_state->pointer_y;
    input_state->grab_start_geometry  = window->logical_geometry;

    wayland_seat_update_pointer_focus(NULL, 0.0, 0.0);
    window_send_configure(window, window->id == window_state->focused_window_id, true);
}

void input_begin_interactive_resize(Managed_Window *window) {
    input_begin_interactive_resize_with_edges(window, XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM_RIGHT);
}

u32 input_get_active_modifier_mask(void) {
    if (wayland_state->xkb_state == NULL) return 0;

    u32 modifiers = 0;

    if (xkb_state_mod_name_is_active(wayland_state->xkb_state, XKB_MOD_NAME_LOGO, XKB_STATE_MODS_EFFECTIVE) > 0) {
        modifiers |= KEYBINDING_MODIFIER_SUPER;
    }

    if (xkb_state_mod_name_is_active(wayland_state->xkb_state, XKB_MOD_NAME_ALT, XKB_STATE_MODS_EFFECTIVE) > 0) {
        modifiers |= KEYBINDING_MODIFIER_ALT;
    }

    if (xkb_state_mod_name_is_active(wayland_state->xkb_state, XKB_MOD_NAME_CTRL, XKB_STATE_MODS_EFFECTIVE) > 0) {
        modifiers |= KEYBINDING_MODIFIER_CONTROL;
    }

    if (xkb_state_mod_name_is_active(wayland_state->xkb_state, XKB_MOD_NAME_SHIFT, XKB_STATE_MODS_EFFECTIVE) > 0) {
        modifiers |= KEYBINDING_MODIFIER_SHIFT;
    }

    return modifiers;
}

static bool input_is_compositor_modifier_active(void) {
    if (wayland_state->xkb_state == NULL) return false;

    const char *modifier_name = settings.use_alt_modifier ? XKB_MOD_NAME_ALT : XKB_MOD_NAME_LOGO;
    return xkb_state_mod_name_is_active(wayland_state->xkb_state, modifier_name, XKB_STATE_MODS_EFFECTIVE) > 0;
}

static bool input_is_ctrl_active(void) {
    if (wayland_state->xkb_state == NULL) return false;

    return xkb_state_mod_name_is_active(wayland_state->xkb_state, XKB_MOD_NAME_CTRL, XKB_STATE_MODS_EFFECTIVE) > 0;
}

static bool input_is_alt_active(void) {
    if (wayland_state->xkb_state == NULL) return false;

    return xkb_state_mod_name_is_active(wayland_state->xkb_state, XKB_MOD_NAME_ALT, XKB_STATE_MODS_EFFECTIVE) > 0;
}

static int virtual_terminal_from_keysym(xkb_keysym_t keysym) {
    if (keysym >= XKB_KEY_XF86Switch_VT_1 && keysym <= XKB_KEY_XF86Switch_VT_12) {
        return (int)(keysym - XKB_KEY_XF86Switch_VT_1 + 1);
    }

    if (keysym >= XKB_KEY_F1 && keysym <= XKB_KEY_F12 && input_is_ctrl_active() && input_is_alt_active()) {
        return (int)(keysym - XKB_KEY_F1 + 1);
    }

    return -1;
}

static u32 input_get_base_keysym(xkb_keycode_t xkb_keycode, xkb_keysym_t fallback_keysym) {
    if (wayland_state->xkb_keymap != NULL && wayland_state->xkb_state != NULL) {
        xkb_layout_index_t layout   = xkb_state_key_get_layout(wayland_state->xkb_state, xkb_keycode);
        const xkb_keysym_t *symbols = NULL;
        int symbol_count            = xkb_keymap_key_get_syms_by_level(wayland_state->xkb_keymap, xkb_keycode, layout, 0, &symbols);

        if (symbol_count > 0 && symbols != NULL) {
            return (u32)xkb_keysym_to_lower(symbols[0]);
        }
    }

    return (u32)xkb_keysym_to_lower(fallback_keysym);
}

static bool input_handle_compositor_keybinding(xkb_keycode_t xkb_keycode, xkb_keysym_t keysym) {
    int virtual_terminal = virtual_terminal_from_keysym(keysym);

    if (virtual_terminal > 0 && active_backend != NULL && active_backend->switch_virtual_terminal != NULL) {
        active_backend->switch_virtual_terminal(virtual_terminal);
        return true;
    }

    u32 active_modifiers = input_get_active_modifier_mask();
    u32 base_keysym      = input_get_base_keysym(xkb_keycode, keysym);

    return execute_keybinding_for_key_event(active_modifiers, base_keysym);
}

void window_manager_notify_input_activity(void) {
    wayland_idle_notify_activity();
}

void window_manager_handle_key_event(u32 time_milliseconds, u32 evdev_keycode, bool pressed) {
    bool consumed = false;

    wayland_idle_notify_activity();
    wayland_seat_track_key_state(evdev_keycode, pressed);

    if (wayland_state->xkb_state != NULL) {
        xkb_keycode_t xkb_keycode = (xkb_keycode_t)(evdev_keycode + 8);
        xkb_keysym_t keysym       = xkb_state_key_get_one_sym(wayland_state->xkb_state, xkb_keycode);

        if (wayland_session_lock_is_locked()) {
            if (pressed) {
                int virtual_terminal = virtual_terminal_from_keysym(keysym);

                if (virtual_terminal > 0 && active_backend != NULL && active_backend->switch_virtual_terminal != NULL) {
                    active_backend->switch_virtual_terminal(virtual_terminal);
                    xkb_state_update_key(wayland_state->xkb_state, xkb_keycode, XKB_KEY_DOWN);
                    return;
                }
            }

            xkb_state_update_key(wayland_state->xkb_state, xkb_keycode, pressed ? XKB_KEY_DOWN : XKB_KEY_UP);
            wayland_session_lock_ensure_keyboard_focus();

            if (wayland_state->keyboard_focus != NULL && wayland_session_lock_surface_belongs_to_active_lock(wayland_state->keyboard_focus)) {
                wayland_seat_send_key(time_milliseconds, evdev_keycode, pressed);
                wayland_seat_send_modifiers();
            }

            return;
        }

        if (lock_screen_is_locked()) {
            bool caps_lock_before = lock_screen_is_caps_lock_active();

            if (pressed) {
                lock_screen_handle_key_press(xkb_keycode, keysym, input_get_active_modifier_mask());
            } else {
                lock_screen_handle_key_release(xkb_keycode);
            }

            xkb_state_update_key(wayland_state->xkb_state, xkb_keycode, pressed ? XKB_KEY_DOWN : XKB_KEY_UP);

            if (lock_screen_is_caps_lock_active() != caps_lock_before) {
                backend_schedule_all_outputs();
            }

            return;
        }

        if (launcher_is_open()) {
            if (pressed) {
                int virtual_terminal = virtual_terminal_from_keysym(keysym);

                if (virtual_terminal > 0 && active_backend != NULL && active_backend->switch_virtual_terminal != NULL) {
                    active_backend->switch_virtual_terminal(virtual_terminal);
                    xkb_state_update_key(wayland_state->xkb_state, xkb_keycode, XKB_KEY_DOWN);
                    return;
                }

                u32 active_modifiers = input_get_active_modifier_mask();
                u32 base_keysym      = input_get_base_keysym(xkb_keycode, keysym);
                Action_Id action_id  = find_action_for_key_event(active_modifiers, base_keysym);

                if (action_id == ACTION_LOCK_SCREEN || action_id == ACTION_TOGGLE_LAUNCHER) {
                    execute_keybinding_for_key_event(active_modifiers, base_keysym);
                } else {
                    launcher_handle_key_press(xkb_keycode, keysym, active_modifiers);
                }
            } else {
                launcher_handle_key_release(xkb_keycode);
            }

            xkb_state_update_key(wayland_state->xkb_state, xkb_keycode, pressed ? XKB_KEY_DOWN : XKB_KEY_UP);
            return;
        }

        if (pressed) {
            consumed = input_handle_compositor_keybinding(xkb_keycode, keysym);
        }

        xkb_state_update_key(wayland_state->xkb_state, xkb_keycode, pressed ? XKB_KEY_DOWN : XKB_KEY_UP);
    } else if (wayland_session_lock_is_locked()) {
        wayland_session_lock_ensure_keyboard_focus();

        if (wayland_state->keyboard_focus != NULL && wayland_session_lock_surface_belongs_to_active_lock(wayland_state->keyboard_focus)) {
            wayland_seat_send_key(time_milliseconds, evdev_keycode, pressed);
        }

        return;
    } else if (lock_screen_is_locked() || launcher_is_open()) {
        return;
    }

    if (consumed) {
        wayland_seat_send_modifiers();
        return;
    }

    wayland_seat_send_key(time_milliseconds, evdev_keycode, pressed);
    wayland_seat_send_modifiers();
}

void window_manager_handle_host_modifiers(u32 depressed, u32 latched, u32 locked, u32 group) {
    if (wayland_state->xkb_state == NULL) return;

    xkb_state_update_mask(wayland_state->xkb_state, depressed, latched, locked, 0, 0, group);

    if (wayland_session_lock_is_locked()) {
        if (wayland_state->keyboard_focus != NULL && wayland_session_lock_surface_belongs_to_active_lock(wayland_state->keyboard_focus)) {
            wayland_seat_send_modifiers();
        }

        return;
    }

    if (lock_screen_is_locked() || launcher_is_open()) {
        backend_schedule_all_outputs();
        return;
    }

    wayland_seat_send_modifiers();
}

static Wayland_Surface *input_find_surface_in_tree(Wayland_Surface *surface, float64 origin_x, float64 origin_y, float64 target_x, float64 target_y, float64 *output_surface_x, float64 *output_surface_y, int depth) {
    if (surface == NULL || depth > 32) return NULL;

    Wayland_Subsurface *subsurface = NULL;

    wl_list_for_each_reverse(subsurface, &surface->subsurfaces_above, link) {
        Wayland_Surface *hit = input_find_surface_in_tree(subsurface->surface,
                                                          origin_x + (float64)subsurface->position_x,
                                                          origin_y + (float64)subsurface->position_y,
                                                          target_x, target_y,
                                                          output_surface_x, output_surface_y,
                                                          depth + 1);

        if (hit != NULL) return hit;
    }

    float64 draw_x = origin_x + (float64)surface->buffer_offset_x;
    float64 draw_y = origin_y + (float64)surface->buffer_offset_y;

    if (surface->has_window_geometry) {
        draw_x -= (float64)surface->window_geometry.x;
        draw_y -= (float64)surface->window_geometry.y;
    }

    float64 local_x = target_x - draw_x;
    float64 local_y = target_y - draw_y;

    if (wayland_surface_accepts_input_at(surface, local_x, local_y)) {
        if (output_surface_x != NULL) *output_surface_x = local_x;
        if (output_surface_y != NULL) *output_surface_y = local_y;
        return surface;
    }

    wl_list_for_each_reverse(subsurface, &surface->subsurfaces_below, link) {
        Wayland_Surface *hit = input_find_surface_in_tree(subsurface->surface,
                                                          origin_x + (float64)subsurface->position_x,
                                                          origin_y + (float64)subsurface->position_y,
                                                          target_x, target_y,
                                                          output_surface_x, output_surface_y,
                                                          depth + 1);

        if (hit != NULL) return hit;
    }

    return NULL;
}

static bool input_popup_belongs_to_window(const Wayland_Xdg_Popup *popup, const Managed_Window *target_window) {
    if (popup == NULL || target_window == NULL) return false;

    const Wayland_Xdg_Surface *current = popup->parent_xdg_surface;
    int depth                          = 0;

    while (current != NULL && depth < 32) {
        if (current->toplevel != NULL) {
            return current->toplevel->window == target_window;
        }

        if (current->popup == NULL) break;

        current = current->popup->parent_xdg_surface;
        depth += 1;
    }

    return false;
}

static Wayland_Surface *input_find_surface_in_windows_with_mode(Window_Mode mode, float64 x, float64 y, float64 *output_surface_x, float64 *output_surface_y, Managed_Window **output_window) {
    int workspace_index         = window_state->active_workspace_index;
    Output *output              = backend_get_primary_output();
    Managed_Window *drag_window = wayland_seat_drag_is_active() ? wayland_toplevel_drag_get_active_window() : NULL;

    for (int i = window_state->windows.count - 1; i >= 0; i--) {
        Managed_Window *window = window_state->windows.data[i];

        if (!window->mapped || window->workspace_index != workspace_index || window->mode != mode || window->surface == NULL) continue;

        if (window == drag_window) continue;

        if (!rectangle_integer_contains_point(window->logical_geometry, (int)x, (int)y)) continue;

        if (output != NULL && window->mode != WINDOW_MODE_FULLSCREEN && (int)y < layout_get_effective_bar_height(output)) continue;

        int border_width          = (window->mode == WINDOW_MODE_FULLSCREEN || window->mode == WINDOW_MODE_MAXIMIZED) ? 0 : settings.border_width;
        Rectangle_Integer content = rectangle_integer_inset(window->logical_geometry, border_width);
        float64 origin_x          = (float64)content.x;
        float64 origin_y          = (float64)content.y;

        if (window->mode == WINDOW_MODE_FULLSCREEN) {
            int effective_width  = window->surface->has_window_geometry ? window->surface->window_geometry.width : window->surface->width;
            int effective_height = window->surface->has_window_geometry ? window->surface->window_geometry.height : window->surface->height;

            if (effective_width > 0 && effective_width < content.width) {
                origin_x += (float64)(content.width - effective_width) * 0.5;
            }

            if (effective_height > 0 && effective_height < content.height) {
                origin_y += (float64)(content.height - effective_height) * 0.5;
            }
        }

        Wayland_Surface *hit = input_find_surface_in_tree(window->surface, origin_x, origin_y, x, y, output_surface_x, output_surface_y, 0);

        if (hit != NULL) {
            if (output_window != NULL) *output_window = window;
            return hit;
        }
    }

    return NULL;
}

static Wayland_Surface *input_find_surface_at(float64 x, float64 y, float64 *output_surface_x, float64 *output_surface_y, Managed_Window **output_window) {
    if (output_window != NULL) *output_window = NULL;

    Wayland_Surface *override_hit = xwayland_find_override_redirect_surface_at(x, y, output_surface_x, output_surface_y);

    if (override_hit != NULL) return override_hit;

    Wayland_Xdg_Popup *popup    = NULL;
    Managed_Window *drag_window = wayland_seat_drag_is_active() ? wayland_toplevel_drag_get_active_window() : NULL;

    wl_list_for_each_reverse(popup, &wayland_state->xdg_popups, link) {
        if (!popup->mapped || popup->xdg_surface == NULL || popup->xdg_surface->surface == NULL) continue;
        if (!wayland_xdg_popup_is_on_active_workspace(popup)) continue;
        if (drag_window != NULL && input_popup_belongs_to_window(popup, drag_window)) continue;

        Rectangle_Integer global_geometry = { 0 };

        if (!wayland_xdg_popup_get_global_geometry(popup, &global_geometry)) continue;

        Wayland_Surface *hit = input_find_surface_in_tree(popup->xdg_surface->surface,
                                                          (float64)global_geometry.x,
                                                          (float64)global_geometry.y,
                                                          x, y,
                                                          output_surface_x, output_surface_y,
                                                          0);

        if (hit != NULL) return hit;
    }

    static const Window_Mode mode_order[4] = {
        WINDOW_MODE_FULLSCREEN,
        WINDOW_MODE_FLOATING,
        WINDOW_MODE_MAXIMIZED,
        WINDOW_MODE_TILED,
    };

    for (int i = 0; i < 4; i++) {
        Wayland_Surface *hit = input_find_surface_in_windows_with_mode(mode_order[i], x, y, output_surface_x, output_surface_y, output_window);

        if (hit != NULL) return hit;
    }

    if (output_surface_x != NULL) *output_surface_x = x;
    if (output_surface_y != NULL) *output_surface_y = y;

    return NULL;
}

static Wayland_Surface *input_find_lock_surface_at(float64 target_x, float64 target_y, float64 *output_surface_x, float64 *output_surface_y) {
    Output *output        = backend_get_primary_output();
    Wayland_Surface *root = wayland_session_lock_get_mapped_surface_for_output(output);

    if (root == NULL) {
        if (output_surface_x != NULL) *output_surface_x = target_x;
        if (output_surface_y != NULL) *output_surface_y = target_y;
        return NULL;
    }

    return input_find_surface_in_tree(root, 0.0, 0.0, target_x, target_y, output_surface_x, output_surface_y, 0);
}

static bool input_find_surface_origin_in_tree(const Wayland_Surface *root, const Wayland_Surface *target, float64 origin_x, float64 origin_y, float64 *output_draw_x, float64 *output_draw_y, int depth);

static bool input_find_lock_surface_origin(const Wayland_Surface *target, float64 *output_draw_x, float64 *output_draw_y) {
    Output *output        = backend_get_primary_output();
    Wayland_Surface *root = wayland_session_lock_get_mapped_surface_for_output(output);

    if (root == NULL || target == NULL) return false;

    return input_find_surface_origin_in_tree(root, target, 0.0, 0.0, output_draw_x, output_draw_y, 0);
}

static void input_clamp_pointer_to_output(void) {
    Output *output = backend_get_primary_output();

    if (output == NULL) return;

    if (input_state->pointer_x < 0.0) input_state->pointer_x = 0.0;
    if (input_state->pointer_y < 0.0) input_state->pointer_y = 0.0;
    if (input_state->pointer_x >= (float64)output->width) input_state->pointer_x = (float64)(output->width - 1);
    if (input_state->pointer_y >= (float64)output->height) input_state->pointer_y = (float64)(output->height - 1);
}

static void input_update_pointer_position_internal(u32 time_milliseconds) {
    input_clamp_pointer_to_output();
    wayland_image_copy_capture_handle_cursor_changed();

    if (wayland_session_lock_is_locked()) {
        float64 surface_x        = 0.0;
        float64 surface_y        = 0.0;
        Wayland_Surface *surface = input_find_lock_surface_at(input_state->pointer_x, input_state->pointer_y, &surface_x, &surface_y);

        wayland_seat_update_pointer_focus(surface, surface_x, surface_y);

        if (surface != NULL) {
            wayland_seat_send_pointer_motion(surface, time_milliseconds, surface_x, surface_y);
        }

        backend_schedule_all_outputs();
        return;
    }

    if (lock_screen_is_locked()) {
        backend_schedule_all_outputs();
        return;
    }

    if (launcher_is_open()) {
        launcher_handle_pointer_motion(backend_get_primary_output(), input_state->pointer_x, input_state->pointer_y);
        return;
    }

    if (input_state->grab_mode != INTERACTIVE_GRAB_NONE) {
        Managed_Window *window = window_find_by_id(input_state->grabbed_window_id);

        if (window == NULL || !window->mapped) {
            input_state->grab_mode         = INTERACTIVE_GRAB_NONE;
            input_state->grabbed_window_id = 0;
        } else {
            int delta_x = (int)(input_state->pointer_x - input_state->grab_start_pointer_x);
            int delta_y = (int)(input_state->pointer_y - input_state->grab_start_pointer_y);

            if (input_state->grab_mode == INTERACTIVE_GRAB_MOVE) {
                Output *output  = backend_get_primary_output();
                int minimum_y   = (output != NULL) ? layout_get_effective_bar_height(output) : 0;
                int target_x    = input_state->grab_start_geometry.x + delta_x;
                int target_y    = MAX(minimum_y, input_state->grab_start_geometry.y + delta_y);

                window->saved_floating_geometry.x = target_x;
                window->saved_floating_geometry.y = target_y;
                window->logical_geometry          = window->saved_floating_geometry;

                if (window->toplevel != NULL) {
                    wayland_xdg_reconstrain_reactive_popups_for_toplevel(window->toplevel);
                }
            } else if (input_state->grab_mode == INTERACTIVE_GRAB_RESIZE) {
                Output *output    = backend_get_primary_output();
                int minimum_y     = (output != NULL) ? layout_get_effective_bar_height(output) : 0;
                u32 edges         = input_state->grab_resize_edges;
                int start_x       = input_state->grab_start_geometry.x;
                int start_y       = input_state->grab_start_geometry.y;
                int start_width   = input_state->grab_start_geometry.width;
                int start_height  = input_state->grab_start_geometry.height;
                int target_x      = start_x;
                int target_y      = start_y;
                int target_width  = start_width;
                int target_height = start_height;

                if ((edges & XDG_TOPLEVEL_RESIZE_EDGE_LEFT) != 0) {
                    target_width = start_width - delta_x;
                } else if ((edges & XDG_TOPLEVEL_RESIZE_EDGE_RIGHT) != 0) {
                    target_width = start_width + delta_x;
                }

                if ((edges & XDG_TOPLEVEL_RESIZE_EDGE_TOP) != 0) {
                    target_height = start_height - delta_y;
                } else if ((edges & XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM) != 0) {
                    target_height = start_height + delta_y;
                }

                window_clamp_floating_size(window, target_width, target_height, &target_width, &target_height);

                if ((edges & XDG_TOPLEVEL_RESIZE_EDGE_LEFT) != 0) {
                    target_x = start_x + (start_width - target_width);
                }

                if ((edges & XDG_TOPLEVEL_RESIZE_EDGE_TOP) != 0) {
                    target_y = start_y + (start_height - target_height);

                    if (target_y < minimum_y) {
                        int overflow = minimum_y - target_y;
                        target_y     = minimum_y;
                        target_height = MAX(64, target_height - overflow);
                        window_clamp_floating_size(window, target_width, target_height, &target_width, &target_height);
                    }
                }

                window->saved_floating_geometry = (Rectangle_Integer) {
                    .x      = target_x,
                    .y      = target_y,
                    .width  = target_width,
                    .height = target_height,
                };
                window->logical_geometry = window->saved_floating_geometry;

                window_send_configure(window, window->id == window_state->focused_window_id, false);

                if (window->toplevel != NULL) {
                    wayland_xdg_reconstrain_reactive_popups_for_toplevel(window->toplevel);
                }
            }

            wayland_image_copy_capture_mark_all_dirty();
            backend_schedule_all_outputs();
            return;
        }
    }

    if (wayland_seat_drag_is_active()) {
        wayland_toplevel_drag_handle_motion(input_state->pointer_x, input_state->pointer_y);
    }

    float64 surface_x        = 0.0;
    float64 surface_y        = 0.0;
    Managed_Window *window   = NULL;
    Wayland_Surface *surface = input_find_surface_at(input_state->pointer_x, input_state->pointer_y, &surface_x, &surface_y, &window);

    if (wayland_seat_drag_is_active()) {
        wayland_seat_drag_handle_motion(surface, time_milliseconds, surface_x, surface_y);
        backend_schedule_all_outputs();
        return;
    }

    if (wayland_xdg_has_active_popup_grab()) {
        struct wl_client *grab_client = wayland_xdg_get_popup_grab_client();

        if (surface != NULL && surface->resource != NULL && wl_resource_get_client(surface->resource) == grab_client) {
            wayland_seat_update_pointer_focus(surface, surface_x, surface_y);
            wayland_seat_send_pointer_motion(surface, time_milliseconds, surface_x, surface_y);
        } else {
            wayland_seat_update_pointer_focus(NULL, 0.0, 0.0);
        }

        backend_schedule_all_outputs();
        return;
    }

    if (settings.focus_follows_pointer && window != NULL && window->id != window_state->focused_window_id) {
        window_focus(window);
    }

    wayland_seat_update_pointer_focus(surface, surface_x, surface_y);

    if (surface != NULL) {
        wayland_seat_send_pointer_motion(surface, time_milliseconds, surface_x, surface_y);
    }

    backend_schedule_all_outputs();
}

void window_manager_handle_pointer_motion_absolute(u32 time_milliseconds, float64 x, float64 y) {
    wayland_idle_notify_activity();

    input_state->active_cursor_is_tablet_tool = false;
    input_state->active_cursor_tool           = NULL;
    input_state->pointer_x                    = x;
    input_state->pointer_y                    = y;

    input_update_pointer_position_internal(time_milliseconds);
}

void window_manager_handle_pointer_motion_relative(u32 time_milliseconds, float64 delta_x, float64 delta_y) {
    wayland_idle_notify_activity();

    input_state->active_cursor_is_tablet_tool = false;
    input_state->active_cursor_tool           = NULL;
    input_state->pointer_x                   += delta_x;
    input_state->pointer_y                   += delta_y;

    input_update_pointer_position_internal(time_milliseconds);
}

void window_manager_handle_pointer_button(u32 time_milliseconds, u32 button_code, bool pressed) {
    wayland_idle_notify_activity();

    if (wayland_session_lock_is_locked()) {
        float64 surface_x        = 0.0;
        float64 surface_y        = 0.0;
        Wayland_Surface *surface = input_find_lock_surface_at(input_state->pointer_x, input_state->pointer_y, &surface_x, &surface_y);

        if (pressed && surface != NULL) {
            Wayland_Surface *root_surface = wayland_session_lock_get_root_surface(surface);

            if (root_surface != NULL) {
                wayland_seat_set_keyboard_focus(root_surface);
            }
        }

        wayland_seat_update_pointer_focus(surface, surface_x, surface_y);

        if (surface != NULL || (wayland_state->pointer_focus != NULL && wayland_session_lock_surface_belongs_to_active_lock(wayland_state->pointer_focus))) {
            wayland_seat_send_pointer_button(time_milliseconds, button_code, pressed);
        }

        backend_schedule_all_outputs();
        return;
    }

    if (lock_screen_is_locked()) return;

    if (launcher_is_open()) {
        Output *output = backend_get_primary_output();

        if (pressed && button_code == BTN_LEFT && !launcher_is_scrollbar_dragging() &&
            bar_hit_test_launcher_button(output, (int)input_state->pointer_x, (int)input_state->pointer_y)) {
            launcher_close();
        } else {
            launcher_handle_pointer_button(output, input_state->pointer_x, input_state->pointer_y, button_code, pressed);
        }

        return;
    }

    if (!pressed && wayland_seat_drag_is_active()) {
        wayland_seat_drag_handle_drop();
        backend_schedule_all_outputs();
        return;
    }

    if (!pressed && input_state->grab_mode != INTERACTIVE_GRAB_NONE) {
        Managed_Window *resized_window = NULL;

        if (input_state->grab_mode == INTERACTIVE_GRAB_RESIZE) {
            resized_window = window_find_by_id(input_state->grabbed_window_id);
        }

        input_state->grab_mode         = INTERACTIVE_GRAB_NONE;
        input_state->grabbed_window_id = 0;
        input_state->grab_resize_edges = XDG_TOPLEVEL_RESIZE_EDGE_NONE;

        Output *output = backend_get_primary_output();

        if (output != NULL) {
            layout_arrange_workspace(output, window_state->active_workspace_index);
        }

        if (resized_window != NULL && resized_window->mapped) {
            window_send_configure(resized_window, resized_window->id == window_state->focused_window_id, true);
        }

        backend_schedule_all_outputs();
        return;
    }

    if (pressed && button_code == BTN_LEFT && !bar_active_workspace_has_fullscreen()) {
        Output *output = backend_get_primary_output();

        if (bar_hit_test_launcher_button(output, (int)input_state->pointer_x, (int)input_state->pointer_y)) {
            launcher_toggle();
            return;
        }

        int clicked_workspace = bar_hit_test_workspace(output, (int)input_state->pointer_x, (int)input_state->pointer_y);

        if (clicked_workspace >= 0) {
            window_switch_workspace(clicked_workspace);
            return;
        }
    }

    if (wayland_seat_drag_is_active()) {
        wayland_toplevel_drag_handle_motion(input_state->pointer_x, input_state->pointer_y);
    }

    float64 surface_x        = 0.0;
    float64 surface_y        = 0.0;
    Managed_Window *window   = NULL;
    Wayland_Surface *surface = input_find_surface_at(input_state->pointer_x, input_state->pointer_y, &surface_x, &surface_y, &window);

    if (pressed && input_is_compositor_modifier_active() && window != NULL) {
        window_focus(window);

        if (button_code == BTN_LEFT) {
            input_begin_interactive_move(window);
            return;
        }

        if (button_code == BTN_RIGHT) {
            input_begin_interactive_resize(window);
            return;
        }
    }

    if (pressed) {
        if (wayland_xdg_has_active_popup_grab()) {
            struct wl_client *grab_client = wayland_xdg_get_popup_grab_client();

            if (surface == NULL || surface->resource == NULL || wl_resource_get_client(surface->resource) != grab_client) {
                wayland_xdg_dismiss_grabbed_popups();
            } else {
                wayland_seat_update_pointer_focus(surface, surface_x, surface_y);
                wayland_seat_send_pointer_button(time_milliseconds, button_code, pressed);
                backend_schedule_all_outputs();
                return;
            }
        }

        if (window != NULL) {
            window_focus(window);
        } else if (surface == NULL) {
            wayland_xdg_dismiss_popups();
        }
    }

    wayland_seat_update_pointer_focus(surface, surface_x, surface_y);
    wayland_seat_send_pointer_button(time_milliseconds, button_code, pressed);
    backend_schedule_all_outputs();
}

void window_manager_handle_pointer_axis(u32 time_milliseconds, bool horizontal, float64 delta_value) {
    wayland_idle_notify_activity();

    if (wayland_session_lock_is_locked()) {
        if (wayland_state->pointer_focus != NULL && wayland_session_lock_surface_belongs_to_active_lock(wayland_state->pointer_focus)) {
            wayland_seat_send_pointer_axis(time_milliseconds, horizontal, delta_value);
        }

        return;
    }

    if (lock_screen_is_locked()) return;

    if (launcher_is_open()) {
        launcher_handle_pointer_axis(backend_get_primary_output(), horizontal, delta_value);
        return;
    }

    wayland_seat_send_pointer_axis(time_milliseconds, horizontal, delta_value);
}

void window_manager_handle_pointer_axis_detailed(u32 time_milliseconds, bool horizontal, float64 delta_value, s32 value120, u32 axis_source, bool is_stop) {
    wayland_idle_notify_activity();

    if (wayland_session_lock_is_locked()) {
        if (wayland_state->pointer_focus != NULL && wayland_session_lock_surface_belongs_to_active_lock(wayland_state->pointer_focus)) {
            wayland_seat_send_pointer_axis_detailed(time_milliseconds, horizontal, delta_value, value120, axis_source, is_stop);
        }

        return;
    }

    if (lock_screen_is_locked()) return;

    if (launcher_is_open()) {
        if (!is_stop) {
            launcher_handle_pointer_axis(backend_get_primary_output(), horizontal, delta_value);
        }

        return;
    }

    wayland_seat_send_pointer_axis_detailed(time_milliseconds, horizontal, delta_value, value120, axis_source, is_stop);
}

void window_manager_handle_touch_down(u32 time_milliseconds, s32 touch_id, float64 x, float64 y) {
    wayland_idle_notify_activity();

    if (wayland_session_lock_is_locked()) {
        float64 surface_x        = 0.0;
        float64 surface_y        = 0.0;
        Wayland_Surface *surface = input_find_lock_surface_at(x, y, &surface_x, &surface_y);

        if (surface != NULL) {
            Wayland_Surface *root_surface = wayland_session_lock_get_root_surface(surface);

            if (root_surface != NULL) {
                wayland_seat_set_keyboard_focus(root_surface);
            }

            wayland_seat_send_touch_down(surface, time_milliseconds, touch_id, surface_x, surface_y);
        }

        backend_schedule_all_outputs();
        return;
    }

    if (lock_screen_is_locked() || launcher_is_open()) return;

    float64 surface_x        = 0.0;
    float64 surface_y        = 0.0;
    Managed_Window *window   = NULL;
    Wayland_Surface *surface = input_find_surface_at(x, y, &surface_x, &surface_y, &window);

    if (window != NULL) {
        window_focus(window);
    }

    if (surface != NULL) {
        wayland_seat_send_touch_down(surface, time_milliseconds, touch_id, surface_x, surface_y);
    }

    backend_schedule_all_outputs();
}

void window_manager_handle_touch_motion(u32 time_milliseconds, s32 touch_id, float64 x, float64 y) {
    wayland_idle_notify_activity();

    if (wayland_session_lock_is_locked()) {
        float64 surface_x        = 0.0;
        float64 surface_y        = 0.0;
        Wayland_Surface *surface = input_find_lock_surface_at(x, y, &surface_x, &surface_y);

        if (surface != NULL) {
            wayland_seat_send_touch_motion(time_milliseconds, touch_id, surface_x, surface_y);
        }

        return;
    }

    if (lock_screen_is_locked() || launcher_is_open()) return;

    float64 surface_x        = 0.0;
    float64 surface_y        = 0.0;
    Wayland_Surface *surface = input_find_surface_at(x, y, &surface_x, &surface_y, NULL);

    if (surface != NULL) {
        wayland_seat_send_touch_motion(time_milliseconds, touch_id, surface_x, surface_y);
    }
}

void window_manager_handle_touch_up(u32 time_milliseconds, s32 touch_id) {
    wayland_idle_notify_activity();

    if (wayland_session_lock_is_locked()) {
        wayland_seat_send_touch_up(time_milliseconds, touch_id);
        return;
    }

    if (lock_screen_is_locked() || launcher_is_open()) return;

    wayland_seat_send_touch_up(time_milliseconds, touch_id);
}

void window_manager_handle_touch_frame(void) {
    if (wayland_session_lock_is_locked()) {
        wayland_seat_send_touch_frame();
        return;
    }

    if (lock_screen_is_locked() || launcher_is_open()) return;

    wayland_seat_send_touch_frame();
}

void window_manager_handle_touch_cancel(void) {
    wayland_seat_send_touch_cancel();
}

static bool input_find_surface_origin_in_tree(const Wayland_Surface *root, const Wayland_Surface *target, float64 origin_x, float64 origin_y, float64 *output_draw_x, float64 *output_draw_y, int depth) {
    if (root == NULL || target == NULL || depth > 32) return false;

    if (root == target) {
        float64 draw_x = origin_x + (float64)root->buffer_offset_x;
        float64 draw_y = origin_y + (float64)root->buffer_offset_y;

        if (root->has_window_geometry) {
            draw_x -= (float64)root->window_geometry.x;
            draw_y -= (float64)root->window_geometry.y;
        }

        if (output_draw_x != NULL) *output_draw_x = draw_x;
        if (output_draw_y != NULL) *output_draw_y = draw_y;
        return true;
    }

    Wayland_Subsurface *subsurface = NULL;

    wl_list_for_each(subsurface, &root->subsurfaces_above, link) {
        if (input_find_surface_origin_in_tree(subsurface->surface, target,
                                              origin_x + (float64)subsurface->position_x,
                                              origin_y + (float64)subsurface->position_y,
                                              output_draw_x, output_draw_y,
                                              depth + 1)) {
            return true;
        }
    }

    wl_list_for_each(subsurface, &root->subsurfaces_below, link) {
        if (input_find_surface_origin_in_tree(subsurface->surface, target,
                                              origin_x + (float64)subsurface->position_x,
                                              origin_y + (float64)subsurface->position_y,
                                              output_draw_x, output_draw_y,
                                              depth + 1)) {
            return true;
        }
    }

    return false;
}

static bool input_find_surface_origin(const Wayland_Surface *target, float64 *output_draw_x, float64 *output_draw_y, Managed_Window **output_window) {
    if (output_window != NULL) *output_window = NULL;
    if (target == NULL) return false;

    if (xwayland_find_override_redirect_surface_origin(target, output_draw_x, output_draw_y)) {
        return true;
    }

    Wayland_Xdg_Popup *popup = NULL;

    wl_list_for_each(popup, &wayland_state->xdg_popups, link) {
        if (!popup->mapped || popup->xdg_surface == NULL || popup->xdg_surface->surface == NULL) continue;
        if (!wayland_xdg_popup_is_on_active_workspace(popup)) continue;

        Rectangle_Integer global_geometry = { 0 };

        if (!wayland_xdg_popup_get_global_geometry(popup, &global_geometry)) continue;

        if (input_find_surface_origin_in_tree(popup->xdg_surface->surface, target,
                                              (float64)global_geometry.x,
                                              (float64)global_geometry.y,
                                              output_draw_x, output_draw_y,
                                              0)) {
            return true;
        }
    }

    int active_workspace = window_state->active_workspace_index;

    for (int i = 0; i < window_state->windows.count; i++) {
        Managed_Window *window = window_state->windows.data[i];

        if (!window->mapped || window->workspace_index != active_workspace || window->surface == NULL) continue;

        int border_width          = (window->mode == WINDOW_MODE_FULLSCREEN || window->mode == WINDOW_MODE_MAXIMIZED) ? 0 : settings.border_width;
        Rectangle_Integer content = rectangle_integer_inset(window->logical_geometry, border_width);
        float64 origin_x          = (float64)content.x;
        float64 origin_y          = (float64)content.y;

        if (window->mode == WINDOW_MODE_FULLSCREEN) {
            int effective_width  = window->surface->has_window_geometry ? window->surface->window_geometry.width : window->surface->width;
            int effective_height = window->surface->has_window_geometry ? window->surface->window_geometry.height : window->surface->height;

            if (effective_width > 0 && effective_width < content.width) {
                origin_x += (float64)(content.width - effective_width) * 0.5;
            }

            if (effective_height > 0 && effective_height < content.height) {
                origin_y += (float64)(content.height - effective_height) * 0.5;
            }
        }

        if (input_find_surface_origin_in_tree(window->surface, target, origin_x, origin_y, output_draw_x, output_draw_y, 0)) {
            if (output_window != NULL) *output_window = window;
            return true;
        }
    }

    return false;
}

static u32 input_map_tablet_button_to_pointer_button(u32 button_code) {
    switch (button_code) {
        case BTN_STYLUS:
            return BTN_RIGHT;
        case BTN_STYLUS2:
            return BTN_MIDDLE;
        default:
            return button_code;
    }
}

static void input_tablet_end_pointer_emulation(Wayland_Tablet_Tool *tool, u32 time_milliseconds) {
    if (tool == NULL || !tool->pointer_emulation_active) return;

    for (int i = 0; i < tool->emulated_button_count; i++) {
        wayland_seat_send_pointer_button(time_milliseconds, tool->emulated_buttons[i], false);
    }

    tool->emulated_button_count = 0;

    if (tool->emulated_tip_down) {
        wayland_seat_send_pointer_button(time_milliseconds, BTN_LEFT, false);
        tool->emulated_tip_down = false;
    }

    tool->pointer_emulation_active = false;
}

static void input_tablet_track_emulated_button(Wayland_Tablet_Tool *tool, u32 pointer_button, bool pressed) {
    if (tool == NULL) return;

    if (pressed) {
        for (int i = 0; i < tool->emulated_button_count; i++) {
            if (tool->emulated_buttons[i] == pointer_button) return;
        }

        if (tool->emulated_button_count < MAXIMUM_TABLET_TOOL_BUTTONS) {
            tool->emulated_buttons[tool->emulated_button_count++] = pointer_button;
        }

        return;
    }

    for (int i = 0; i < tool->emulated_button_count; i++) {
        if (tool->emulated_buttons[i] == pointer_button) {
            for (int shift_index = i + 1; shift_index < tool->emulated_button_count; shift_index++) {
                tool->emulated_buttons[shift_index - 1] = tool->emulated_buttons[shift_index];
            }

            tool->emulated_button_count -= 1;
            return;
        }
    }
}

static void input_tablet_finish_interactive_grab(void) {
    Managed_Window *resized_window = NULL;

    if (input_state->grab_mode == INTERACTIVE_GRAB_RESIZE) {
        resized_window = window_find_by_id(input_state->grabbed_window_id);
    }

    input_state->grab_mode         = INTERACTIVE_GRAB_NONE;
    input_state->grabbed_window_id = 0;
    input_state->grab_resize_edges = XDG_TOPLEVEL_RESIZE_EDGE_NONE;

    Output *output = backend_get_primary_output();

    if (output != NULL) {
        layout_arrange_workspace(output, window_state->active_workspace_index);
    }

    if (resized_window != NULL && resized_window->mapped) {
        window_send_configure(resized_window, resized_window->id == window_state->focused_window_id, true);
    }
}

void window_manager_handle_tablet_tool_event(Wayland_Tablet *tablet, Wayland_Tablet_Tool *tool, const Tablet_Tool_Frame_Event *frame_event) {
    if (tool == NULL || tool->removed || frame_event == NULL) return;

    wayland_idle_notify_activity();

    bool leaving_proximity = (frame_event->has_proximity_change && !frame_event->proximity_in);

    if (frame_event->has_proximity_change && frame_event->proximity_in) {
        tool->in_proximity   = true;
        tool->current_tablet = tablet;
    }

    if (frame_event->has_position) {
        tool->global_x         = frame_event->global_x;
        tool->global_y         = frame_event->global_y;
        input_state->pointer_x = frame_event->global_x;
        input_state->pointer_y = frame_event->global_y;
        input_clamp_pointer_to_output();
        tool->global_x         = input_state->pointer_x;
        tool->global_y         = input_state->pointer_y;
    }

    if (tool->in_proximity && !leaving_proximity) {
        input_state->active_cursor_is_tablet_tool = true;
        input_state->active_cursor_tool           = tool;
    }

    if (leaving_proximity) {
        if (input_state->grab_mode != INTERACTIVE_GRAB_NONE) {
            input_tablet_finish_interactive_grab();
        }

        if (wayland_seat_drag_is_active()) {
            wayland_seat_drag_handle_drop();
        }

        input_tablet_end_pointer_emulation(tool, frame_event->time_milliseconds);
        wayland_tablet_tool_send_frame(tablet, tool, NULL, 0.0, 0.0, frame_event);
        input_clear_active_tablet_cursor(tool);
        backend_schedule_all_outputs();
        return;
    }

    if (wayland_session_lock_is_locked()) {
        float64 surface_x        = 0.0;
        float64 surface_y        = 0.0;
        Wayland_Surface *surface = NULL;
        bool has_implicit_grab   = (tool->grab_surface != NULL && (tool->tip_down || tool->pressed_button_count > 0) &&
                                    wayland_session_lock_surface_belongs_to_active_lock(tool->grab_surface));

        if (has_implicit_grab) {
            float64 draw_x = 0.0;
            float64 draw_y = 0.0;

            if (input_find_lock_surface_origin(tool->grab_surface, &draw_x, &draw_y)) {
                surface   = tool->grab_surface;
                surface_x = tool->global_x - draw_x;
                surface_y = tool->global_y - draw_y;
            } else {
                tool->grab_surface = NULL;
            }
        }

        if (surface == NULL) {
            surface = input_find_lock_surface_at(tool->global_x, tool->global_y, &surface_x, &surface_y);
        }

        if (frame_event->has_tip_change && frame_event->tip_down && surface != NULL) {
            Wayland_Surface *root_surface = wayland_session_lock_get_root_surface(surface);

            if (root_surface != NULL) {
                wayland_seat_set_keyboard_focus(root_surface);
            }
        }

        if (surface == NULL || surface->resource == NULL) {
            if (tool->focus_surface != NULL) {
                wayland_tablet_tool_leave_focus(tool, frame_event->time_milliseconds, false);
            }

            if (tool->pointer_emulation_active) {
                input_tablet_end_pointer_emulation(tool, frame_event->time_milliseconds);
                wayland_seat_update_pointer_focus(NULL, 0.0, 0.0);
            }

            if (frame_event->has_tip_change) {
                tool->tip_down = frame_event->tip_down;
            }

            backend_schedule_all_outputs();
            return;
        }

        struct wl_client *target_client = wl_resource_get_client(surface->resource);

        if (wayland_tablet_client_has_tool_resource(target_client, tool)) {
            if (tool->pointer_emulation_active) {
                input_tablet_end_pointer_emulation(tool, frame_event->time_milliseconds);
            }

            if ((frame_event->has_tip_change && frame_event->tip_down) || (frame_event->has_button && frame_event->button_pressed)) {
                tool->grab_surface = surface;
            }

            wayland_tablet_tool_send_frame(tablet, tool, surface, surface_x, surface_y, frame_event);

            if (!tool->tip_down && tool->pressed_button_count == 0) {
                tool->grab_surface = NULL;
            }
        } else {
            if (tool->focus_surface != NULL) {
                wayland_tablet_tool_leave_focus(tool, frame_event->time_milliseconds, false);
            }

            tool->pointer_emulation_active = true;
            wayland_seat_update_pointer_focus(surface, surface_x, surface_y);

            if (frame_event->has_position) {
                wayland_seat_send_pointer_motion(surface, frame_event->time_milliseconds, surface_x, surface_y);
            }

            if (frame_event->has_wheel && frame_event->wheel_degrees != 0.0) {
                s32 value120 = frame_event->wheel_clicks * 120;
                wayland_seat_send_pointer_axis_detailed(frame_event->time_milliseconds, false, frame_event->wheel_degrees, value120, WL_POINTER_AXIS_SOURCE_WHEEL, false);
            }

            if (frame_event->has_tip_change) {
                tool->emulated_tip_down = frame_event->tip_down;
                tool->tip_down          = frame_event->tip_down;
                wayland_seat_send_pointer_button(frame_event->time_milliseconds, BTN_LEFT, frame_event->tip_down);
            }

            if (frame_event->has_button) {
                u32 pointer_button = input_map_tablet_button_to_pointer_button(frame_event->button_code);
                input_tablet_track_emulated_button(tool, pointer_button, frame_event->button_pressed);
                wayland_seat_send_pointer_button(frame_event->time_milliseconds, pointer_button, frame_event->button_pressed);
            }
        }

        backend_schedule_all_outputs();
        return;
    }

    if (lock_screen_is_locked()) {
        backend_schedule_all_outputs();
        return;
    }

    if (launcher_is_open()) {
        Output *output = backend_get_primary_output();

        if (frame_event->has_position) {
            launcher_handle_pointer_motion(output, input_state->pointer_x, input_state->pointer_y);
        }

        if (frame_event->has_tip_change) {
            if (frame_event->tip_down && !launcher_is_scrollbar_dragging() &&
                bar_hit_test_launcher_button(output, (int)input_state->pointer_x, (int)input_state->pointer_y)) {
                launcher_close();
            } else {
                launcher_handle_pointer_button(output, input_state->pointer_x, input_state->pointer_y, BTN_LEFT, frame_event->tip_down);
            }
        }

        return;
    }

    if (frame_event->has_tip_change && !frame_event->tip_down) {
        if (wayland_seat_drag_is_active()) {
            wayland_seat_drag_handle_drop();
            tool->tip_down = false;
            backend_schedule_all_outputs();
            return;
        }

        if (input_state->grab_mode != INTERACTIVE_GRAB_NONE) {
            input_tablet_finish_interactive_grab();
            tool->tip_down = false;
            backend_schedule_all_outputs();
            return;
        }
    }

    if (input_state->grab_mode != INTERACTIVE_GRAB_NONE) {
        if (frame_event->has_position) {
            input_update_pointer_position_internal(frame_event->time_milliseconds);
        }

        return;
    }

    if (wayland_seat_drag_is_active()) {
        if (frame_event->has_position) {
            wayland_toplevel_drag_handle_motion(tool->global_x, tool->global_y);

            float64 drag_surface_x   = 0.0;
            float64 drag_surface_y   = 0.0;
            Wayland_Surface *surface = input_find_surface_at(tool->global_x, tool->global_y, &drag_surface_x, &drag_surface_y, NULL);

            wayland_seat_drag_handle_motion(surface, frame_event->time_milliseconds, drag_surface_x, drag_surface_y);
            backend_schedule_all_outputs();
        }

        return;
    }

    if (frame_event->has_tip_change && frame_event->tip_down && !bar_active_workspace_has_fullscreen()) {
        Output *output = backend_get_primary_output();

        if (bar_hit_test_launcher_button(output, (int)tool->global_x, (int)tool->global_y)) {
            launcher_toggle();
            return;
        }

        int clicked_workspace = bar_hit_test_workspace(output, (int)tool->global_x, (int)tool->global_y);

        if (clicked_workspace >= 0) {
            window_switch_workspace(clicked_workspace);
            return;
        }
    }

    float64 surface_x        = 0.0;
    float64 surface_y        = 0.0;
    Managed_Window *window   = NULL;
    Wayland_Surface *surface = NULL;

    bool has_implicit_grab = (tool->grab_surface != NULL && (tool->tip_down || tool->pressed_button_count > 0));

    if (has_implicit_grab) {
        float64 draw_x = 0.0;
        float64 draw_y = 0.0;

        if (input_find_surface_origin(tool->grab_surface, &draw_x, &draw_y, &window)) {
            surface   = tool->grab_surface;
            surface_x = tool->global_x - draw_x;
            surface_y = tool->global_y - draw_y;
        } else {
            tool->grab_surface = NULL;
        }
    }

    if (surface == NULL) {
        surface = input_find_surface_at(tool->global_x, tool->global_y, &surface_x, &surface_y, &window);
    }

    if (input_is_compositor_modifier_active() && window != NULL) {
        if (frame_event->has_tip_change && frame_event->tip_down) {
            window_focus(window);
            input_begin_interactive_move(window);
            return;
        }

        if (frame_event->has_button && frame_event->button_pressed && frame_event->button_code == BTN_STYLUS) {
            window_focus(window);
            input_begin_interactive_resize(window);
            return;
        }
    }

    if (frame_event->has_tip_change && frame_event->tip_down) {
        if (wayland_xdg_has_active_popup_grab()) {
            struct wl_client *grab_client = wayland_xdg_get_popup_grab_client();

            if (surface == NULL || surface->resource == NULL || wl_resource_get_client(surface->resource) != grab_client) {
                wayland_xdg_dismiss_grabbed_popups();
            }
        }

        if (window != NULL) {
            window_focus(window);
        } else if (surface == NULL) {
            wayland_xdg_dismiss_popups();
        }
    } else if (settings.focus_follows_pointer && window != NULL && window->id != window_state->focused_window_id) {
        window_focus(window);
    }

    if (!has_implicit_grab && wayland_xdg_has_active_popup_grab()) {
        struct wl_client *grab_client = wayland_xdg_get_popup_grab_client();

        if (surface == NULL || surface->resource == NULL || wl_resource_get_client(surface->resource) != grab_client) {
            surface = NULL;
        }
    }

    if (surface == NULL || surface->resource == NULL) {
        if (tool->focus_surface != NULL) {
            wayland_tablet_tool_leave_focus(tool, frame_event->time_milliseconds, false);
        }

        if (tool->pointer_emulation_active) {
            input_tablet_end_pointer_emulation(tool, frame_event->time_milliseconds);
            wayland_seat_update_pointer_focus(NULL, 0.0, 0.0);
        }

        if (frame_event->has_tip_change) {
            tool->tip_down = frame_event->tip_down;
        }

        backend_schedule_all_outputs();
        return;
    }

    struct wl_client *target_client = wl_resource_get_client(surface->resource);

    if (wayland_tablet_client_has_tool_resource(target_client, tool)) {
        if (tool->pointer_emulation_active) {
            input_tablet_end_pointer_emulation(tool, frame_event->time_milliseconds);
        }

        if ((frame_event->has_tip_change && frame_event->tip_down) || (frame_event->has_button && frame_event->button_pressed)) {
            tool->grab_surface = surface;
        }

        wayland_tablet_tool_send_frame(tablet, tool, surface, surface_x, surface_y, frame_event);

        if (!tool->tip_down && tool->pressed_button_count == 0) {
            tool->grab_surface = NULL;
        }
    } else {
        if (tool->focus_surface != NULL) {
            wayland_tablet_tool_leave_focus(tool, frame_event->time_milliseconds, false);
        }

        tool->pointer_emulation_active = true;
        wayland_seat_update_pointer_focus(surface, surface_x, surface_y);

        if (frame_event->has_position) {
            wayland_seat_send_pointer_motion(surface, frame_event->time_milliseconds, surface_x, surface_y);
        }

        if (frame_event->has_wheel && frame_event->wheel_degrees != 0.0) {
            s32 value120 = frame_event->wheel_clicks * 120;
            wayland_seat_send_pointer_axis_detailed(frame_event->time_milliseconds, false, frame_event->wheel_degrees, value120, WL_POINTER_AXIS_SOURCE_WHEEL, false);
        }

        if (frame_event->has_tip_change) {
            tool->emulated_tip_down = frame_event->tip_down;
            tool->tip_down          = frame_event->tip_down;
            wayland_seat_send_pointer_button(frame_event->time_milliseconds, BTN_LEFT, frame_event->tip_down);
        }

        if (frame_event->has_button) {
            u32 pointer_button = input_map_tablet_button_to_pointer_button(frame_event->button_code);
            input_tablet_track_emulated_button(tool, pointer_button, frame_event->button_pressed);
            wayland_seat_send_pointer_button(frame_event->time_milliseconds, pointer_button, frame_event->button_pressed);
        }
    }

    backend_schedule_all_outputs();
}

void window_manager_handle_tablet_pad_button(Wayland_Tablet_Pad *pad, u32 time_milliseconds, u32 group_index, u32 mode, u32 button_index, bool pressed, bool is_mode_toggle) {
    wayland_idle_notify_activity();

    if (wayland_session_lock_is_locked() && (pad == NULL || !wayland_session_lock_surface_belongs_to_active_lock(pad->focus_surface))) return;
    if (lock_screen_is_locked() || launcher_is_open()) return;

    wayland_tablet_pad_send_button(pad, time_milliseconds, group_index, mode, button_index, pressed, is_mode_toggle);
}

void window_manager_handle_tablet_pad_mode_switch(Wayland_Tablet_Pad *pad, u32 time_milliseconds, u32 group_index, u32 mode) {
    wayland_idle_notify_activity();

    if (wayland_session_lock_is_locked() && (pad == NULL || !wayland_session_lock_surface_belongs_to_active_lock(pad->focus_surface))) return;
    if (lock_screen_is_locked() || launcher_is_open()) return;

    wayland_tablet_pad_send_mode_switch(pad, time_milliseconds, group_index, mode);
}

void window_manager_handle_tablet_pad_ring(Wayland_Tablet_Pad *pad, u32 time_milliseconds, u32 ring_index, bool has_angle, float64 angle_degrees, bool is_stop, bool is_finger_source) {
    wayland_idle_notify_activity();

    if (wayland_session_lock_is_locked() && (pad == NULL || !wayland_session_lock_surface_belongs_to_active_lock(pad->focus_surface))) return;
    if (lock_screen_is_locked() || launcher_is_open()) return;

    wayland_tablet_pad_send_ring(pad, time_milliseconds, ring_index, has_angle, angle_degrees, is_stop, is_finger_source);
}

void window_manager_handle_tablet_pad_strip(Wayland_Tablet_Pad *pad, u32 time_milliseconds, u32 strip_index, bool has_position, u32 position_value, bool is_stop, bool is_finger_source) {
    wayland_idle_notify_activity();

    if (wayland_session_lock_is_locked() && (pad == NULL || !wayland_session_lock_surface_belongs_to_active_lock(pad->focus_surface))) return;
    if (lock_screen_is_locked() || launcher_is_open()) return;

    wayland_tablet_pad_send_strip(pad, time_milliseconds, strip_index, has_position, position_value, is_stop, is_finger_source);
}

void window_manager_handle_tablet_pad_dial(Wayland_Tablet_Pad *pad, u32 time_milliseconds, u32 dial_index, s32 delta_value120) {
    wayland_idle_notify_activity();

    if (wayland_session_lock_is_locked() && (pad == NULL || !wayland_session_lock_surface_belongs_to_active_lock(pad->focus_surface))) return;
    if (lock_screen_is_locked() || launcher_is_open()) return;

    wayland_tablet_pad_send_dial(pad, time_milliseconds, dial_index, delta_value120);
}

void window_manager_handle_output_geometry_changed(Output *output, int physical_width, int physical_height, float32 scale) {
    if (output == NULL) return;

    int clamped_physical_width  = MAX(1, physical_width);
    int clamped_physical_height = MAX(1, physical_height);
    float32 normalized_scale    = backend_normalize_scale(scale);
    int previous_width          = output->width;
    int previous_height         = output->height;
    int previous_physical_width = output->physical_width;
    int previous_physical_height = output->physical_height;
    float32 previous_scale      = output->scale;

    output->physical_width  = clamped_physical_width;
    output->physical_height = clamped_physical_height;
    output->scale           = normalized_scale;
    backend_output_recompute_logical_size(output);

    if (previous_physical_width == output->physical_width &&
        previous_physical_height == output->physical_height &&
        previous_width == output->width &&
        previous_height == output->height &&
        previous_scale == output->scale) {
        return;
    }

    input_clamp_pointer_to_output();
    wayland_output_notify_mode_changed(output);
    layout_arrange_all_outputs();
    backend_schedule_all_outputs();
}

void window_manager_handle_output_scale_changed(Output *output, float32 scale) {
    if (output == NULL) return;

    window_manager_handle_output_geometry_changed(output, output->physical_width, output->physical_height, scale);
}

void window_manager_handle_output_resized(Output *output, int width, int height) {
    if (output == NULL) return;

    window_manager_handle_output_geometry_changed(output, width, height, output->scale);
}

void window_manager_handle_output_frame(Output *output) {
    if (output == NULL || !output->enabled) return;

    u64 now_nanoseconds     = platform_get_time_nanoseconds();
    float64 delta_seconds   = 0.0;

    if (output->last_frame_time_nanoseconds > 0 && now_nanoseconds >= output->last_frame_time_nanoseconds) {
        delta_seconds = (float64)(now_nanoseconds - output->last_frame_time_nanoseconds) / 1000000000.0;
    }

    output->last_frame_time_nanoseconds = now_nanoseconds;

    bool animations_active = window_manager_update_visual_state(delta_seconds);

    if (active_backend == NULL || active_backend->begin_output_frame == NULL || active_backend->end_output_frame == NULL) {
        return;
    }

    if (!active_backend->begin_output_frame(output)) {
        return;
    }

    output->needs_repaint = false;

    Wayland_Surface *surface = NULL;

    wl_list_for_each(surface, &wayland_state->surfaces, link) {
        surface->rendered_in_current_frame = false;
    }

    Scene_Command_Buffer command_buffer = { 0 };
    bool rendered_locked_frame          = wayland_session_lock_is_locked();

    scene_build_for_output(output, &command_buffer);
    renderer_render_scene_scaled(&command_buffer, output->width, output->height, output->physical_width, output->physical_height);
    wayland_drm_syncobj_record_rendered_surfaces_sync_file();

    wayland_presentation_queue_rendered_feedbacks(output);

    if (rendered_locked_frame) {
        output->session_lock_frame_rendered = true;
    }

    backend_set_output_content_type(output, wayland_content_type_resolve_for_output(output));
    backend_set_output_allow_tearing(output, wayland_tearing_control_resolve_for_output(output));

    bool frame_ended = active_backend->end_output_frame(output);

    if (!frame_ended) {
        if (rendered_locked_frame && !output->session_lock_frame_presented) {
            output->session_lock_frame_rendered = false;
        }

        wayland_presentation_discard_output_feedbacks(output);
    } else if (!active_backend->defers_presentation_completion) {
        u64 presented_nanoseconds = platform_get_time_nanoseconds();
        u32 refresh_nanoseconds   = (output->refresh_millihertz > 0) ? (u32)(1000000000000ULL / (u64)output->refresh_millihertz) : 0;
        wayland_presentation_finish_output_frame(output, presented_nanoseconds, refresh_nanoseconds, 0, 0);
    }

    wayland_send_frame_callbacks((u32)(now_nanoseconds / 1000000ULL));
    wayland_image_copy_capture_handle_output_frame(output);

    if (animations_active) {
        backend_schedule_all_outputs();
    }
}
