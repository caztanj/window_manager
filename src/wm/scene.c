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
    bool has_tint;
    bool premultiplied;
    u32 buffer_transform;
    Renderer_Texture texture;
} Scene_Command;

ARRAY_OF(Scene_Command, scene_command, Scene_Command)

struct scene_command_buffer {
    Array_Scene_Command commands;
};

struct scene_state {
    u64 last_frame_update_nanoseconds;
    char last_rendered_clock[32];
    Bar_Font_Atlas *bar_font_atlas;
};

#define scene_state (active_window_manager_context->scene_module_state)

void scene_state_initialize(void) {
    scene_state->last_frame_update_nanoseconds = platform_get_time_nanoseconds();
    scene_state->last_rendered_clock[0]        = '\0';
}

void scene_state_shutdown(void) {
}

void scene_push_command(Scene_Command_Buffer *buffer, Scene_Command command) {
    array_scene_command_add(&buffer->commands, command);
}

void bar_emit_to_scene(Output *output, Scene_Command_Buffer *output_buffer);
void wayland_drm_syncobj_wait_for_surface_acquire(Wayland_Surface *surface);
bool wayland_xdg_popup_get_global_geometry(Wayland_Xdg_Popup *popup, Rectangle_Integer *output_geometry);
bool wayland_xdg_popup_is_on_active_workspace(Wayland_Xdg_Popup *popup);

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

    return launcher_update_scroll_animation(delta_seconds);
}

static bool scene_surface_has_content(const Wayland_Surface *surface) {
    return surface != NULL && surface->mapped &&
           (surface->texture.valid || surface->has_single_pixel_color) &&
           surface->width > 0 && surface->height > 0;
}

static void scene_emit_single_surface(Scene_Command_Buffer *buffer, Wayland_Surface *surface, float32 draw_x, float32 draw_y, float32 opacity) {
    wayland_drm_syncobj_wait_for_surface_acquire(surface);
    surface->rendered_in_current_frame = true;

    if (surface->has_single_pixel_color) {
        scene_push_command(buffer, (Scene_Command) {
            .kind          = SCENE_COMMAND_SOLID_RECTANGLE,
            .rectangle     = {
                .x      = draw_x,
                .y      = draw_y,
                .width  = (float32)surface->width,
                .height = (float32)surface->height,
            },
            .color         = surface->single_pixel_color,
            .opacity       = opacity,
            .premultiplied = true,
        });
        return;
    }

    scene_push_command(buffer, (Scene_Command) {
        .kind             = SCENE_COMMAND_SURFACE_TEXTURE,
        .rectangle        = {
            .x      = draw_x,
            .y      = draw_y,
            .width  = (float32)surface->width,
            .height = (float32)surface->height,
        },
        .source_rectangle = surface->source_rectangle,
        .opacity          = opacity,
        .buffer_transform = surface->buffer_transform,
        .texture          = surface->texture,
    });
}

void scene_emit_surface_tree(Scene_Command_Buffer *buffer, Wayland_Surface *surface, float32 origin_x, float32 origin_y, float32 opacity) {
    if (surface == NULL) return;

    Wayland_Subsurface *subsurface = NULL;

    wl_list_for_each(subsurface, &surface->subsurfaces_below, link) {
        float32 child_x = origin_x + (float32)subsurface->position_x;
        float32 child_y = origin_y + (float32)subsurface->position_y;

        scene_emit_surface_tree(buffer, subsurface->surface, child_x, child_y, opacity);
    }

    if (scene_surface_has_content(surface)) {
        float32 draw_x = origin_x + (float32)surface->buffer_offset_x;
        float32 draw_y = origin_y + (float32)surface->buffer_offset_y;

        if (surface->has_window_geometry) {
            draw_x -= (float32)surface->window_geometry.x;
            draw_y -= (float32)surface->window_geometry.y;
        }

        scene_emit_single_surface(buffer, surface, draw_x, draw_y, opacity);
    }

    wl_list_for_each(subsurface, &surface->subsurfaces_above, link) {
        float32 child_x = origin_x + (float32)subsurface->position_x;
        float32 child_y = origin_y + (float32)subsurface->position_y;

        scene_emit_surface_tree(buffer, subsurface->surface, child_x, child_y, opacity);
    }
}

