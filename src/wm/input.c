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
    float64 grab_start_pointer_x;
    float64 grab_start_pointer_y;
    Rectangle_Integer grab_start_geometry;
};

#define input_state (active_window_manager_context->input_module_state)

void wayland_seat_send_key(u32 time_milliseconds, u32 evdev_keycode, bool pressed);
void wayland_seat_send_modifiers(void);
void wayland_seat_send_pointer_motion(Wayland_Surface *surface, u32 time_milliseconds, float64 surface_x, float64 surface_y);
void wayland_seat_send_pointer_button(u32 time_milliseconds, u32 button_code, bool pressed);
void wayland_seat_send_pointer_axis(u32 time_milliseconds, bool horizontal, float64 delta_value);
void wayland_seat_update_pointer_focus(Wayland_Surface *surface, float64 surface_x, float64 surface_y);
void wayland_xdg_dismiss_popups(void);
void wayland_send_frame_callbacks(u32 time_milliseconds);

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

void input_begin_interactive_move(Managed_Window *window) {
    if (window == NULL || window->mode == WINDOW_MODE_FULLSCREEN) return;

    if (window->mode == WINDOW_MODE_TILED) {
        window_toggle_floating(window);
    }

    input_state->grab_mode           = INTERACTIVE_GRAB_MOVE;
    input_state->grabbed_window_id   = window->id;
    input_state->grab_start_pointer_x = input_state->pointer_x;
    input_state->grab_start_pointer_y = input_state->pointer_y;
    input_state->grab_start_geometry = window->logical_geometry;
}

void input_begin_interactive_resize(Managed_Window *window) {
    if (window == NULL || window->mode == WINDOW_MODE_FULLSCREEN) return;

    if (window->mode == WINDOW_MODE_TILED) {
        window_toggle_floating(window);
    }

    input_state->grab_mode            = INTERACTIVE_GRAB_RESIZE;
    input_state->grabbed_window_id    = window->id;
    input_state->grab_start_pointer_x = input_state->pointer_x;
    input_state->grab_start_pointer_y = input_state->pointer_y;
    input_state->grab_start_geometry  = window->logical_geometry;
}

static bool input_is_compositor_modifier_active(void) {
    if (wayland_state->xkb_state == NULL) return false;

    const char *modifier_name = settings.use_alt_modifier ? XKB_MOD_NAME_ALT : XKB_MOD_NAME_LOGO;
    return xkb_state_mod_name_is_active(wayland_state->xkb_state, modifier_name, XKB_STATE_MODS_EFFECTIVE) > 0;
}

static bool input_is_shift_active(void) {
    if (wayland_state->xkb_state == NULL) return false;

    return xkb_state_mod_name_is_active(wayland_state->xkb_state, XKB_MOD_NAME_SHIFT, XKB_STATE_MODS_EFFECTIVE) > 0;
}

static bool input_is_ctrl_active(void) {
    if (wayland_state->xkb_state == NULL) return false;

    return xkb_state_mod_name_is_active(wayland_state->xkb_state, XKB_MOD_NAME_CTRL, XKB_STATE_MODS_EFFECTIVE) > 0;
}

static bool input_is_alt_active(void) {
    if (wayland_state->xkb_state == NULL) return false;

    return xkb_state_mod_name_is_active(wayland_state->xkb_state, XKB_MOD_NAME_ALT, XKB_STATE_MODS_EFFECTIVE) > 0;
}

