#if defined(WINDOW_MANAGER_ENABLE_FREETYPE)
#include <ctype.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include <fontconfig/fontconfig.h>
#endif

#define BAR_ASCII_FIRST 32
#define BAR_ASCII_LAST  126

typedef struct bar_glyph_metrics {
    bool valid;
    int width;
    int height;
    int bearing_x;
    int bearing_y;
    int advance_x;
    Rectangle_Float uv_rectangle;
} Bar_Glyph_Metrics;

struct bar_font_atlas {
    bool initialized;
    bool loaded_truetype;
    int pixel_size;
    int cap_height;
    int ascender;
    int line_height;
    char resolved_path[512];
    Renderer_Texture texture;
    Bar_Glyph_Metrics glyphs[128];
};

typedef struct bar_glyph_pattern {
    char character;
    u8 rows[7];
} Bar_Glyph_Pattern;

static const Bar_Glyph_Pattern bar_bitmap_glyphs[] = {
    { '0', { 0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E } },
    { '1', { 0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E } },
    { '2', { 0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F } },
    { '3', { 0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E } },
    { '4', { 0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02 } },
    { '5', { 0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E } },
    { '6', { 0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E } },
    { '7', { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08 } },
    { '8', { 0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E } },
    { '9', { 0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C } },
    { ':', { 0x00, 0x04, 0x04, 0x00, 0x04, 0x04, 0x00 } },
    { '-', { 0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00 } },
    { ' ', { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 } },
};

static const int bar_bitmap_glyph_count = (int)(sizeof(bar_bitmap_glyphs) / sizeof(bar_bitmap_glyphs[0]));

#define BAR_BITMAP_GLYPH_WIDTH  5
#define BAR_BITMAP_GLYPH_HEIGHT 7
#define BAR_BITMAP_GLYPH_GAP    1

#if defined(WINDOW_MANAGER_ENABLE_FREETYPE)
static bool bar_string_contains_case_insensitive(const char *haystack, const char *needle) {
    if (haystack == NULL || needle == NULL || needle[0] == '\0') return false;

    size_t needle_length = strlen(needle);

    for (const char *cursor = haystack; *cursor != '\0'; cursor++) {
        size_t index = 0;

        while (index < needle_length && cursor[index] != '\0' &&
               tolower((unsigned char)cursor[index]) == tolower((unsigned char)needle[index])) {
            index += 1;
        }

        if (index == needle_length) return true;
    }

    return false;
}

static bool bar_resolve_font_file_path(char *output_path, int output_capacity) {
    if (output_path == NULL || output_capacity <= 0) return false;

    output_path[0] = '\0';

    if (settings.bar_font_path[0] != '\0' && access(settings.bar_font_path, R_OK) == 0) {
        int length = snprintf(output_path, (size_t)output_capacity, "%s", settings.bar_font_path);
        return length > 0 && length < output_capacity;
    }

    FcConfig *config = FcInitLoadConfigAndFonts();

    if (config == NULL) return false;

    const char *requested_family = (settings.bar_font[0] != '\0') ? settings.bar_font : "Fira Code";
    char pattern_string[256];

    snprintf(pattern_string, sizeof(pattern_string), "%s,monospace:style=Medium", requested_family);

    FcPattern *pattern = FcNameParse((const FcChar8 *)pattern_string);

    if (pattern == NULL) {
        FcConfigDestroy(config);
        return false;
    }

    FcConfigSubstitute(config, pattern, FcMatchPattern);
    FcDefaultSubstitute(pattern);

    FcResult match_result = FcResultMatch;
    FcPattern *matched    = FcFontMatch(config, pattern, &match_result);
    bool found            = false;

    if (matched != NULL) {
        FcChar8 *file_path   = NULL;
        FcChar8 *family_name = NULL;

        if (FcPatternGetString(matched, FC_FILE, 0, &file_path) == FcResultMatch && file_path != NULL) {
            int length = snprintf(output_path, (size_t)output_capacity, "%s", (const char *)file_path);
            found      = (length > 0 && length < output_capacity);
        }

        if (found && FcPatternGetString(matched, FC_FAMILY, 0, &family_name) == FcResultMatch && family_name != NULL) {
            if (!bar_string_contains_case_insensitive((const char *)family_name, requested_family)) {
                static bool logged_fallback_warning = false;

                if (!logged_fallback_warning) {
                    fprintf(stderr, "Note: bar font '%s' is not installed; falling back to '%s' (%s)\n",
                            requested_family, (const char *)family_name, output_path);
                    logged_fallback_warning = true;
                }
            }
        }

        FcPatternDestroy(matched);
    }

    FcPatternDestroy(pattern);
    FcConfigDestroy(config);

    return found;
}