static void scene_emit_window(Scene_Command_Buffer *buffer, Managed_Window *window) {
    if (window == NULL || !window->mapped || window->surface == NULL) return;

    Rectangle_Float outer_rectangle = window->visual_geometry;
    float32 opacity                 = window->visual_opacity;
    float32 border_width            = (window->mode == WINDOW_MODE_FULLSCREEN || window->mode == WINDOW_MODE_MAXIMIZED) ? 0.0f : (float32)settings.border_width;
    bool focused                    = (window->id == window_state->focused_window_id);

    if (window->mode == WINDOW_MODE_FULLSCREEN) {
        scene_push_command(buffer, (Scene_Command) {
            .kind      = SCENE_COMMAND_SOLID_RECTANGLE,
            .rectangle = outer_rectangle,
            .color     = color_rgba_from_hex_u32(0x000000FF),
            .opacity   = 1.0f,
        });
    }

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

    float32 origin_x = content_rectangle.x;
    float32 origin_y = content_rectangle.y;

    if (window->mode == WINDOW_MODE_FULLSCREEN) {
        float32 effective_width  = window->surface->has_window_geometry ? (float32)window->surface->window_geometry.width : (float32)window->surface->width;
        float32 effective_height = window->surface->has_window_geometry ? (float32)window->surface->window_geometry.height : (float32)window->surface->height;

        if (effective_width > 0.0f && effective_width < content_rectangle.width) {
            origin_x += (content_rectangle.width - effective_width) * 0.5f;
        }

        if (effective_height > 0.0f && effective_height < content_rectangle.height) {
            origin_y += (content_rectangle.height - effective_height) * 0.5f;
        }
    }

    scene_push_command(buffer, (Scene_Command) {
        .kind      = SCENE_COMMAND_PUSH_CLIP,
        .rectangle = content_rectangle,
    });

    scene_emit_surface_tree(buffer, window->surface, origin_x, origin_y, opacity);

    scene_push_command(buffer, (Scene_Command) {
        .kind = SCENE_COMMAND_POP_CLIP,
    });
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

void input_get_pointer_position(float32 *output_x, float32 *output_y);
Wayland_Tablet_Tool *input_get_active_cursor_tablet_tool(void);

void scene_emit_cursor(Scene_Command_Buffer *buffer, float32 cursor_x, float32 cursor_y) {
    if (wayland_state->drag_active &&
        wayland_toplevel_drag_get_active_window() == NULL &&
        scene_surface_has_content(wayland_state->drag_icon)) {
        scene_emit_surface_tree(buffer, wayland_state->drag_icon, cursor_x, cursor_y, 0.9f);
    }

    Wayland_Tablet_Tool *tablet_tool = input_get_active_cursor_tablet_tool();

    if (tablet_tool != NULL) {
        Wayland_Surface *tool_cursor_surface = tablet_tool->cursor_surface;

        if (scene_surface_has_content(tool_cursor_surface)) {
            scene_emit_single_surface(buffer,
                                      tool_cursor_surface,
                                      cursor_x - (float32)tablet_tool->cursor_hotspot_x,
                                      cursor_y - (float32)tablet_tool->cursor_hotspot_y,
                                      1.0f);
            return;
        }

        if (tablet_tool->has_cursor_shape) {
            wayland_cursor_shape_emit_to_scene(buffer, tablet_tool->cursor_shape, cursor_x, cursor_y);
            return;
        }

        if (tablet_tool->cursor_hidden) {
            return;
        }

        scene_emit_default_cursor(buffer, cursor_x, cursor_y);
        return;
    }

    Wayland_Surface *cursor_surface = wayland_state->cursor_surface;

    if (scene_surface_has_content(cursor_surface)) {
        scene_emit_single_surface(buffer,
                                  cursor_surface,
                                  cursor_x - (float32)wayland_state->cursor_hotspot_x,
                                  cursor_y - (float32)wayland_state->cursor_hotspot_y,
                                  1.0f);
        return;
    }

    if (wayland_state->has_cursor_shape) {
        wayland_cursor_shape_emit_to_scene(buffer, wayland_state->cursor_shape, cursor_x, cursor_y);
        return;
    }

    scene_emit_default_cursor(buffer, cursor_x, cursor_y);
}

void scene_emit_active_popups(Scene_Command_Buffer *buffer) {
    Wayland_Xdg_Popup *popup = NULL;

    wl_list_for_each(popup, &wayland_state->xdg_popups, link) {
        if (!popup->mapped || popup->xdg_surface == NULL || popup->xdg_surface->surface == NULL) continue;
        if (!wayland_xdg_popup_is_on_active_workspace(popup)) continue;

        Rectangle_Integer global_geometry = { 0 };

        if (!wayland_xdg_popup_get_global_geometry(popup, &global_geometry)) continue;

        scene_emit_surface_tree(buffer, popup->xdg_surface->surface, (float32)global_geometry.x, (float32)global_geometry.y, 1.0f);
    }
}

void scene_build_for_output_with_options(Output *output, Scene_Command_Buffer *output_buffer, bool include_cursor) {
    output_buffer->commands = array_scene_command_new_with_allocator(temporary_allocator);

    if (output == NULL) return;

    if (wayland_session_lock_is_locked()) {
        wayland_session_lock_emit_to_scene(output, output_buffer);

        if (include_cursor && !wayland_state->session_lock_abandoned) {
            float32 cursor_x = 0.0f;
            float32 cursor_y = 0.0f;

            input_get_pointer_position(&cursor_x, &cursor_y);
            scene_emit_cursor(output_buffer, cursor_x, cursor_y);
        }

        return;
    }

    if (lock_screen_is_locked()) {
        lock_screen_emit_to_scene(output, output_buffer);

        if (include_cursor) {
            float32 cursor_x = 0.0f;
            float32 cursor_y = 0.0f;

            input_get_pointer_position(&cursor_x, &cursor_y);
            scene_emit_cursor(output_buffer, cursor_x, cursor_y);
        }

        return;
    }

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

            if (window->mapped && window->workspace_index == active_workspace_index && window->mode == WINDOW_MODE_MAXIMIZED) {
                scene_emit_window(output_buffer, window);
            }
        }

        for (int i = 0; i < window_state->windows.count; i++) {
            Managed_Window *window = window_state->windows.data[i];

            if (window->mapped && window->workspace_index == active_workspace_index && window->mode == WINDOW_MODE_FLOATING) {
                scene_emit_window(output_buffer, window);
            }
        }

        bar_emit_to_scene(output, output_buffer);
    } else {
        for (int i = 0; i < window_state->windows.count; i++) {
            Managed_Window *window = window_state->windows.data[i];

            if (window->mapped && window->workspace_index == active_workspace_index && window->mode == WINDOW_MODE_FULLSCREEN) {
                scene_emit_window(output_buffer, window);
            }
        }
    }

    scene_emit_active_popups(output_buffer);
    xwayland_emit_override_redirect_to_scene(output_buffer);

    if (launcher_is_open()) {
        launcher_emit_to_scene(output, output_buffer);
    }

    if (include_cursor) {
        float32 cursor_x = 0.0f;
        float32 cursor_y = 0.0f;

        input_get_pointer_position(&cursor_x, &cursor_y);
        scene_emit_cursor(output_buffer, cursor_x, cursor_y);
    }
}

