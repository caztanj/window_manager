#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>

#ifndef EGL_DMA_BUF_PLANE0_FD_EXT
#define EGL_DMA_BUF_PLANE0_FD_EXT 0x3272
#define EGL_DMA_BUF_PLANE0_OFFSET_EXT 0x3273
#define EGL_DMA_BUF_PLANE0_PITCH_EXT 0x3274
#define EGL_DMA_BUF_PLANE1_FD_EXT 0x3275
#define EGL_DMA_BUF_PLANE1_OFFSET_EXT 0x3276
#define EGL_DMA_BUF_PLANE1_PITCH_EXT 0x3277
#define EGL_DMA_BUF_PLANE2_FD_EXT 0x3278
#define EGL_DMA_BUF_PLANE2_OFFSET_EXT 0x3279
#define EGL_DMA_BUF_PLANE2_PITCH_EXT 0x327A
#define EGL_DMA_BUF_PLANE3_FD_EXT 0x3440
#define EGL_DMA_BUF_PLANE3_OFFSET_EXT 0x3441
#define EGL_DMA_BUF_PLANE3_PITCH_EXT 0x3442
#endif

#ifndef EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT
#define EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT 0x3443
#define EGL_DMA_BUF_PLANE0_MODIFIER_HI_EXT 0x3444
#define EGL_DMA_BUF_PLANE1_MODIFIER_LO_EXT 0x3445
#define EGL_DMA_BUF_PLANE1_MODIFIER_HI_EXT 0x3446
#define EGL_DMA_BUF_PLANE2_MODIFIER_LO_EXT 0x3447
#define EGL_DMA_BUF_PLANE2_MODIFIER_HI_EXT 0x3448
#define EGL_DMA_BUF_PLANE3_MODIFIER_LO_EXT 0x3449
#define EGL_DMA_BUF_PLANE3_MODIFIER_HI_EXT 0x344A
#endif

#define MAXIMUM_CLIP_STACK_DEPTH 32

typedef struct gles2_solid_program {
    GLuint program_id;
    GLint attribute_position;
    GLint uniform_resolution;
    GLint uniform_rectangle;
    GLint uniform_color;
    GLint uniform_opacity;
    GLint uniform_corner_radius;
    GLint uniform_premultiplied;
} Gles2_Solid_Program;

typedef struct gles2_texture_program {
    GLuint program_id;
    GLint attribute_position;
    GLint uniform_resolution;
    GLint uniform_rectangle;
    GLint uniform_source_uv;
    GLint uniform_texture;
    GLint uniform_opacity;
    GLint uniform_y_inverted;
    GLint uniform_buffer_transform;
    GLint uniform_swap_red_blue;
    GLint uniform_force_opaque;
    GLint uniform_tint;
} Gles2_Texture_Program;

typedef struct gles2_renderer_state {
    EGLDisplay egl_display;
    EGLContext egl_context;

    PFNEGLCREATEIMAGEKHRPROC create_egl_image;
    PFNEGLDESTROYIMAGEKHRPROC destroy_egl_image;
    PFNGLEGLIMAGETARGETTEXTURE2DOESPROC bind_egl_image_to_texture;
    PFNEGLQUERYDMABUFFORMATSEXTPROC query_dmabuf_formats;
    PFNEGLQUERYDMABUFMODIFIERSEXTPROC query_dmabuf_modifiers;
    PFNEGLQUERYDISPLAYATTRIBEXTPROC query_display_attribute;
    PFNEGLQUERYDEVICESTRINGEXTPROC query_device_string;
#ifdef EGL_SYNC_NATIVE_FENCE_ANDROID
    PFNEGLCREATESYNCKHRPROC create_egl_sync;
    PFNEGLDESTROYSYNCKHRPROC destroy_egl_sync;
    PFNEGLWAITSYNCKHRPROC wait_egl_sync;
    PFNEGLCLIENTWAITSYNCKHRPROC client_wait_egl_sync;
    PFNEGLDUPNATIVEFENCEFDANDROIDPROC duplicate_native_fence_file_descriptor;
#endif

    Gles2_Solid_Program solid_program;
    Gles2_Texture_Program texture_2d_program;
    Gles2_Texture_Program texture_external_program;
    bool has_external_oes_shader;

    GLuint quad_vertex_buffer;
    char render_node_path[256];
    Array_Dmabuf_Format_Modifier cached_dmabuf_formats;
} Gles2_Renderer_State;

#define gles2_state ((Gles2_Renderer_State *)active_window_manager_context->renderer_module_state->backend_data)

static void gles2_load_extension_symbol(const char *symbol_name, void *output_pointer) {
    __eglMustCastToProperFunctionPointerType address = eglGetProcAddress(symbol_name);
    memcpy(output_pointer, &address, sizeof(address));
}

static GLuint gles2_compile_shader(GLenum shader_type, const char *source_code) {
    GLuint shader_id = glCreateShader(shader_type);

    if (shader_id == 0) return 0;

    glShaderSource(shader_id, 1, &source_code, NULL);
    glCompileShader(shader_id);

    GLint compile_status = 0;
    glGetShaderiv(shader_id, GL_COMPILE_STATUS, &compile_status);

    if (compile_status == GL_FALSE) {
        char log_buffer[1024];
        GLsizei log_length = 0;

        glGetShaderInfoLog(shader_id, (GLsizei)sizeof(log_buffer), &log_length, log_buffer);
        fprintf(stderr, "Error: GLES2 shader compilation failed: %s\n", log_buffer);
        glDeleteShader(shader_id);
        return 0;
    }

    return shader_id;
}

static GLuint gles2_link_program(const char *vertex_source, const char *fragment_source) {
    GLuint vertex_shader = gles2_compile_shader(GL_VERTEX_SHADER, vertex_source);

    if (vertex_shader == 0) return 0;

    GLuint fragment_shader = gles2_compile_shader(GL_FRAGMENT_SHADER, fragment_source);

    if (fragment_shader == 0) {
        glDeleteShader(vertex_shader);
        return 0;
    }

    GLuint program_id = glCreateProgram();
    glAttachShader(program_id, vertex_shader);
    glAttachShader(program_id, fragment_shader);
    glLinkProgram(program_id);

    glDeleteShader(vertex_shader);
    glDeleteShader(fragment_shader);

    GLint link_status = 0;
    glGetProgramiv(program_id, GL_LINK_STATUS, &link_status);

    if (link_status == GL_FALSE) {
        char log_buffer[1024];
        GLsizei log_length = 0;

        glGetProgramInfoLog(program_id, (GLsizei)sizeof(log_buffer), &log_length, log_buffer);
        fprintf(stderr, "Error: GLES2 program link failed: %s\n", log_buffer);
        glDeleteProgram(program_id);
        return 0;
    }

    return program_id;
}