static bool bar_font_atlas_load_truetype_with_size(Bar_Font_Atlas *atlas, int requested_pixel_size) {
    char font_path[512];

    if (!bar_resolve_font_file_path(font_path, (int)sizeof(font_path))) {
        return false;
    }

    FT_Library library = NULL;

    if (FT_Init_FreeType(&library) != 0) {
        return false;
    }

    FT_Face face = NULL;

    if (FT_New_Face(library, font_path, 0, &face) != 0) {
        FT_Done_FreeType(library);
        return false;
    }

    int target_pixel_size = clamp_integer(requested_pixel_size, 8, 96);

    if (FT_Set_Pixel_Sizes(face, 0, (FT_UInt)target_pixel_size) != 0) {
        FT_Done_Face(face);
        FT_Done_FreeType(library);
        return false;
    }

    const int atlas_width   = 512;
    const int glyph_padding = 2;

    int layout_x    = glyph_padding;
    int layout_y    = glyph_padding;
    int row_height  = 0;

    for (int codepoint = BAR_ASCII_FIRST; codepoint <= BAR_ASCII_LAST; codepoint++) {
        if (FT_Load_Char(face, (FT_ULong)codepoint, FT_LOAD_RENDER) != 0) continue;

        FT_Bitmap *bitmap = &face->glyph->bitmap;
        int glyph_width   = (int)bitmap->width;
        int glyph_height  = (int)bitmap->rows;

        if (layout_x + glyph_width + glyph_padding > atlas_width) {
            layout_x   = glyph_padding;
            layout_y  += row_height + glyph_padding;
            row_height = 0;
        }

        layout_x += glyph_width + glyph_padding;

        if (glyph_height > row_height) {
            row_height = glyph_height;
        }
    }

    int atlas_height = MAX(16, layout_y + row_height + glyph_padding);
    s64 buffer_bytes = (s64)atlas_width * (s64)atlas_height * 4;
    u8 *atlas_pixels = memory_allocate(default_allocator, buffer_bytes);

    layout_x   = glyph_padding;
    layout_y   = glyph_padding;
    row_height = 0;

    for (int codepoint = BAR_ASCII_FIRST; codepoint <= BAR_ASCII_LAST; codepoint++) {
        if (FT_Load_Char(face, (FT_ULong)codepoint, FT_LOAD_RENDER) != 0) continue;

        FT_GlyphSlot slot = face->glyph;
        FT_Bitmap *bitmap = &slot->bitmap;
        int glyph_width   = (int)bitmap->width;
        int glyph_height  = (int)bitmap->rows;

        if (layout_x + glyph_width + glyph_padding > atlas_width) {
            layout_x   = glyph_padding;
            layout_y  += row_height + glyph_padding;
            row_height = 0;
        }

        if (glyph_width > 0 && glyph_height > 0 && bitmap->buffer != NULL) {
            for (int y = 0; y < glyph_height; y++) {
                int destination_y = layout_y + y;

                for (int x = 0; x < glyph_width; x++) {
                    int destination_x = layout_x + x;
                    u8 alpha          = 0;

                    if (bitmap->pixel_mode == FT_PIXEL_MODE_GRAY) {
                        alpha = bitmap->buffer[y * bitmap->pitch + x];
                    } else if (bitmap->pixel_mode == FT_PIXEL_MODE_MONO) {
                        u8 byte = bitmap->buffer[y * bitmap->pitch + (x >> 3)];
                        alpha   = (byte & (0x80 >> (x & 7))) ? 255 : 0;
                    }

                    size_t pixel_offset = ((size_t)destination_y * (size_t)atlas_width + (size_t)destination_x) * 4;
                    atlas_pixels[pixel_offset + 0] = alpha;
                    atlas_pixels[pixel_offset + 1] = alpha;
                    atlas_pixels[pixel_offset + 2] = alpha;
                    atlas_pixels[pixel_offset + 3] = alpha;
                }
            }
        }

        Bar_Glyph_Metrics *metrics = &atlas->glyphs[codepoint];
        metrics->valid             = true;
        metrics->width             = glyph_width;
        metrics->height            = glyph_height;
        metrics->bearing_x         = slot->bitmap_left;
        metrics->bearing_y         = slot->bitmap_top;
        metrics->advance_x         = (int)(slot->advance.x >> 6);
        metrics->uv_rectangle      = (Rectangle_Float) {
            .x      = (float32)layout_x / (float32)atlas_width,
            .y      = (float32)layout_y / (float32)atlas_height,
            .width  = (float32)glyph_width / (float32)atlas_width,
            .height = (float32)glyph_height / (float32)atlas_height,
        };

        layout_x += glyph_width + glyph_padding;

        if (glyph_height > row_height) {
            row_height = glyph_height;
        }
    }

    bool uploaded = renderer_upload_shm_texture(&atlas->texture, atlas_pixels, atlas_width, atlas_height, atlas_width * 4, WL_SHM_FORMAT_ABGR8888);
    memory_free(default_allocator, atlas_pixels);

    atlas->pixel_size  = target_pixel_size;
    atlas->ascender    = (int)(face->size->metrics.ascender >> 6);
    atlas->line_height = (int)(face->size->metrics.height >> 6);
    atlas->cap_height  = atlas->glyphs['0'].valid ? atlas->glyphs['0'].bearing_y : atlas->ascender;
    snprintf(atlas->resolved_path, sizeof(atlas->resolved_path), "%s", font_path);

    FT_Done_Face(face);
    FT_Done_FreeType(library);

    atlas->loaded_truetype = uploaded;
    return uploaded;
}
#endif