void scene_build_for_output(Output *output, Scene_Command_Buffer *output_buffer) {
    scene_build_for_output_with_options(output, output_buffer, true);
}

bool scene_get_window_capture_geometry(Managed_Window *window, float32 *output_origin_x, float32 *output_origin_y, int *output_width, int *output_height) {
    if (window == NULL || !window->mapped || window->surface == NULL) return false;

    int width  = window->surface->has_window_geometry ? window->surface->window_geometry.width : window->surface->width;
    int height = window->surface->has_window_geometry ? window->surface->window_geometry.height : window->surface->height;

    if (width <= 0) width = window->logical_geometry.width;
    if (height <= 0) height = window->logical_geometry.height;

    width  = MAX(1, width);
    height = MAX(1, height);

    float32 border_width            = (window->mode == WINDOW_MODE_FULLSCREEN || window->mode == WINDOW_MODE_MAXIMIZED) ? 0.0f : (float32)settings.border_width;
    Rectangle_Float outer_rectangle = window->has_visual_geometry_initialized ? window->visual_geometry : rectangle_float_from_integer(window->logical_geometry);
    Rectangle_Float content         = rectangle_float_inset(outer_rectangle, border_width);
    float32 origin_x                = content.x;
    float32 origin_y                = content.y;

    if (window->mode == WINDOW_MODE_FULLSCREEN) {
        if ((float32)width < content.width) {
            origin_x += (content.width - (float32)width) * 0.5f;
        }

        if ((float32)height < content.height) {
            origin_y += (content.height - (float32)height) * 0.5f;
        }
    }

    if (output_origin_x != NULL) *output_origin_x = origin_x;
    if (output_origin_y != NULL) *output_origin_y = origin_y;
    if (output_width != NULL) *output_width = width;
    if (output_height != NULL) *output_height = height;

    return true;
}