static const char *gles2_solid_vertex_source =
    "attribute vec2 a_position;\n"
    "uniform vec2 u_resolution;\n"
    "uniform vec4 u_rectangle;\n"
    "varying vec2 v_local_position;\n"
    "void main() {\n"
    "    v_local_position = a_position * u_rectangle.zw;\n"
    "    vec2 pixel_position = u_rectangle.xy + v_local_position;\n"
    "    vec2 normalized = (pixel_position / u_resolution) * 2.0 - 1.0;\n"
    "    gl_Position = vec4(normalized.x, -normalized.y, 0.0, 1.0);\n"
    "}\n";

static const char *gles2_solid_fragment_source =
    "precision mediump float;\n"
    "uniform vec4 u_rectangle;\n"
    "uniform vec4 u_color;\n"
    "uniform float u_opacity;\n"
    "uniform float u_corner_radius;\n"
    "uniform float u_premultiplied;\n"
    "varying vec2 v_local_position;\n"
    "void main() {\n"
    "    float mask = u_opacity;\n"
    "    if (u_corner_radius > 0.0) {\n"
    "        vec2 half_size = u_rectangle.zw * 0.5;\n"
    "        vec2 offset = abs(v_local_position - half_size) - (half_size - vec2(u_corner_radius));\n"
    "        float distance = length(max(offset, 0.0)) + min(max(offset.x, offset.y), 0.0) - u_corner_radius;\n"
    "        mask *= 1.0 - smoothstep(-0.5, 0.5, distance);\n"
    "    }\n"
    "    if (u_premultiplied > 0.5) {\n"
    "        gl_FragColor = u_color * mask;\n"
    "    } else {\n"
    "        gl_FragColor = vec4(u_color.rgb, u_color.a * mask);\n"
    "    }\n"
    "}\n";

static const char *gles2_texture_vertex_source =
    "attribute vec2 a_position;\n"
    "uniform vec2 u_resolution;\n"
    "uniform vec4 u_rectangle;\n"
    "uniform vec4 u_source_uv;\n"
    "uniform float u_y_inverted;\n"
    "uniform float u_buffer_transform;\n"
    "varying vec2 v_texcoord;\n"
    "void main() {\n"
    "    vec2 uv = u_source_uv.xy + a_position * u_source_uv.zw;\n"
    "    int transform = int(u_buffer_transform + 0.5);\n"
    "    if (transform == 1) {\n"
    "        uv = vec2(1.0 - uv.y, uv.x);\n"
    "    } else if (transform == 2) {\n"
    "        uv = vec2(1.0 - uv.x, 1.0 - uv.y);\n"
    "    } else if (transform == 3) {\n"
    "        uv = vec2(uv.y, 1.0 - uv.x);\n"
    "    } else if (transform == 4) {\n"
    "        uv = vec2(1.0 - uv.x, uv.y);\n"
    "    } else if (transform == 5) {\n"
    "        uv = vec2(1.0 - uv.y, 1.0 - uv.x);\n"
    "    } else if (transform == 6) {\n"
    "        uv = vec2(uv.x, 1.0 - uv.y);\n"
    "    } else if (transform == 7) {\n"
    "        uv = vec2(uv.y, uv.x);\n"
    "    }\n"
    "    if (u_y_inverted > 0.5) {\n"
    "        uv.y = 1.0 - uv.y;\n"
    "    }\n"
    "    v_texcoord = uv;\n"
    "    vec2 pixel_position = u_rectangle.xy + a_position * u_rectangle.zw;\n"
    "    vec2 normalized = (pixel_position / u_resolution) * 2.0 - 1.0;\n"
    "    gl_Position = vec4(normalized.x, -normalized.y, 0.0, 1.0);\n"
    "}\n";

static const char *gles2_texture_2d_fragment_source =
    "precision mediump float;\n"
    "uniform sampler2D u_texture;\n"
    "uniform float u_opacity;\n"
    "uniform float u_swap_red_blue;\n"
    "uniform float u_force_opaque;\n"
    "uniform vec4 u_tint;\n"
    "varying vec2 v_texcoord;\n"
    "void main() {\n"
    "    vec4 color = texture2D(u_texture, v_texcoord);\n"
    "    if (u_swap_red_blue > 0.5) {\n"
    "        color.rb = color.br;\n"
    "    }\n"
    "    if (u_force_opaque > 0.5) {\n"
    "        color.a = 1.0;\n"
    "    }\n"
    "    color *= u_tint;\n"
    "    gl_FragColor = color * u_opacity;\n"
    "}\n";

static const char *gles2_texture_external_fragment_source =
    "#extension GL_OES_EGL_image_external : require\n"
    "precision mediump float;\n"
    "uniform samplerExternalOES u_texture;\n"
    "uniform float u_opacity;\n"
    "uniform float u_force_opaque;\n"
    "varying vec2 v_texcoord;\n"
    "void main() {\n"
    "    vec4 color = texture2D(u_texture, v_texcoord);\n"
    "    if (u_force_opaque > 0.5) {\n"
    "        color.a = 1.0;\n"
    "    }\n"
    "    gl_FragColor = color * u_opacity;\n"
    "}\n";

static void gles2_populate_texture_program(Gles2_Texture_Program *program, GLuint program_id) {
    program->program_id            = program_id;
    program->attribute_position    = glGetAttribLocation(program_id, "a_position");
    program->uniform_resolution    = glGetUniformLocation(program_id, "u_resolution");
    program->uniform_rectangle     = glGetUniformLocation(program_id, "u_rectangle");
    program->uniform_source_uv     = glGetUniformLocation(program_id, "u_source_uv");
    program->uniform_texture       = glGetUniformLocation(program_id, "u_texture");
    program->uniform_opacity          = glGetUniformLocation(program_id, "u_opacity");
    program->uniform_y_inverted       = glGetUniformLocation(program_id, "u_y_inverted");
    program->uniform_buffer_transform = glGetUniformLocation(program_id, "u_buffer_transform");
    program->uniform_swap_red_blue    = glGetUniformLocation(program_id, "u_swap_red_blue");
    program->uniform_force_opaque  = glGetUniformLocation(program_id, "u_force_opaque");
    program->uniform_tint          = glGetUniformLocation(program_id, "u_tint");
}

static bool gles2_is_supported_compositor_format(u32 format, bool allow_external_yuv) {
    if (format == DRM_FORMAT_ARGB8888 ||
        format == DRM_FORMAT_XRGB8888 ||
        format == DRM_FORMAT_ABGR8888 ||
        format == DRM_FORMAT_XBGR8888 ||
        format == DRM_FORMAT_ARGB2101010 ||
        format == DRM_FORMAT_XRGB2101010 ||
        format == DRM_FORMAT_ABGR2101010 ||
        format == DRM_FORMAT_XBGR2101010 ||
        format == DRM_FORMAT_RGB565 ||
        format == DRM_FORMAT_BGR565) {
        return true;
    }

    return allow_external_yuv && drm_format_is_yuv(format);
}