static bool bar_font_atlas_load_with_size(Bar_Font_Atlas *atlas, int pixel_size) {
    if (atlas == NULL || atlas->initialized || active_renderer == NULL) return false;

    atlas->initialized = true;

#if defined(WINDOW_MANAGER_ENABLE_FREETYPE)
    return bar_font_atlas_load_truetype_with_size(atlas, pixel_size);
#else
    UNUSED(pixel_size);
    return false;
#endif
}

static void bar_font_atlas_destroy(Bar_Font_Atlas *atlas) {
    if (atlas == NULL) return;

    if (atlas->texture.valid) {
        renderer_destroy_texture(&atlas->texture);
    }

    memory_free(default_allocator, atlas);
}

Bar_Font_Atlas *bar_font_atlas_ensure_loaded(void) {
    if (scene_state->bar_font_atlas == NULL) {
        scene_state->bar_font_atlas = memory_allocate(default_allocator, sizeof(Bar_Font_Atlas));
    }

    Bar_Font_Atlas *atlas = scene_state->bar_font_atlas;

    if (!atlas->initialized && active_renderer != NULL) {
        bar_font_atlas_load_with_size(atlas, settings.bar_font_size);
    }

    return atlas;
}

void bar_shutdown(void) {
    if (scene_state->bar_font_atlas != NULL) {
        bar_font_atlas_destroy(scene_state->bar_font_atlas);
        scene_state->bar_font_atlas = NULL;
    }

#if defined(WINDOW_MANAGER_ENABLE_FREETYPE)
    FcFini();
#endif
}

static const Bar_Glyph_Pattern *bar_find_bitmap_glyph_pattern(char character) {
    for (int i = 0; i < bar_bitmap_glyph_count; i++) {
        if (bar_bitmap_glyphs[i].character == character) {
            return &bar_bitmap_glyphs[i];
        }
    }

    return NULL;
}

static float32 bar_get_bitmap_text_scale(int bar_height) {
    return (bar_height >= 22) ? 2.0f : 1.0f;
}

float32 bar_measure_text_width(const Bar_Font_Atlas *atlas, const char *text, float32 bitmap_scale) {
    if (text == NULL || text[0] == '\0') return 0.0f;

    if (atlas != NULL && atlas->loaded_truetype && atlas->texture.valid) {
        int total_width = 0;

        for (int i = 0; text[i] != '\0'; i++) {
            unsigned char character = (unsigned char)text[i];

            if (character < 128 && atlas->glyphs[character].valid) {
                total_width += atlas->glyphs[character].advance_x;
            }
        }

        return (float32)total_width;
    }

    int character_count = (int)strlen(text);
    int pixel_columns   = character_count * BAR_BITMAP_GLYPH_WIDTH + (character_count - 1) * BAR_BITMAP_GLYPH_GAP;

    return (float32)pixel_columns * bitmap_scale;
}