static int workspace_index_from_evdev_number_key(u32 evdev_keycode) {
    switch (evdev_keycode) {
        case KEY_1: return 0;
        case KEY_2: return 1;
        case KEY_3: return 2;
        case KEY_4: return 3;
        case KEY_5: return 4;
        case KEY_6: return 5;
        case KEY_7: return 6;
        case KEY_8: return 7;
        case KEY_9: return 8;
        case KEY_0: return 9;
        default:    return -1;
    }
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

static bool input_handle_compositor_keybinding(u32 evdev_keycode, xkb_keysym_t keysym) {
    int virtual_terminal = virtual_terminal_from_keysym(keysym);

    if (virtual_terminal > 0 && active_backend != NULL && active_backend->switch_virtual_terminal != NULL) {
        active_backend->switch_virtual_terminal(virtual_terminal);
        return true;
    }

    if (!input_is_compositor_modifier_active()) {
        return false;
    }

    bool shift_active = input_is_shift_active();

    if (evdev_keycode == KEY_ENTER) {
        if (shift_active) {
            window_promote_focused_to_master();
        } else {
            platform_spawn_client_process(settings.terminal_command, wayland_state->socket_name);
        }

        return true;
    }

    if (evdev_keycode == KEY_Q && !shift_active) {
        window_close_focused();
        return true;
    }

    if (evdev_keycode == KEY_E && shift_active) {
        quit = true;
        return true;
    }

    if (evdev_keycode == KEY_J || evdev_keycode == KEY_DOWN) {
        if (shift_active) {
            window_swap_tiled_in_workspace(1);
        } else {
            window_cycle_focus(1);
        }

        return true;
    }

    if (evdev_keycode == KEY_K || evdev_keycode == KEY_UP) {
        if (shift_active) {
            window_swap_tiled_in_workspace(-1);
        } else {
            window_cycle_focus(-1);
        }

        return true;
    }

    if (evdev_keycode == KEY_H) {
        window_adjust_master_ratio(-0.05f);
        return true;
    }

    if (evdev_keycode == KEY_L) {
        window_adjust_master_ratio(0.05f);
        return true;
    }

    if (evdev_keycode == KEY_SPACE) {
        window_toggle_floating(window_get_focused());
        return true;
    }

    if (evdev_keycode == KEY_F) {
        window_toggle_fullscreen(window_get_focused());
        return true;
    }

    int workspace_index = workspace_index_from_evdev_number_key(evdev_keycode);

    if (workspace_index >= 0 && workspace_index < settings.workspace_count) {
        if (shift_active) {
            window_move_focused_to_workspace(workspace_index);
        } else {
            window_switch_workspace(workspace_index);
        }

        return true;
    }

    return false;
}

void window_manager_handle_key_event(u32 time_milliseconds, u32 evdev_keycode, bool pressed) {
    bool consumed = false;

    if (wayland_state->xkb_state != NULL) {
        xkb_keycode_t xkb_keycode = (xkb_keycode_t)(evdev_keycode + 8);
        xkb_keysym_t keysym       = xkb_state_key_get_one_sym(wayland_state->xkb_state, xkb_keycode);

        if (pressed) {
            consumed = input_handle_compositor_keybinding(evdev_keycode, keysym);
        }

        xkb_state_update_key(wayland_state->xkb_state, xkb_keycode, pressed ? XKB_KEY_DOWN : XKB_KEY_UP);
    }

    if (consumed) {
        wayland_seat_send_modifiers();
        return;
    }

    wayland_seat_send_key(time_milliseconds, evdev_keycode, pressed);
    wayland_seat_send_modifiers();
}

static Wayland_Surface *input_find_surface_at(float64 x, float64 y, float64 *output_surface_x, float64 *output_surface_y, Managed_Window **output_window) {
    if (output_window != NULL) *output_window = NULL;

    Wayland_Xdg_Popup *popup = NULL;

    wl_list_for_each_reverse(popup, &wayland_state->xdg_popups, link) {
        if (!popup->mapped || popup->xdg_surface == NULL || popup->xdg_surface->surface == NULL) continue;

        if (rectangle_integer_contains_point(popup->geometry, (int)x, (int)y)) {
            if (output_surface_x != NULL) *output_surface_x = x - (float64)popup->geometry.x;
            if (output_surface_y != NULL) *output_surface_y = y - (float64)popup->geometry.y;
            return popup->xdg_surface->surface;
        }
    }

    Managed_Window *window = window_hit_test((int)x, (int)y);

    if (window == NULL || window->surface == NULL) {
        if (output_surface_x != NULL) *output_surface_x = x;
        if (output_surface_y != NULL) *output_surface_y = y;
        return NULL;
    }

    Output *output = backend_get_primary_output();

    if (output != NULL && window->mode != WINDOW_MODE_FULLSCREEN && (int)y < layout_get_effective_bar_height(output)) {
        if (output_surface_x != NULL) *output_surface_x = x;
        if (output_surface_y != NULL) *output_surface_y = y;
        return NULL;
    }

    int border_width = (window->mode == WINDOW_MODE_FULLSCREEN) ? 0 : settings.border_width;
    Rectangle_Integer content = rectangle_integer_inset(window->logical_geometry, border_width);

    if (output_window != NULL) *output_window = window;
    if (output_surface_x != NULL) *output_surface_x = x - (float64)content.x;
    if (output_surface_y != NULL) *output_surface_y = y - (float64)content.y;

    return window->surface;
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
            } else if (input_state->grab_mode == INTERACTIVE_GRAB_RESIZE) {
                window->saved_floating_geometry.width  = MAX(120, input_state->grab_start_geometry.width + delta_x);
                window->saved_floating_geometry.height = MAX(80, input_state->grab_start_geometry.height + delta_y);
                window->logical_geometry               = window->saved_floating_geometry;
                wayland_xdg_toplevel_send_configure_for_window(window, window->id == window_state->focused_window_id);
            }

            backend_schedule_all_outputs();
            return;
        }
    }

    float64 surface_x      = 0.0;
    float64 surface_y      = 0.0;
    Managed_Window *window = NULL;
    Wayland_Surface *surface = input_find_surface_at(input_state->pointer_x, input_state->pointer_y, &surface_x, &surface_y, &window);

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
    if (!pressed && input_state->grab_mode != INTERACTIVE_GRAB_NONE) {
        input_state->grab_mode         = INTERACTIVE_GRAB_NONE;
        input_state->grabbed_window_id = 0;

        Output *output = backend_get_primary_output();

        if (output != NULL) {
            layout_arrange_workspace(output, window_state->active_workspace_index);
        }

        backend_schedule_all_outputs();
        return;
    }

    if (pressed && button_code == BTN_LEFT && !bar_active_workspace_has_fullscreen()) {
        Output *output        = backend_get_primary_output();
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
    wayland_seat_send_pointer_axis(time_milliseconds, horizontal, delta_value);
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

    Scene_Command_Buffer command_buffer = { 0 };
    scene_build_for_output(output, &command_buffer);
    renderer_render_scene(&command_buffer, output->width, output->height);

    active_backend->end_output_frame(output);

    wayland_send_frame_callbacks((u32)(now_nanoseconds / 1000000ULL));

    if (animations_active) {
        backend_schedule_all_outputs();
    }
}