static bool gles2_has_cached_dmabuf_format_modifier(const Array_Dmabuf_Format_Modifier *formats, u32 format, u64 modifier) {
    for (int i = 0; i < formats->count; i++) {
        Dmabuf_Format_Modifier entry = formats->data[i];

        if (entry.format == format && entry.modifier == modifier) {
            return true;
        }
    }

    return false;
}

static void gles2_cache_dmabuf_formats(Gles2_Renderer_State *state) {
    if (state->query_dmabuf_formats == NULL) return;

    EGLint format_count = 0;

    if (!state->query_dmabuf_formats(state->egl_display, 0, NULL, &format_count) || format_count <= 0) {
        return;
    }

    EGLint *formats = memory_allocate_uninitialized(temporary_allocator, (s64)format_count * (s64)sizeof(EGLint));

    if (!state->query_dmabuf_formats(state->egl_display, format_count, formats, &format_count)) {
        return;
    }

    for (int i = 0; i < format_count; i++) {
        u32 format = (u32)formats[i];

        if (!gles2_is_supported_compositor_format(format, state->has_external_oes_shader)) continue;

        bool is_yuv = drm_format_is_yuv(format);
        bool added_any = false;

        if (state->query_dmabuf_modifiers != NULL) {
            EGLint modifier_count = 0;

            if (state->query_dmabuf_modifiers(state->egl_display, (EGLint)format, 0, NULL, NULL, &modifier_count) && modifier_count > 0) {
                EGLuint64KHR *modifiers = memory_allocate_uninitialized(temporary_allocator, (s64)modifier_count * (s64)sizeof(EGLuint64KHR));
                EGLBoolean *external_only = memory_allocate_uninitialized(temporary_allocator, (s64)modifier_count * (s64)sizeof(EGLBoolean));

                if (state->query_dmabuf_modifiers(state->egl_display, (EGLint)format, modifier_count, modifiers, external_only, &modifier_count)) {
                    for (int modifier_index = 0; modifier_index < modifier_count; modifier_index++) {
                        u64 modifier = (u64)modifiers[modifier_index];

                        if (!gles2_has_cached_dmabuf_format_modifier(&state->cached_dmabuf_formats, format, modifier)) {
                            array_dmabuf_format_modifier_add(&state->cached_dmabuf_formats, (Dmabuf_Format_Modifier) {
                                .format        = format,
                                .modifier      = modifier,
                                .external_only = is_yuv || (external_only[modifier_index] == EGL_TRUE),
                            });
                        }

                        added_any = true;
                    }
                }
            }
        }

        if (!added_any && !gles2_has_cached_dmabuf_format_modifier(&state->cached_dmabuf_formats, format, DRM_FORMAT_MOD_INVALID)) {
            array_dmabuf_format_modifier_add(&state->cached_dmabuf_formats, (Dmabuf_Format_Modifier) {
                .format        = format,
                .modifier      = DRM_FORMAT_MOD_INVALID,
                .external_only = is_yuv,
            });
        }
    }
}

static bool gles2_format_is_external_only(Gles2_Renderer_State *state, u32 format, u64 modifier) {
    for (int i = 0; i < state->cached_dmabuf_formats.count; i++) {
        Dmabuf_Format_Modifier entry = state->cached_dmabuf_formats.data[i];

        if (entry.format == format && entry.modifier == modifier) {
            return entry.external_only;
        }
    }

    return (modifier != DRM_FORMAT_MOD_LINEAR && modifier != DRM_FORMAT_MOD_INVALID);
}

static void gles2_resolve_render_node_path(Gles2_Renderer_State *state) {
    if (state->query_display_attribute == NULL || state->query_device_string == NULL) return;

    EGLAttrib device_attribute = 0;

    if (!state->query_display_attribute(state->egl_display, EGL_DEVICE_EXT, &device_attribute)) {
        return;
    }

    EGLDeviceEXT egl_device = (EGLDeviceEXT)(uintptr_t)device_attribute;
    const char *render_node = state->query_device_string(egl_device, EGL_DRM_RENDER_NODE_FILE_EXT);

    if (render_node != NULL && render_node[0] != '\0') {
        snprintf(state->render_node_path, sizeof(state->render_node_path), "%s", render_node);
    }
}

static bool gles2_initialize(void *egl_display_pointer, void *egl_context_pointer) {
    Gles2_Renderer_State *state = memory_allocate(default_allocator, sizeof(Gles2_Renderer_State));

    state->egl_display           = (EGLDisplay)egl_display_pointer;
    state->egl_context           = (EGLContext)egl_context_pointer;
    state->cached_dmabuf_formats = array_dmabuf_format_modifier_new();

    active_window_manager_context->renderer_module_state->backend_data = state;

    gles2_load_extension_symbol("eglCreateImageKHR", &state->create_egl_image);
    gles2_load_extension_symbol("eglDestroyImageKHR", &state->destroy_egl_image);
    gles2_load_extension_symbol("glEGLImageTargetTexture2DOES", &state->bind_egl_image_to_texture);
    gles2_load_extension_symbol("eglQueryDmaBufFormatsEXT", &state->query_dmabuf_formats);
    gles2_load_extension_symbol("eglQueryDmaBufModifiersEXT", &state->query_dmabuf_modifiers);
    gles2_load_extension_symbol("eglQueryDisplayAttribEXT", &state->query_display_attribute);
    gles2_load_extension_symbol("eglQueryDeviceStringEXT", &state->query_device_string);
#ifdef EGL_SYNC_NATIVE_FENCE_ANDROID
    gles2_load_extension_symbol("eglCreateSyncKHR", &state->create_egl_sync);
    gles2_load_extension_symbol("eglDestroySyncKHR", &state->destroy_egl_sync);
    gles2_load_extension_symbol("eglWaitSyncKHR", &state->wait_egl_sync);
    gles2_load_extension_symbol("eglClientWaitSyncKHR", &state->client_wait_egl_sync);
    gles2_load_extension_symbol("eglDupNativeFenceFDANDROID", &state->duplicate_native_fence_file_descriptor);
#endif

    GLuint solid_program_id = gles2_link_program(gles2_solid_vertex_source, gles2_solid_fragment_source);

    if (solid_program_id == 0) {
        return false;
    }

    state->solid_program = (Gles2_Solid_Program) {
        .program_id            = solid_program_id,
        .attribute_position    = glGetAttribLocation(solid_program_id, "a_position"),
        .uniform_resolution    = glGetUniformLocation(solid_program_id, "u_resolution"),
        .uniform_rectangle     = glGetUniformLocation(solid_program_id, "u_rectangle"),
        .uniform_color         = glGetUniformLocation(solid_program_id, "u_color"),
        .uniform_opacity       = glGetUniformLocation(solid_program_id, "u_opacity"),
        .uniform_corner_radius = glGetUniformLocation(solid_program_id, "u_corner_radius"),
        .uniform_premultiplied = glGetUniformLocation(solid_program_id, "u_premultiplied"),
    };

    GLuint texture_2d_program_id = gles2_link_program(gles2_texture_vertex_source, gles2_texture_2d_fragment_source);

    if (texture_2d_program_id == 0) {
        return false;
    }

    gles2_populate_texture_program(&state->texture_2d_program, texture_2d_program_id);

    const char *gl_extensions = (const char *)glGetString(GL_EXTENSIONS);

    if (gl_extensions != NULL && strstr(gl_extensions, "GL_OES_EGL_image_external") != NULL) {
        GLuint external_program_id = gles2_link_program(gles2_texture_vertex_source, gles2_texture_external_fragment_source);

        if (external_program_id != 0) {
            gles2_populate_texture_program(&state->texture_external_program, external_program_id);
            state->has_external_oes_shader = true;
        }
    }

    static const float32 quad_vertices[] = {
        0.0f, 0.0f,
        1.0f, 0.0f,
        0.0f, 1.0f,
        1.0f, 1.0f,
    };

    glGenBuffers(1, &state->quad_vertex_buffer);
    glBindBuffer(GL_ARRAY_BUFFER, state->quad_vertex_buffer);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)sizeof(quad_vertices), quad_vertices, GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    gles2_resolve_render_node_path(state);
    gles2_cache_dmabuf_formats(state);

    return true;
}