static void bar_emit_bitmap_glyph(Scene_Command_Buffer *output_buffer, char character, float32 origin_x, float32 origin_y, float32 scale, Color_Rgba color) {
    const Bar_Glyph_Pattern *pattern = bar_find_bitmap_glyph_pattern(character);

    if (pattern == NULL) return;

    for (int row = 0; row < BAR_BITMAP_GLYPH_HEIGHT; row++) {
        u8 row_bits = pattern->rows[row];
        int column  = 0;

        while (column < BAR_BITMAP_GLYPH_WIDTH) {
            while (column < BAR_BITMAP_GLYPH_WIDTH && !(row_bits & (1U << (BAR_BITMAP_GLYPH_WIDTH - 1 - column)))) {
                column += 1;
            }

            if (column >= BAR_BITMAP_GLYPH_WIDTH) break;

            int run_start = column;

            while (column < BAR_BITMAP_GLYPH_WIDTH && (row_bits & (1U << (BAR_BITMAP_GLYPH_WIDTH - 1 - column)))) {
                column += 1;
            }

            int run_length = column - run_start;

            scene_push_command(output_buffer, (Scene_Command) {
                .kind      = SCENE_COMMAND_SOLID_RECTANGLE,
                .rectangle = {
                    .x      = origin_x + (float32)run_start * scale,
                    .y      = origin_y + (float32)row * scale,
                    .width  = (float32)run_length * scale,
                    .height = scale,
                },
                .color   = color,
                .opacity = 1.0f,
            });
        }
    }
}

void bar_emit_text_at_baseline(Scene_Command_Buffer *output_buffer, const Bar_Font_Atlas *atlas, const char *text, float32 origin_x, int baseline_y, float32 bitmap_scale, Color_Rgba color) {
    if (text == NULL || text[0] == '\0') return;

    if (atlas != NULL && atlas->loaded_truetype && atlas->texture.valid) {
        int cursor_x = (int)(origin_x + 0.5f);

        for (int i = 0; text[i] != '\0'; i++) {
            unsigned char character = (unsigned char)text[i];

            if (character >= 128 || !atlas->glyphs[character].valid) continue;

            const Bar_Glyph_Metrics *metrics = &atlas->glyphs[character];

            if (metrics->width > 0 && metrics->height > 0) {
                scene_push_command(output_buffer, (Scene_Command) {
                    .kind             = SCENE_COMMAND_SURFACE_TEXTURE,
                    .rectangle        = {
                        .x      = (float32)(cursor_x + metrics->bearing_x),
                        .y      = (float32)(baseline_y - metrics->bearing_y),
                        .width  = (float32)metrics->width,
                        .height = (float32)metrics->height,
                    },
                    .source_rectangle = metrics->uv_rectangle,
                    .color            = color,
                    .opacity          = 1.0f,
                    .has_tint         = true,
                    .texture          = atlas->texture,
                });
            }

            cursor_x += metrics->advance_x;
        }

        return;
    }

    float32 text_height = (float32)BAR_BITMAP_GLYPH_HEIGHT * bitmap_scale;
    float32 text_y      = (float32)baseline_y - text_height;
    float32 cursor_x    = origin_x;
    float32 advance     = (float32)(BAR_BITMAP_GLYPH_WIDTH + BAR_BITMAP_GLYPH_GAP) * bitmap_scale;

    for (int i = 0; text[i] != '\0'; i++) {
        bar_emit_bitmap_glyph(output_buffer, text[i], cursor_x, text_y, bitmap_scale, color);
        cursor_x += advance;
    }
}

static void bar_emit_text(Scene_Command_Buffer *output_buffer, const Bar_Font_Atlas *atlas, const char *text, float32 origin_x, int bar_height, float32 bitmap_scale, Color_Rgba color) {
    if (text == NULL || text[0] == '\0') return;

    int baseline_y = (atlas != NULL && atlas->loaded_truetype && atlas->texture.valid)
        ? ((bar_height + atlas->cap_height) / 2)
        : ((bar_height + (int)((float32)BAR_BITMAP_GLYPH_HEIGHT * bitmap_scale)) / 2);

    bar_emit_text_at_baseline(output_buffer, atlas, text, origin_x, baseline_y, bitmap_scale, color);
}

static Rectangle_Integer bar_get_launcher_button_rectangle(int bar_height) {
    const int left_padding = 8;
    const int button_width = 26;
    int button_height      = clamp_integer(bar_height - 6, 12, bar_height);
    int button_y           = (bar_height - button_height) / 2;

    return (Rectangle_Integer) {
        .x      = left_padding,
        .y      = button_y,
        .width  = button_width,
        .height = button_height,
    };
}

