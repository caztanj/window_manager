typedef enum {
    SCENE_COMMAND_CLEAR = 0,
    SCENE_COMMAND_SOLID_RECTANGLE,
    SCENE_COMMAND_SURFACE_TEXTURE,
    SCENE_COMMAND_PUSH_CLIP,
    SCENE_COMMAND_POP_CLIP,
} Scene_Command_Kind;

typedef struct scene_command {
    Scene_Command_Kind kind;
    Rectangle_Float rectangle;
    Rectangle_Float source_rectangle;
    Color_Rgba color;
    float32 opacity;
    float32 corner_radius;
    Renderer_Texture texture;
} Scene_Command;

ARRAY_OF(Scene_Command, scene_command, Scene_Command)

struct scene_command_buffer {
    Array_Scene_Command commands;
};

struct scene_state {
    u64 last_frame_update_nanoseconds;
};

#define scene_state (active_window_manager_context->scene_module_state)

void scene_state_initialize(void) {
    scene_state->last_frame_update_nanoseconds = platform_get_time_nanoseconds();
}

void scene_state_shutdown(void) {
}

static void scene_push_command(Scene_Command_Buffer *buffer, Scene_Command command) {
    array_scene_command_add(&buffer->commands, command);
}

/*
 * Single frame-update hook for future animations.
 * Currently snaps visual state directly to logical state and returns false
 * so the compositor stays idle between input and client commits.
 */
bool window_manager_update_visual_state(float64 delta_seconds) {
    UNUSED(delta_seconds);

    for (int i = 0; i < window_state->windows.count; i++) {
        Managed_Window *window = window_state->windows.data[i];

        window->visual_geometry                 = rectangle_float_from_integer(window->logical_geometry);
        window->visual_opacity                  = 1.0f;
        window->visual_scale                    = 1.0f;
        window->visual_corner_radius            = 0.0f;
        window->has_visual_geometry_initialized = true;
    }

    for (int i = 0; i < settings.workspace_count; i++) {
        window_state->workspaces[i].visual_offset_x = 0.0f;
    }

    return false;
}

static void scene_emit_surface_tree(Scene_Command_Buffer *buffer, Wayland_Surface *surface, float32 origin_x, float32 origin_y, float32 opacity) {
    if (surface == NULL) return;

    if (surface->mapped && surface->texture.valid && surface->width > 0 && surface->height > 0) {
        float32 draw_x = origin_x;
        float32 draw_y = origin_y;

        if (surface->has_window_geometry) {
            draw_x -= (float32)surface->window_geometry.x;
            draw_y -= (float32)surface->window_geometry.y;
        }

        scene_push_command(buffer, (Scene_Command) {
            .kind             = SCENE_COMMAND_SURFACE_TEXTURE,
            .rectangle        = {
                .x      = draw_x,
                .y      = draw_y,
                .width  = (float32)surface->width,
                .height = (float32)surface->height,
            },
            .source_rectangle = { 0.0f, 0.0f, 1.0f, 1.0f },
            .opacity          = opacity,
            .texture          = surface->texture,
        });
    }

    Wayland_Subsurface *subsurface = NULL;

    wl_list_for_each(subsurface, &surface->subsurfaces, link) {
        float32 child_x = origin_x + (float32)subsurface->position_x;
        float32 child_y = origin_y + (float32)subsurface->position_y;

        scene_emit_surface_tree(buffer, subsurface->surface, child_x, child_y, opacity);
    }
}

static void scene_emit_window(Scene_Command_Buffer *buffer, Managed_Window *window) {
    if (window == NULL || !window->mapped || window->surface == NULL) return;

    Rectangle_Float outer_rectangle = window->visual_geometry;
    float32 opacity                 = window->visual_opacity;
    float32 border_width            = (window->mode == WINDOW_MODE_FULLSCREEN) ? 0.0f : (float32)settings.border_width;
    bool focused                    = (window->id == window_state->focused_window_id);

    if (border_width > 0.0f) {
        Color_Rgba border_color = focused ? settings.focused_border_color : settings.unfocused_border_color;

        scene_push_command(buffer, (Scene_Command) {
            .kind          = SCENE_COMMAND_SOLID_RECTANGLE,
            .rectangle     = outer_rectangle,
            .color         = border_color,
            .opacity       = opacity,
            .corner_radius = window->visual_corner_radius,
        });
    }

    Rectangle_Float content_rectangle = rectangle_float_inset(outer_rectangle, border_width);

    if (content_rectangle.width <= 0.0f || content_rectangle.height <= 0.0f) return;

    scene_push_command(buffer, (Scene_Command) {
        .kind      = SCENE_COMMAND_PUSH_CLIP,
        .rectangle = content_rectangle,
    });

    scene_emit_surface_tree(buffer, window->surface, content_rectangle.x, content_rectangle.y, opacity);

    scene_push_command(buffer, (Scene_Command) {
        .kind = SCENE_COMMAND_POP_CLIP,
    });
}

static void scene_emit_workspace_indicators(Scene_Command_Buffer *buffer) {
    const float32 pip_size = 6.0f;
    const float32 pip_gap  = 5.0f;
    const float32 start_x  = (float32)(settings.outer_gap + 4);
    const float32 start_y  = (float32)(settings.outer_gap + 4);

    for (int i = 0; i < settings.workspace_count; i++) {
        Color_Rgba color = settings.workspace_empty_color;

        if (i == window_state->active_workspace_index) {
            color = settings.workspace_active_color;
        } else if (workspace_has_mapped_windows(i)) {
            color = settings.workspace_occupied_color;
        }

        scene_push_command(buffer, (Scene_Command) {
            .kind          = SCENE_COMMAND_SOLID_RECTANGLE,
            .rectangle     = {
                .x      = start_x + (float32)i * (pip_size + pip_gap),
                .y      = start_y,
                .width  = pip_size,
                .height = pip_size,
            },
            .color         = color,
            .opacity       = 1.0f,
            .corner_radius = 1.0f,
        });
    }
}

