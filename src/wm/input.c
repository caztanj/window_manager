#include <xkbcommon/xkbcommon-keysyms.h>

typedef enum {
    INTERACTIVE_GRAB_NONE = 0,
    INTERACTIVE_GRAB_MOVE,
    INTERACTIVE_GRAB_RESIZE,
} Interactive_Grab_Mode;

struct input_state {
    float64 pointer_x;
    float64 pointer_y;

    Interactive_Grab_Mode grab_mode;
    u64 grabbed_window_id;
    u32 grab_resize_edges;
    float64 grab_start_pointer_x;
    float64 grab_start_pointer_y;
    Rectangle_Integer grab_start_geometry;
};

#define input_state (active_window_manager_context->input_module_state)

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

bool input_is_window_resizing(const Managed_Window *window) {
    if (window == NULL || input_state == NULL) return false;

    return input_state->grab_mode == INTERACTIVE_GRAB_RESIZE && input_state->grabbed_window_id == window->id;
}

void input_state_initialize(void) {
    input_state->pointer_x = 640.0;
    input_state->pointer_y = 360.0;
    input_state->grab_mode = INTERACTIVE_GRAB_NONE;
}

void input_state_shutdown(void) {
    input_state->grab_mode         = INTERACTIVE_GRAB_NONE;
    input_state->grabbed_window_id = 0;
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
        wayland_xdg_toplevel_send_configure_for_window_forced(resized_window, resized_window->id == window_state->focused_window_id);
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
    wayland_xdg_toplevel_send_configure_for_window_forced(window, window->id == window_state->focused_window_id);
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

void window_manager_handle_key_event(u32 time_milliseconds, u32 evdev_keycode, bool pressed) {
    bool consumed = false;

    wayland_seat_track_key_state(evdev_keycode, pressed);

    if (wayland_state->xkb_state != NULL) {
        xkb_keycode_t xkb_keycode = (xkb_keycode_t)(evdev_keycode + 8);
        xkb_keysym_t keysym       = xkb_state_key_get_one_sym(wayland_state->xkb_state, xkb_keycode);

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

static Wayland_Surface *input_find_surface_in_windows_with_mode(Window_Mode mode, float64 x, float64 y, float64 *output_surface_x, float64 *output_surface_y, Managed_Window **output_window) {
    int workspace_index = window_state->active_workspace_index;
    Output *output      = backend_get_primary_output();

    for (int i = window_state->windows.count - 1; i >= 0; i--) {
        Managed_Window *window = window_state->windows.data[i];

        if (!window->mapped || window->workspace_index != workspace_index || window->mode != mode || window->surface == NULL) continue;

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

    Wayland_Xdg_Popup *popup = NULL;

    wl_list_for_each_reverse(popup, &wayland_state->xdg_popups, link) {
        if (!popup->mapped || popup->xdg_surface == NULL || popup->xdg_surface->surface == NULL) continue;
        if (!wayland_xdg_popup_is_on_active_workspace(popup)) continue;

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

                wayland_xdg_toplevel_send_configure_for_window(window, window->id == window_state->focused_window_id);

                if (window->toplevel != NULL) {
                    wayland_xdg_reconstrain_reactive_popups_for_toplevel(window->toplevel);
                }
            }

            backend_schedule_all_outputs();
            return;
        }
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
    input_state->pointer_x = x;
    input_state->pointer_y = y;

    input_update_pointer_position_internal(time_milliseconds);
}

void window_manager_handle_pointer_motion_relative(u32 time_milliseconds, float64 delta_x, float64 delta_y) {
    input_state->pointer_x += delta_x;
    input_state->pointer_y += delta_y;

    input_update_pointer_position_internal(time_milliseconds);
}

void window_manager_handle_pointer_button(u32 time_milliseconds, u32 button_code, bool pressed) {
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
            wayland_xdg_toplevel_send_configure_for_window_forced(resized_window, resized_window->id == window_state->focused_window_id);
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
    if (lock_screen_is_locked()) return;

    if (launcher_is_open()) {
        launcher_handle_pointer_axis(backend_get_primary_output(), horizontal, delta_value);
        return;
    }

    wayland_seat_send_pointer_axis(time_milliseconds, horizontal, delta_value);
}

void window_manager_handle_pointer_axis_detailed(u32 time_milliseconds, bool horizontal, float64 delta_value, s32 value120, u32 axis_source, bool is_stop) {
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
    if (lock_screen_is_locked() || launcher_is_open()) return;

    float64 surface_x        = 0.0;
    float64 surface_y        = 0.0;
    Wayland_Surface *surface = input_find_surface_at(x, y, &surface_x, &surface_y, NULL);

    if (surface != NULL) {
        wayland_seat_send_touch_motion(time_milliseconds, touch_id, surface_x, surface_y);
    }
}

void window_manager_handle_touch_up(u32 time_milliseconds, s32 touch_id) {
    if (lock_screen_is_locked() || launcher_is_open()) return;

    wayland_seat_send_touch_up(time_milliseconds, touch_id);
}

void window_manager_handle_touch_frame(void) {
    if (lock_screen_is_locked() || launcher_is_open()) return;

    wayland_seat_send_touch_frame();
}

void window_manager_handle_touch_cancel(void) {
    wayland_seat_send_touch_cancel();
}

void window_manager_handle_output_resized(Output *output, int width, int height) {
    if (output == NULL) return;

    int clamped_width  = MAX(1, width);
    int clamped_height = MAX(1, height);

    if (output->width == clamped_width && output->height == clamped_height) return;

    output->width  = clamped_width;
    output->height = clamped_height;

    input_clamp_pointer_to_output();
    wayland_output_notify_mode_changed(output);
    layout_arrange_all_outputs();
    backend_schedule_all_outputs();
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
    scene_build_for_output(output, &command_buffer);
    renderer_render_scene(&command_buffer, output->width, output->height);

    wayland_presentation_queue_rendered_feedbacks(output);

    bool frame_ended = active_backend->end_output_frame(output);

    if (!frame_ended) {
        wayland_presentation_discard_output_feedbacks(output);
    } else if (!active_backend->defers_presentation_completion) {
        u64 presented_nanoseconds = platform_get_time_nanoseconds();
        u32 refresh_nanoseconds   = (output->refresh_millihertz > 0) ? (u32)(1000000000000ULL / (u64)output->refresh_millihertz) : 0;
        wayland_presentation_finish_output_frame(output, presented_nanoseconds, refresh_nanoseconds, 0, 0);
    }

    wayland_send_frame_callbacks((u32)(now_nanoseconds / 1000000ULL));

    if (animations_active) {
        backend_schedule_all_outputs();
    }
}