static Rectangle_Integer bar_get_workspace_slot_rectangle(int workspace_index, int bar_height) {
    Rectangle_Integer launcher_button = bar_get_launcher_button_rectangle(bar_height);
    const int left_padding            = launcher_button.x + launcher_button.width + 10;
    const int slot_width              = 26;
    const int slot_gap                = 4;
    int slot_height                   = clamp_integer(bar_height - 6, 12, bar_height);
    int slot_y                        = (bar_height - slot_height) / 2;

    return (Rectangle_Integer) {
        .x      = left_padding + workspace_index * (slot_width + slot_gap),
        .y      = slot_y,
        .width  = slot_width,
        .height = slot_height,
    };
}

bool bar_hit_test_launcher_button(const Output *output, int x, int y) {
    int bar_height = layout_get_effective_bar_height(output);

    if (bar_height <= 0 || y < 0 || y >= bar_height) {
        return false;
    }

    return rectangle_integer_contains_point(bar_get_launcher_button_rectangle(bar_height), x, y);
}

int bar_hit_test_workspace(const Output *output, int x, int y) {
    int bar_height = layout_get_effective_bar_height(output);

    if (bar_height <= 0 || y < 0 || y >= bar_height) {
        return -1;
    }

    for (int i = 0; i < settings.workspace_count; i++) {
        Rectangle_Integer slot = bar_get_workspace_slot_rectangle(i, bar_height);

        if (rectangle_integer_contains_point(slot, x, y)) {
            return i;
        }
    }

    return -1;
}

static bool bar_active_workspace_has_fullscreen(void) {
    int active_workspace_index = window_state->active_workspace_index;

    for (int i = 0; i < window_state->windows.count; i++) {
        Managed_Window *window = window_state->windows.data[i];

        if (window->mapped && window->workspace_index == active_workspace_index && window->mode == WINDOW_MODE_FULLSCREEN) {
            return true;
        }
    }

    return false;
}