bool scene_build_for_window(Managed_Window *window, Scene_Command_Buffer *output_buffer, bool include_cursor, int *output_width, int *output_height) {
    output_buffer->commands = array_scene_command_new_with_allocator(temporary_allocator);

    float32 origin_x = 0.0f;
    float32 origin_y = 0.0f;
    int width        = 0;
    int height       = 0;

    if (!scene_get_window_capture_geometry(window, &origin_x, &origin_y, &width, &height)) {
        return false;
    }

    if (output_width != NULL) *output_width = width;
    if (output_height != NULL) *output_height = height;

    if (session_is_locked()) {
        scene_push_command(output_buffer, (Scene_Command) {
            .kind  = SCENE_COMMAND_CLEAR,
            .color = color_rgba_from_hex_u32(0x000000FF),
        });
        return true;
    }

    scene_push_command(output_buffer, (Scene_Command) {
        .kind  = SCENE_COMMAND_CLEAR,
        .color = { 0.0f, 0.0f, 0.0f, 0.0f },
    });

    scene_emit_surface_tree(output_buffer, window->surface, 0.0f, 0.0f, 1.0f);

    if (include_cursor && window->workspace_index == window_state->active_workspace_index) {
        float32 pointer_x = 0.0f;
        float32 pointer_y = 0.0f;

        input_get_pointer_position(&pointer_x, &pointer_y);

        float32 local_x = pointer_x - origin_x;
        float32 local_y = pointer_y - origin_y;

        if (local_x >= -64.0f && local_y >= -64.0f && local_x <= (float32)width + 64.0f && local_y <= (float32)height + 64.0f) {
            scene_emit_cursor(output_buffer, local_x, local_y);
        }
    }

    return true;
}

void scene_get_cursor_capture_info(int *output_width, int *output_height, int *output_hotspot_x, int *output_hotspot_y) {
    Wayland_Surface *cursor_surface = wayland_state->cursor_surface;

    if (scene_surface_has_content(cursor_surface)) {
        if (output_width != NULL) *output_width = MAX(1, cursor_surface->width);
        if (output_height != NULL) *output_height = MAX(1, cursor_surface->height);
        if (output_hotspot_x != NULL) *output_hotspot_x = wayland_state->cursor_hotspot_x;
        if (output_hotspot_y != NULL) *output_hotspot_y = wayland_state->cursor_hotspot_y;
        return;
    }

    if (wayland_state->has_cursor_shape &&
        wayland_cursor_shape_get_capture_info(wayland_state->cursor_shape, output_width, output_height, output_hotspot_x, output_hotspot_y)) {
        return;
    }

    if (output_width != NULL) *output_width = 16;
    if (output_height != NULL) *output_height = 16;
    if (output_hotspot_x != NULL) *output_hotspot_x = 1;
    if (output_hotspot_y != NULL) *output_hotspot_y = 0;
}

void scene_build_for_cursor(Scene_Command_Buffer *output_buffer, int *output_width, int *output_height) {
    output_buffer->commands = array_scene_command_new_with_allocator(temporary_allocator);

    int width     = 16;
    int height    = 16;
    int hotspot_x = 1;
    int hotspot_y = 0;

    scene_get_cursor_capture_info(&width, &height, &hotspot_x, &hotspot_y);

    if (output_width != NULL) *output_width = width;
    if (output_height != NULL) *output_height = height;

    scene_push_command(output_buffer, (Scene_Command) {
        .kind  = SCENE_COMMAND_CLEAR,
        .color = { 0.0f, 0.0f, 0.0f, 0.0f },
    });

    Wayland_Surface *cursor_surface = wayland_state->cursor_surface;

    if (scene_surface_has_content(cursor_surface)) {
        scene_emit_single_surface(output_buffer, cursor_surface, 0.0f, 0.0f, 1.0f);
        return;
    }

    if (wayland_state->has_cursor_shape) {
        wayland_cursor_shape_emit_to_scene(output_buffer, wayland_state->cursor_shape, (float32)hotspot_x, (float32)hotspot_y);
        return;
    }

    scene_emit_default_cursor(output_buffer, (float32)hotspot_x, (float32)hotspot_y);
}