static void gles2_shutdown(void) {
    Gles2_Renderer_State *state = gles2_state;

    if (state == NULL) return;

    if (state->quad_vertex_buffer != 0) glDeleteBuffers(1, &state->quad_vertex_buffer);
    if (state->solid_program.program_id != 0) glDeleteProgram(state->solid_program.program_id);
    if (state->texture_2d_program.program_id != 0) glDeleteProgram(state->texture_2d_program.program_id);
    if (state->texture_external_program.program_id != 0) glDeleteProgram(state->texture_external_program.program_id);

    array_dmabuf_format_modifier_free(&state->cached_dmabuf_formats);
    memory_free(default_allocator, state);
    active_window_manager_context->renderer_module_state->backend_data = NULL;
}

static void gles2_destroy_texture(Renderer_Texture *texture) {
    Gles2_Renderer_State *state = gles2_state;

    if (texture == NULL) return;

    if (texture->texture_id != 0) {
        GLuint texture_id = (GLuint)texture->texture_id;
        glDeleteTextures(1, &texture_id);
    }

    if (texture->egl_image != NULL && state != NULL && state->destroy_egl_image != NULL) {
        state->destroy_egl_image(state->egl_display, (EGLImageKHR)texture->egl_image);
    }

    *texture = (Renderer_Texture) { 0 };
}

static bool gles2_upload_shm_texture(Renderer_Texture *texture, const void *pixels, int width, int height, int stride, u32 wayland_shm_format) {
    if (texture == NULL || pixels == NULL || width <= 0 || height <= 0 || stride < width * 4) {
        return false;
    }

    bool swap_red_blue = false;
    bool force_opaque  = false;

    if (wayland_shm_format == WL_SHM_FORMAT_ARGB8888) {
        swap_red_blue = true;
    } else if (wayland_shm_format == WL_SHM_FORMAT_XRGB8888) {
        swap_red_blue = true;
        force_opaque  = true;
    } else if (wayland_shm_format == WL_SHM_FORMAT_ABGR8888) {
        swap_red_blue = false;
    } else if (wayland_shm_format == WL_SHM_FORMAT_XBGR8888) {
        swap_red_blue = false;
        force_opaque  = true;
    } else {
        return false;
    }

    if (texture->egl_image != NULL || (texture->valid && texture->target != GL_TEXTURE_2D)) {
        gles2_destroy_texture(texture);
    }

    GLuint texture_id = (GLuint)texture->texture_id;

    if (texture_id == 0) {
        glGenTextures(1, &texture_id);
    }

    glBindTexture(GL_TEXTURE_2D, texture_id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    const u8 *source_pixels = pixels;
    int expected_stride     = width * 4;

    if (stride == expected_stride) {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, source_pixels);
    } else {
        u8 *packed_pixels = memory_allocate_uninitialized(temporary_allocator, (s64)expected_stride * (s64)height);

        for (int y = 0; y < height; y++) {
            memcpy(packed_pixels + (size_t)y * (size_t)expected_stride,
                   source_pixels + (size_t)y * (size_t)stride,
                   (size_t)expected_stride);
        }

        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, packed_pixels);
    }

    glBindTexture(GL_TEXTURE_2D, 0);

    texture->texture_id    = texture_id;
    texture->target        = GL_TEXTURE_2D;
    texture->width         = width;
    texture->height        = height;
    texture->y_inverted    = false;
    texture->swap_red_blue = swap_red_blue;
    texture->force_opaque  = force_opaque;
    texture->egl_image     = NULL;
    texture->valid         = true;

    return true;
}