static void scene_emit_default_cursor(Scene_Command_Buffer *buffer, float32 cursor_x, float32 cursor_y) {
    Color_Rgba outline = color_rgba_from_hex_u32(0x000000E6);
    Color_Rgba fill    = color_rgba_from_hex_u32(0xFFFFFFFF);

    static const float32 row_widths[] = { 2, 3, 4, 5, 6, 7, 8, 9, 10, 6, 4, 3 };
    int row_count                     = (int)(sizeof(row_widths) / sizeof(row_widths[0]));

    for (int i = 0; i < row_count; i++) {
        float32 width = row_widths[i];

        scene_push_command(buffer, (Scene_Command) {
            .kind      = SCENE_COMMAND_SOLID_RECTANGLE,
            .rectangle = {
                .x      = cursor_x - 1.0f,
                .y      = cursor_y + (float32)i,
                .width  = width + 2.0f,
                .height = 1.5f,
            },
            .color     = outline,
            .opacity   = 1.0f,
        });
    }

    for (int i = 1; i < row_count - 1; i++) {
        float32 width = MAX(1.0f, row_widths[i] - 1.0f);

        scene_push_command(buffer, (Scene_Command) {
            .kind      = SCENE_COMMAND_SOLID_RECTANGLE,
            .rectangle = {
                .x      = cursor_x,
                .y      = cursor_y + (float32)i,
                .width  = width,
                .height = 1.0f,
            },
            .color     = fill,
            .opacity   = 1.0f,
        });
    }
}

void scene_emit_cursor(Scene_Command_Buffer *buffer, float32 cursor_x, float32 cursor_y) {
    Wayland_Surface *cursor_surface = wayland_state->cursor_surface;

    if (cursor_surface != NULL && cursor_surface->mapped && cursor_surface->texture.valid) {
        scene_push_command(buffer, (Scene_Command) {
            .kind             = SCENE_COMMAND_SURFACE_TEXTURE,
            .rectangle        = {
                .x      = cursor_x - (float32)wayland_state->cursor_hotspot_x,
                .y      = cursor_y - (float32)wayland_state->cursor_hotspot_y,
                .width  = (float32)cursor_surface->width,
                .height = (float32)cursor_surface->height,
            },
            .source_rectangle = { 0.0f, 0.0f, 1.0f, 1.0f },
            .opacity          = 1.0f,
            .texture          = cursor_surface->texture,
        });

        return;
    }

    scene_emit_default_cursor(buffer, cursor_x, cursor_y);
}

void scene_emit_active_popups(Scene_Command_Buffer *buffer) {
    Wayland_Xdg_Popup *popup = NULL;

    wl_list_for_each(popup, &wayland_state->xdg_popups, link) {
        if (!popup->mapped || popup->xdg_surface == NULL || popup->xdg_surface->surface == NULL) continue;

        scene_emit_surface_tree(buffer, popup->xdg_surface->surface, (float32)popup->geometry.x, (float32)popup->geometry.y, 1.0f);
    }
}

void input_get_pointer_position(float32 *output_x, float32 *output_y);

void scene_build_for_output(Output *output, Scene_Command_Buffer *output_buffer) {
    output_buffer->commands = array_scene_command_new_with_allocator(temporary_allocator);

    if (output == NULL) return;

    scene_push_command(output_buffer, (Scene_Command) {
        .kind  = SCENE_COMMAND_CLEAR,
        .color = settings.background_color,
    });

    int active_workspace_index = window_state->active_workspace_index;
    bool has_fullscreen_window = false;

    for (int i = 0; i < window_state->windows.count; i++) {
        Managed_Window *window = window_state->windows.data[i];

        if (window->mapped && window->workspace_index == active_workspace_index && window->mode == WINDOW_MODE_FULLSCREEN) {
            has_fullscreen_window = true;
            break;
        }
    }

    if (!has_fullscreen_window) {
        for (int i = 0; i < window_state->windows.count; i++) {
            Managed_Window *window = window_state->windows.data[i];

            if (window->mapped && window->workspace_index == active_workspace_index && window->mode == WINDOW_MODE_TILED) {
                scene_emit_window(output_buffer, window);
            }
        }

        for (int i = 0; i < window_state->windows.count; i++) {
            Managed_Window *window = window_state->windows.data[i];

            if (window->mapped && window->workspace_index == active_workspace_index && window->mode == WINDOW_MODE_FLOATING) {
                scene_emit_window(output_buffer, window);
            }
        }

        scene_emit_workspace_indicators(output_buffer);
    } else {
        for (int i = 0; i < window_state->windows.count; i++) {
            Managed_Window *window = window_state->windows.data[i];

            if (window->mapped && window->workspace_index == active_workspace_index && window->mode == WINDOW_MODE_FULLSCREEN) {
                scene_emit_window(output_buffer, window);
            }
        }
    }

    scene_emit_active_popups(output_buffer);

    float32 cursor_x = 0.0f;
    float32 cursor_y = 0.0f;

    input_get_pointer_position(&cursor_x, &cursor_y);
    scene_emit_cursor(output_buffer, cursor_x, cursor_y);
}