void bar_emit_to_scene(Output *output, Scene_Command_Buffer *output_buffer) {
    int bar_height = layout_get_effective_bar_height(output);

    if (bar_height <= 0) return;

    Bar_Font_Atlas *atlas = bar_font_atlas_ensure_loaded();
    float32 bitmap_scale  = bar_get_bitmap_text_scale(bar_height);

    scene_push_command(output_buffer, (Scene_Command) {
        .kind      = SCENE_COMMAND_SOLID_RECTANGLE,
        .rectangle = {
            .x      = 0.0f,
            .y      = 0.0f,
            .width  = (float32)output->width,
            .height = (float32)bar_height,
        },
        .color   = settings.bar_background_color,
        .opacity = 1.0f,
    });

    scene_push_command(output_buffer, (Scene_Command) {
        .kind      = SCENE_COMMAND_SOLID_RECTANGLE,
        .rectangle = {
            .x      = 0.0f,
            .y      = (float32)(bar_height - 1),
            .width  = (float32)output->width,
            .height = 1.0f,
        },
        .color   = settings.bar_border_color,
        .opacity = 1.0f,
    });

    /* Application launcher button (3x3 squares icon). */
    Rectangle_Integer launcher_button = bar_get_launcher_button_rectangle(bar_height);
    bool launcher_open                = launcher_is_open();
    Color_Rgba launcher_background    = launcher_open ? settings.workspace_active_color : color_rgba_from_hex_u32(0x2A303EFF);
    Color_Rgba launcher_icon_color    = launcher_open ? settings.bar_active_text_color : settings.bar_text_color;

    scene_push_command(output_buffer, (Scene_Command) {
        .kind          = SCENE_COMMAND_SOLID_RECTANGLE,
        .rectangle     = rectangle_float_from_integer(launcher_button),
        .color         = launcher_background,
        .opacity       = 1.0f,
        .corner_radius = 5.0f,
    });

    const float32 square_size = 3.0f;
    const float32 square_gap  = 2.0f;
    const float32 grid_span   = square_size * 3.0f + square_gap * 2.0f;
    float32 icon_origin_x     = (float32)launcher_button.x + ((float32)launcher_button.width - grid_span) * 0.5f;
    float32 icon_origin_y     = (float32)launcher_button.y + ((float32)launcher_button.height - grid_span) * 0.5f;

    for (int row = 0; row < 3; row++) {
        for (int column = 0; column < 3; column++) {
            scene_push_command(output_buffer, (Scene_Command) {
                .kind      = SCENE_COMMAND_SOLID_RECTANGLE,
                .rectangle = {
                    .x      = icon_origin_x + (float32)column * (square_size + square_gap),
                    .y      = icon_origin_y + (float32)row * (square_size + square_gap),
                    .width  = square_size,
                    .height = square_size,
                },
                .color     = launcher_icon_color,
                .opacity   = 1.0f,
            });
        }
    }

    scene_push_command(output_buffer, (Scene_Command) {
        .kind      = SCENE_COMMAND_SOLID_RECTANGLE,
        .rectangle = {
            .x      = (float32)(launcher_button.x + launcher_button.width + 5),
            .y      = (float32)(launcher_button.y + 2),
            .width  = 1.0f,
            .height = (float32)MAX(1, launcher_button.height - 4),
        },
        .color     = settings.bar_border_color,
        .opacity   = 1.0f,
    });

    Color_Rgba occupied_background = color_rgba_from_hex_u32(0x2A303EFF);

    for (int i = 0; i < settings.workspace_count; i++) {
        Rectangle_Integer slot = bar_get_workspace_slot_rectangle(i, bar_height);
        bool is_active         = (i == window_state->active_workspace_index);
        bool is_occupied       = workspace_has_mapped_windows(i);
        Color_Rgba text_color  = settings.bar_muted_text_color;

        if (is_active) {
            scene_push_command(output_buffer, (Scene_Command) {
                .kind          = SCENE_COMMAND_SOLID_RECTANGLE,
                .rectangle     = rectangle_float_from_integer(slot),
                .color         = settings.workspace_active_color,
                .opacity       = 1.0f,
                .corner_radius = 5.0f,
            });
            text_color = settings.bar_active_text_color;
        } else if (is_occupied) {
            scene_push_command(output_buffer, (Scene_Command) {
                .kind          = SCENE_COMMAND_SOLID_RECTANGLE,
                .rectangle     = rectangle_float_from_integer(slot),
                .color         = occupied_background,
                .opacity       = 1.0f,
                .corner_radius = 5.0f,
            });
            scene_push_command(output_buffer, (Scene_Command) {
                .kind      = SCENE_COMMAND_SOLID_RECTANGLE,
                .rectangle = {
                    .x      = (float32)(slot.x + 6),
                    .y      = (float32)(slot.y + slot.height - 2),
                    .width  = (float32)MAX(1, slot.width - 12),
                    .height = 2.0f,
                },
                .color   = settings.workspace_occupied_color,
                .opacity = 1.0f,
            });
            text_color = settings.bar_text_color;
        }

        char label[16];
        snprintf(label, sizeof(label), "%d", i + 1);

        float32 label_width = bar_measure_text_width(atlas, label, bitmap_scale);
        float32 label_x     = (float32)slot.x + ((float32)slot.width - label_width) * 0.5f;

        bar_emit_text(output_buffer, atlas, label, label_x, bar_height, bitmap_scale, text_color);
    }

    char clock_buffer[32];

    if (platform_format_local_clock(clock_buffer, (int)sizeof(clock_buffer), settings.clock_show_seconds)) {
        snprintf(scene_state->last_rendered_clock, sizeof(scene_state->last_rendered_clock), "%s", clock_buffer);

        const float32 right_padding = 12.0f;
        float32 clock_width         = bar_measure_text_width(atlas, clock_buffer, bitmap_scale);
        float32 clock_x             = (float32)output->width - right_padding - clock_width;

        if (clock_x > 0.0f) {
            bar_emit_text(output_buffer, atlas, clock_buffer, clock_x, bar_height, bitmap_scale, settings.bar_text_color);
        }
    }
}

void bar_handle_clock_timer_tick(void) {
    if (wayland_session_lock_is_locked()) return;
    if (!lock_screen_is_locked() && (settings.bar_height <= 0 || bar_active_workspace_has_fullscreen())) return;

    char clock_buffer[32];

    if (!platform_format_local_clock(clock_buffer, (int)sizeof(clock_buffer), settings.clock_show_seconds)) return;

    if (strcmp(clock_buffer, scene_state->last_rendered_clock) != 0) {
        snprintf(scene_state->last_rendered_clock, sizeof(scene_state->last_rendered_clock), "%s", clock_buffer);
        backend_schedule_all_outputs();
    }
}