static bool gles2_import_dmabuf_texture(Renderer_Texture *texture, const Wayland_Dmabuf_Buffer *buffer) {
    Gles2_Renderer_State *state = gles2_state;

    if (state == NULL || texture == NULL || buffer == NULL) return false;
    if (state->create_egl_image == NULL || state->destroy_egl_image == NULL || state->bind_egl_image_to_texture == NULL) {
        return false;
    }

    if (buffer->plane_count <= 0 || buffer->plane_count > MAXIMUM_DMABUF_PLANES) {
        return false;
    }

    static const EGLint plane_fd_attributes[MAXIMUM_DMABUF_PLANES] = {
        EGL_DMA_BUF_PLANE0_FD_EXT,
        EGL_DMA_BUF_PLANE1_FD_EXT,
        EGL_DMA_BUF_PLANE2_FD_EXT,
        EGL_DMA_BUF_PLANE3_FD_EXT,
    };

    static const EGLint plane_offset_attributes[MAXIMUM_DMABUF_PLANES] = {
        EGL_DMA_BUF_PLANE0_OFFSET_EXT,
        EGL_DMA_BUF_PLANE1_OFFSET_EXT,
        EGL_DMA_BUF_PLANE2_OFFSET_EXT,
        EGL_DMA_BUF_PLANE3_OFFSET_EXT,
    };

    static const EGLint plane_pitch_attributes[MAXIMUM_DMABUF_PLANES] = {
        EGL_DMA_BUF_PLANE0_PITCH_EXT,
        EGL_DMA_BUF_PLANE1_PITCH_EXT,
        EGL_DMA_BUF_PLANE2_PITCH_EXT,
        EGL_DMA_BUF_PLANE3_PITCH_EXT,
    };

    static const EGLint plane_modifier_low_attributes[MAXIMUM_DMABUF_PLANES] = {
        EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT,
        EGL_DMA_BUF_PLANE1_MODIFIER_LO_EXT,
        EGL_DMA_BUF_PLANE2_MODIFIER_LO_EXT,
        EGL_DMA_BUF_PLANE3_MODIFIER_LO_EXT,
    };

    static const EGLint plane_modifier_high_attributes[MAXIMUM_DMABUF_PLANES] = {
        EGL_DMA_BUF_PLANE0_MODIFIER_HI_EXT,
        EGL_DMA_BUF_PLANE1_MODIFIER_HI_EXT,
        EGL_DMA_BUF_PLANE2_MODIFIER_HI_EXT,
        EGL_DMA_BUF_PLANE3_MODIFIER_HI_EXT,
    };

    EGLint attributes[64];
    int attribute_index = 0;

    attributes[attribute_index++] = EGL_WIDTH;
    attributes[attribute_index++] = buffer->width;
    attributes[attribute_index++] = EGL_HEIGHT;
    attributes[attribute_index++] = buffer->height;
    attributes[attribute_index++] = EGL_LINUX_DRM_FOURCC_EXT;
    attributes[attribute_index++] = (EGLint)buffer->format;

    for (int i = 0; i < buffer->plane_count; i++) {
        attributes[attribute_index++] = plane_fd_attributes[i];
        attributes[attribute_index++] = buffer->file_descriptors[i];
        attributes[attribute_index++] = plane_offset_attributes[i];
        attributes[attribute_index++] = (EGLint)buffer->offsets[i];
        attributes[attribute_index++] = plane_pitch_attributes[i];
        attributes[attribute_index++] = (EGLint)buffer->strides[i];

        if (buffer->modifiers[i] != DRM_FORMAT_MOD_INVALID) {
            attributes[attribute_index++] = plane_modifier_low_attributes[i];
            attributes[attribute_index++] = (EGLint)(buffer->modifiers[i] & 0xFFFFFFFFULL);
            attributes[attribute_index++] = plane_modifier_high_attributes[i];
            attributes[attribute_index++] = (EGLint)(buffer->modifiers[i] >> 32);
        }
    }

    attributes[attribute_index++] = EGL_NONE;

    EGLImageKHR egl_image = state->create_egl_image(state->egl_display, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, NULL, attributes);

    if (egl_image == EGL_NO_IMAGE_KHR) {
        return false;
    }

    bool use_external = state->has_external_oes_shader && (drm_format_is_yuv(buffer->format) || gles2_format_is_external_only(state, buffer->format, buffer->modifiers[0]));
    GLenum target     = use_external ? GL_TEXTURE_EXTERNAL_OES : GL_TEXTURE_2D;

    GLuint texture_id = 0;
    glGenTextures(1, &texture_id);
    glBindTexture(target, texture_id);
    glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(target, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(target, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    while (glGetError() != GL_NO_ERROR) {
    }

    state->bind_egl_image_to_texture(target, egl_image);

    if (glGetError() != GL_NO_ERROR && target == GL_TEXTURE_2D && state->has_external_oes_shader) {
        glBindTexture(target, 0);
        target = GL_TEXTURE_EXTERNAL_OES;
        glBindTexture(target, texture_id);
        glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(target, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(target, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        state->bind_egl_image_to_texture(target, egl_image);
    }

    glBindTexture(target, 0);

    bool force_opaque = drm_format_is_opaque(buffer->format);

    *texture = (Renderer_Texture) {
        .texture_id    = texture_id,
        .target        = target,
        .width         = buffer->width,
        .height        = buffer->height,
        .y_inverted    = (buffer->flags & ZWP_LINUX_BUFFER_PARAMS_V1_FLAGS_Y_INVERT) != 0,
        .swap_red_blue = false,
        .force_opaque  = force_opaque,
        .egl_image     = egl_image,
        .valid         = true,
    };

    return true;
}

static void gles2_query_dmabuf_formats(Array_Dmabuf_Format_Modifier *output_formats) {
    Gles2_Renderer_State *state = gles2_state;

    if (state == NULL || output_formats == NULL) return;

    for (int i = 0; i < state->cached_dmabuf_formats.count; i++) {
        array_dmabuf_format_modifier_add(output_formats, state->cached_dmabuf_formats.data[i]);
    }
}

static const char *gles2_get_drm_render_node_path(void) {
    Gles2_Renderer_State *state = gles2_state;

    if (state == NULL || state->render_node_path[0] == '\0') return NULL;

    return state->render_node_path;
}

static void gles2_apply_scissor_rectangle(Rectangle_Float rectangle, int logical_width, int logical_height, int framebuffer_width, int framebuffer_height) {
    float32 scale_x    = (logical_width > 0) ? ((float32)framebuffer_width / (float32)logical_width) : 1.0f;
    float32 scale_y    = (logical_height > 0) ? ((float32)framebuffer_height / (float32)logical_height) : 1.0f;
    int scissor_left   = (int)floorf(rectangle.x * scale_x);
    int scissor_top    = (int)floorf(rectangle.y * scale_y);
    int scissor_right  = (int)ceilf((rectangle.x + rectangle.width) * scale_x);
    int scissor_bottom = (int)ceilf((rectangle.y + rectangle.height) * scale_y);
    int scissor_width  = MAX(0, scissor_right - scissor_left);
    int scissor_height = MAX(0, scissor_bottom - scissor_top);
    int scissor_y      = framebuffer_height - scissor_bottom;

    glEnable(GL_SCISSOR_TEST);
    glScissor(scissor_left, scissor_y, scissor_width, scissor_height);
}

static void gles2_render_scene_scaled(const Scene_Command_Buffer *command_buffer, int logical_width, int logical_height, int framebuffer_width, int framebuffer_height) {
    Gles2_Renderer_State *state = gles2_state;

    if (state == NULL || command_buffer == NULL) return;

    logical_width      = MAX(1, logical_width);
    logical_height     = MAX(1, logical_height);
    framebuffer_width  = MAX(1, framebuffer_width);
    framebuffer_height = MAX(1, framebuffer_height);

    glViewport(0, 0, framebuffer_width, framebuffer_height);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_SCISSOR_TEST);
    glEnable(GL_BLEND);
    glBindBuffer(GL_ARRAY_BUFFER, state->quad_vertex_buffer);

    Rectangle_Float clip_stack[MAXIMUM_CLIP_STACK_DEPTH];
    int clip_stack_depth = 0;

    for (int i = 0; i < command_buffer->commands.count; i++) {
        const Scene_Command *command = &command_buffer->commands.data[i];

        switch (command->kind) {
            case SCENE_COMMAND_CLEAR: {
                glDisable(GL_SCISSOR_TEST);
                glClearColor(command->color.red, command->color.green, command->color.blue, command->color.alpha);
                glClear(GL_COLOR_BUFFER_BIT);
                break;
            }

            case SCENE_COMMAND_PUSH_CLIP: {
                if (clip_stack_depth < MAXIMUM_CLIP_STACK_DEPTH) {
                    clip_stack[clip_stack_depth++] = command->rectangle;
                    gles2_apply_scissor_rectangle(command->rectangle, logical_width, logical_height, framebuffer_width, framebuffer_height);
                }

                break;
            }

            case SCENE_COMMAND_POP_CLIP: {
                if (clip_stack_depth > 0) {
                    clip_stack_depth -= 1;
                }

                if (clip_stack_depth > 0) {
                    gles2_apply_scissor_rectangle(clip_stack[clip_stack_depth - 1], logical_width, logical_height, framebuffer_width, framebuffer_height);
                } else {
                    glDisable(GL_SCISSOR_TEST);
                }

                break;
            }

            case SCENE_COMMAND_SOLID_RECTANGLE: {
                glBlendFunc(command->premultiplied ? GL_ONE : GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
                glUseProgram(state->solid_program.program_id);
                glUniform2f(state->solid_program.uniform_resolution, (float32)logical_width, (float32)logical_height);
                glUniform4f(state->solid_program.uniform_rectangle, command->rectangle.x, command->rectangle.y, command->rectangle.width, command->rectangle.height);
                glUniform4f(state->solid_program.uniform_color, command->color.red, command->color.green, command->color.blue, command->color.alpha);
                glUniform1f(state->solid_program.uniform_opacity, command->opacity);
                glUniform1f(state->solid_program.uniform_corner_radius, command->corner_radius);
                glUniform1f(state->solid_program.uniform_premultiplied, command->premultiplied ? 1.0f : 0.0f);
                glEnableVertexAttribArray((GLuint)state->solid_program.attribute_position);
                glVertexAttribPointer((GLuint)state->solid_program.attribute_position, 2, GL_FLOAT, GL_FALSE, 0, NULL);
                glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
                glDisableVertexAttribArray((GLuint)state->solid_program.attribute_position);
                break;
            }

            case SCENE_COMMAND_SURFACE_TEXTURE: {
                if (!command->texture.valid || command->texture.texture_id == 0) break;

                bool is_external = (command->texture.target == GL_TEXTURE_EXTERNAL_OES);

                if (is_external && !state->has_external_oes_shader) break;

                Gles2_Texture_Program *program = is_external ? &state->texture_external_program : &state->texture_2d_program;

                glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
                glUseProgram(program->program_id);
                glActiveTexture(GL_TEXTURE0);
                glBindTexture((GLenum)command->texture.target, (GLuint)command->texture.texture_id);
                glUniform1i(program->uniform_texture, 0);
                glUniform2f(program->uniform_resolution, (float32)logical_width, (float32)logical_height);
                glUniform4f(program->uniform_rectangle, command->rectangle.x, command->rectangle.y, command->rectangle.width, command->rectangle.height);
                glUniform4f(program->uniform_source_uv, command->source_rectangle.x, command->source_rectangle.y, command->source_rectangle.width, command->source_rectangle.height);
                glUniform1f(program->uniform_opacity, command->opacity);
                glUniform1f(program->uniform_y_inverted, command->texture.y_inverted ? 1.0f : 0.0f);

                if (program->uniform_buffer_transform >= 0) {
                    glUniform1f(program->uniform_buffer_transform, (float32)command->buffer_transform);
                }

                if (program->uniform_swap_red_blue >= 0) {
                    glUniform1f(program->uniform_swap_red_blue, command->texture.swap_red_blue ? 1.0f : 0.0f);
                }

                glUniform1f(program->uniform_force_opaque, command->texture.force_opaque ? 1.0f : 0.0f);

                if (program->uniform_tint >= 0) {
                    if (command->has_tint) {
                        float32 alpha = command->color.alpha;
                        glUniform4f(program->uniform_tint,
                                    command->color.red * alpha,
                                    command->color.green * alpha,
                                    command->color.blue * alpha,
                                    alpha);
                    } else {
                        glUniform4f(program->uniform_tint, 1.0f, 1.0f, 1.0f, 1.0f);
                    }
                }
                glEnableVertexAttribArray((GLuint)program->attribute_position);
                glVertexAttribPointer((GLuint)program->attribute_position, 2, GL_FLOAT, GL_FALSE, 0, NULL);
                glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
                glDisableVertexAttribArray((GLuint)program->attribute_position);
                glBindTexture((GLenum)command->texture.target, 0);
                break;
            }
        }
    }

    glDisable(GL_SCISSOR_TEST);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

static void gles2_render_scene(const Scene_Command_Buffer *command_buffer, int viewport_width, int viewport_height) {
    gles2_render_scene_scaled(command_buffer, viewport_width, viewport_height, viewport_width, viewport_height);
}

static bool gles2_render_scene_to_shm_scaled(const Scene_Command_Buffer *command_buffer, int logical_width, int logical_height, void *pixels, int width, int height, int stride, u32 wayland_shm_format) {
    Gles2_Renderer_State *state = gles2_state;

    if (state == NULL || command_buffer == NULL || pixels == NULL || width <= 0 || height <= 0 || stride < width * 4) {
        return false;
    }

    bool swap_red_blue = false;
    bool force_opaque  = false;

    if (wayland_shm_format == WL_SHM_FORMAT_ARGB8888) {
        swap_red_blue = true;
    } else if (wayland_shm_format == WL_SHM_FORMAT_XRGB8888) {
        swap_red_blue = true;
        force_opaque  = true;
    } else if (wayland_shm_format == WL_SHM_FORMAT_ABGR8888) {
        swap_red_blue = false;
    } else if (wayland_shm_format == WL_SHM_FORMAT_XBGR8888) {
        swap_red_blue = false;
        force_opaque  = true;
    } else {
        return false;
    }

    GLuint color_texture = 0;
    GLuint framebuffer   = 0;

    glGenTextures(1, &color_texture);
    glBindTexture(GL_TEXTURE_2D, color_texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glBindTexture(GL_TEXTURE_2D, 0);

    glGenFramebuffers(1, &framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color_texture, 0);

    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDeleteFramebuffers(1, &framebuffer);
        glDeleteTextures(1, &color_texture);
        return false;
    }

    gles2_render_scene_scaled(command_buffer, logical_width, logical_height, width, height);

    s64 row_bytes      = (s64)width * 4;
    u8 *readback_bytes = memory_allocate_uninitialized(temporary_allocator, row_bytes * (s64)height);

    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, readback_bytes);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &framebuffer);
    glDeleteTextures(1, &color_texture);

    u8 *destination_bytes = pixels;

    for (int y = 0; y < height; y++) {
        const u8 *source_row = readback_bytes + (size_t)(height - 1 - y) * (size_t)row_bytes;
        u8 *destination_row  = destination_bytes + (size_t)y * (size_t)stride;

        for (int x = 0; x < width; x++) {
            u8 red   = source_row[x * 4 + 0];
            u8 green = source_row[x * 4 + 1];
            u8 blue  = source_row[x * 4 + 2];
            u8 alpha = force_opaque ? 255 : source_row[x * 4 + 3];

            if (swap_red_blue) {
                destination_row[x * 4 + 0] = blue;
                destination_row[x * 4 + 1] = green;
                destination_row[x * 4 + 2] = red;
                destination_row[x * 4 + 3] = alpha;
            } else {
                destination_row[x * 4 + 0] = red;
                destination_row[x * 4 + 1] = green;
                destination_row[x * 4 + 2] = blue;
                destination_row[x * 4 + 3] = alpha;
            }
        }
    }

    return true;
}

static bool gles2_render_scene_to_shm(const Scene_Command_Buffer *command_buffer, void *pixels, int width, int height, int stride, u32 wayland_shm_format) {
    return gles2_render_scene_to_shm_scaled(command_buffer, width, height, pixels, width, height, stride, wayland_shm_format);
}

static bool gles2_render_scene_to_dmabuf_scaled(const Scene_Command_Buffer *command_buffer, int logical_width, int logical_height, const Wayland_Dmabuf_Buffer *buffer) {
    Gles2_Renderer_State *state = gles2_state;

    if (state == NULL || command_buffer == NULL || buffer == NULL) return false;
    if (state->create_egl_image == NULL || state->destroy_egl_image == NULL || state->bind_egl_image_to_texture == NULL) {
        return false;
    }

    if (buffer->width <= 0 || buffer->height <= 0 || buffer->plane_count <= 0 || buffer->plane_count > MAXIMUM_DMABUF_PLANES) {
        return false;
    }

    if (drm_format_is_yuv(buffer->format)) {
        return false;
    }

    GLuint source_texture     = 0;
    GLuint source_framebuffer = 0;

    glGenTextures(1, &source_texture);
    glBindTexture(GL_TEXTURE_2D, source_texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, buffer->width, buffer->height, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glBindTexture(GL_TEXTURE_2D, 0);

    glGenFramebuffers(1, &source_framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, source_framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, source_texture, 0);

    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDeleteFramebuffers(1, &source_framebuffer);
        glDeleteTextures(1, &source_texture);
        return false;
    }

    gles2_render_scene_scaled(command_buffer, logical_width, logical_height, buffer->width, buffer->height);

    static const EGLint plane_fd_attributes[MAXIMUM_DMABUF_PLANES] = {
        EGL_DMA_BUF_PLANE0_FD_EXT,
        EGL_DMA_BUF_PLANE1_FD_EXT,
        EGL_DMA_BUF_PLANE2_FD_EXT,
        EGL_DMA_BUF_PLANE3_FD_EXT,
    };

    static const EGLint plane_offset_attributes[MAXIMUM_DMABUF_PLANES] = {
        EGL_DMA_BUF_PLANE0_OFFSET_EXT,
        EGL_DMA_BUF_PLANE1_OFFSET_EXT,
        EGL_DMA_BUF_PLANE2_OFFSET_EXT,
        EGL_DMA_BUF_PLANE3_OFFSET_EXT,
    };

    static const EGLint plane_pitch_attributes[MAXIMUM_DMABUF_PLANES] = {
        EGL_DMA_BUF_PLANE0_PITCH_EXT,
        EGL_DMA_BUF_PLANE1_PITCH_EXT,
        EGL_DMA_BUF_PLANE2_PITCH_EXT,
        EGL_DMA_BUF_PLANE3_PITCH_EXT,
    };

    static const EGLint plane_modifier_low_attributes[MAXIMUM_DMABUF_PLANES] = {
        EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT,
        EGL_DMA_BUF_PLANE1_MODIFIER_LO_EXT,
        EGL_DMA_BUF_PLANE2_MODIFIER_LO_EXT,
        EGL_DMA_BUF_PLANE3_MODIFIER_LO_EXT,
    };

    static const EGLint plane_modifier_high_attributes[MAXIMUM_DMABUF_PLANES] = {
        EGL_DMA_BUF_PLANE0_MODIFIER_HI_EXT,
        EGL_DMA_BUF_PLANE1_MODIFIER_HI_EXT,
        EGL_DMA_BUF_PLANE2_MODIFIER_HI_EXT,
        EGL_DMA_BUF_PLANE3_MODIFIER_HI_EXT,
    };

    EGLint attributes[64];
    int attribute_index = 0;

    attributes[attribute_index++] = EGL_WIDTH;
    attributes[attribute_index++] = buffer->width;
    attributes[attribute_index++] = EGL_HEIGHT;
    attributes[attribute_index++] = buffer->height;
    attributes[attribute_index++] = EGL_LINUX_DRM_FOURCC_EXT;
    attributes[attribute_index++] = (EGLint)buffer->format;

    for (int i = 0; i < buffer->plane_count; i++) {
        attributes[attribute_index++] = plane_fd_attributes[i];
        attributes[attribute_index++] = buffer->file_descriptors[i];
        attributes[attribute_index++] = plane_offset_attributes[i];
        attributes[attribute_index++] = (EGLint)buffer->offsets[i];
        attributes[attribute_index++] = plane_pitch_attributes[i];
        attributes[attribute_index++] = (EGLint)buffer->strides[i];

        if (buffer->modifiers[i] != DRM_FORMAT_MOD_INVALID) {
            attributes[attribute_index++] = plane_modifier_low_attributes[i];
            attributes[attribute_index++] = (EGLint)(buffer->modifiers[i] & 0xFFFFFFFFULL);
            attributes[attribute_index++] = plane_modifier_high_attributes[i];
            attributes[attribute_index++] = (EGLint)(buffer->modifiers[i] >> 32);
        }
    }

    attributes[attribute_index++] = EGL_NONE;

    EGLImageKHR destination_image = state->create_egl_image(state->egl_display, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, NULL, attributes);

    if (destination_image == EGL_NO_IMAGE_KHR) {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDeleteFramebuffers(1, &source_framebuffer);
        glDeleteTextures(1, &source_texture);
        return false;
    }

    GLuint destination_texture     = 0;
    GLuint destination_framebuffer = 0;

    glGenTextures(1, &destination_texture);
    glBindTexture(GL_TEXTURE_2D, destination_texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    while (glGetError() != GL_NO_ERROR) {
    }

    state->bind_egl_image_to_texture(GL_TEXTURE_2D, destination_image);

    if (glGetError() != GL_NO_ERROR) {
        glBindTexture(GL_TEXTURE_2D, 0);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDeleteTextures(1, &destination_texture);
        state->destroy_egl_image(state->egl_display, destination_image);
        glDeleteFramebuffers(1, &source_framebuffer);
        glDeleteTextures(1, &source_texture);
        return false;
    }

    glBindTexture(GL_TEXTURE_2D, 0);
    glGenFramebuffers(1, &destination_framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, destination_framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, destination_texture, 0);

    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDeleteFramebuffers(1, &destination_framebuffer);
        glDeleteTextures(1, &destination_texture);
        state->destroy_egl_image(state->egl_display, destination_image);
        glDeleteFramebuffers(1, &source_framebuffer);
        glDeleteTextures(1, &source_texture);
        return false;
    }

    Scene_Command blit_commands[2] = {
        {
            .kind  = SCENE_COMMAND_CLEAR,
            .color = { 0.0f, 0.0f, 0.0f, 0.0f },
        },
        {
            .kind             = SCENE_COMMAND_SURFACE_TEXTURE,
            .rectangle        = { 0.0f, 0.0f, (float32)buffer->width, (float32)buffer->height },
            .source_rectangle = { 0.0f, 0.0f, 1.0f, 1.0f },
            .opacity          = 1.0f,
            .buffer_transform = WL_OUTPUT_TRANSFORM_NORMAL,
            .texture          = {
                .texture_id    = source_texture,
                .target        = GL_TEXTURE_2D,
                .width         = buffer->width,
                .height        = buffer->height,
                .y_inverted    = true,
                .swap_red_blue = false,
                .force_opaque  = drm_format_is_opaque(buffer->format),
                .valid         = true,
            },
        },
    };
    Scene_Command_Buffer blit_buffer = {
        .commands = {
            .data     = blit_commands,
            .count    = 2,
            .capacity = 2,
        },
    };

    gles2_render_scene(&blit_buffer, buffer->width, buffer->height);
    glFinish();

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &destination_framebuffer);
    glDeleteTextures(1, &destination_texture);
    state->destroy_egl_image(state->egl_display, destination_image);
    glDeleteFramebuffers(1, &source_framebuffer);
    glDeleteTextures(1, &source_texture);

    return true;
}

static bool gles2_render_scene_to_dmabuf(const Scene_Command_Buffer *command_buffer, const Wayland_Dmabuf_Buffer *buffer) {
    return gles2_render_scene_to_dmabuf_scaled(command_buffer, buffer->width, buffer->height, buffer);
}

static bool gles2_wait_sync_file(int sync_file_descriptor) {
#ifdef EGL_SYNC_NATIVE_FENCE_ANDROID
    Gles2_Renderer_State *state = gles2_state;

    if (state == NULL || sync_file_descriptor < 0) return false;
    if (state->create_egl_sync == NULL || state->destroy_egl_sync == NULL) return false;

    int duplicated_descriptor = dup(sync_file_descriptor);

    if (duplicated_descriptor < 0) return false;

    const EGLint sync_attributes[] = {
        EGL_SYNC_NATIVE_FENCE_FD_ANDROID, duplicated_descriptor,
        EGL_NONE,
    };
    EGLSyncKHR sync_object = state->create_egl_sync(state->egl_display, EGL_SYNC_NATIVE_FENCE_ANDROID, sync_attributes);

    if (sync_object == EGL_NO_SYNC_KHR) {
        close(duplicated_descriptor);
        return false;
    }

    bool waited = false;

    if (state->wait_egl_sync != NULL && state->wait_egl_sync(state->egl_display, sync_object, 0) == EGL_TRUE) {
        waited = true;
    } else if (state->client_wait_egl_sync != NULL) {
        EGLint wait_result = state->client_wait_egl_sync(state->egl_display, sync_object, 0, EGL_FOREVER_KHR);
        waited             = (wait_result == EGL_CONDITION_SATISFIED_KHR);
    }

    state->destroy_egl_sync(state->egl_display, sync_object);
    return waited;
#else
    UNUSED(sync_file_descriptor);
    return false;
#endif
}

static int gles2_create_release_sync_file(void) {
#ifdef EGL_SYNC_NATIVE_FENCE_ANDROID
    Gles2_Renderer_State *state = gles2_state;

    if (state == NULL) return -1;
    if (state->create_egl_sync == NULL || state->destroy_egl_sync == NULL || state->duplicate_native_fence_file_descriptor == NULL) {
        return -1;
    }

    const EGLint sync_attributes[] = {
        EGL_SYNC_NATIVE_FENCE_FD_ANDROID, EGL_NO_NATIVE_FENCE_FD_ANDROID,
        EGL_NONE,
    };
    EGLSyncKHR sync_object = state->create_egl_sync(state->egl_display, EGL_SYNC_NATIVE_FENCE_ANDROID, sync_attributes);

    if (sync_object == EGL_NO_SYNC_KHR) {
        return -1;
    }

    glFlush();
    int native_fence_descriptor = state->duplicate_native_fence_file_descriptor(state->egl_display, sync_object);
    state->destroy_egl_sync(state->egl_display, sync_object);

    if (native_fence_descriptor == EGL_NO_NATIVE_FENCE_FD_ANDROID) {
        return -1;
    }

    return native_fence_descriptor;
#else
    return -1;
#endif
}

static const Renderer gles2_renderer = {
    .name                     = "gles2",
    .initialize               = gles2_initialize,
    .shutdown                 = gles2_shutdown,
    .upload_shm_texture       = gles2_upload_shm_texture,
    .import_dmabuf_texture    = gles2_import_dmabuf_texture,
    .destroy_texture          = gles2_destroy_texture,
    .query_dmabuf_formats     = gles2_query_dmabuf_formats,
    .get_drm_render_node_path = gles2_get_drm_render_node_path,
    .render_scene                   = gles2_render_scene,
    .render_scene_scaled            = gles2_render_scene_scaled,
    .render_scene_to_shm            = gles2_render_scene_to_shm,
    .render_scene_to_shm_scaled     = gles2_render_scene_to_shm_scaled,
    .render_scene_to_dmabuf         = gles2_render_scene_to_dmabuf,
    .render_scene_to_dmabuf_scaled  = gles2_render_scene_to_dmabuf_scaled,
    .wait_sync_file           = gles2_wait_sync_file,
    .create_release_sync_file = gles2_create_release_sync_file,
};
