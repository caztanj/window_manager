typedef bool (*Renderer_Initialize_Procedure)(void *egl_display, void *egl_context);
typedef void (*Renderer_Shutdown_Procedure)(void);
typedef bool (*Renderer_Upload_Shm_Texture_Procedure)(Renderer_Texture *texture, const void *pixels, int width, int height, int stride, u32 wayland_shm_format);
typedef bool (*Renderer_Import_Dmabuf_Texture_Procedure)(Renderer_Texture *texture, const Wayland_Dmabuf_Buffer *buffer);
typedef void (*Renderer_Destroy_Texture_Procedure)(Renderer_Texture *texture);
typedef void (*Renderer_Query_Dmabuf_Formats_Procedure)(Array_Dmabuf_Format_Modifier *output_formats);
typedef const char *(*Renderer_Get_Drm_Render_Node_Path_Procedure)(void);
typedef void (*Renderer_Render_Scene_Procedure)(const Scene_Command_Buffer *command_buffer, int viewport_width, int viewport_height);
typedef void (*Renderer_Render_Scene_Scaled_Procedure)(const Scene_Command_Buffer *command_buffer, int logical_width, int logical_height, int framebuffer_width, int framebuffer_height);
typedef bool (*Renderer_Render_Scene_To_Shm_Procedure)(const Scene_Command_Buffer *command_buffer, void *pixels, int width, int height, int stride, u32 wayland_shm_format);
typedef bool (*Renderer_Render_Scene_To_Shm_Scaled_Procedure)(const Scene_Command_Buffer *command_buffer, int logical_width, int logical_height, void *pixels, int width, int height, int stride, u32 wayland_shm_format);
typedef bool (*Renderer_Render_Scene_To_Dmabuf_Procedure)(const Scene_Command_Buffer *command_buffer, const Wayland_Dmabuf_Buffer *buffer);
typedef bool (*Renderer_Render_Scene_To_Dmabuf_Scaled_Procedure)(const Scene_Command_Buffer *command_buffer, int logical_width, int logical_height, const Wayland_Dmabuf_Buffer *buffer);
typedef bool (*Renderer_Wait_Sync_File_Procedure)(int sync_file_descriptor);
typedef int (*Renderer_Create_Release_Sync_File_Procedure)(void);

struct renderer {
    const char *name;
    Renderer_Initialize_Procedure initialize;
    Renderer_Shutdown_Procedure shutdown;
    Renderer_Upload_Shm_Texture_Procedure upload_shm_texture;
    Renderer_Import_Dmabuf_Texture_Procedure import_dmabuf_texture;
    Renderer_Destroy_Texture_Procedure destroy_texture;
    Renderer_Query_Dmabuf_Formats_Procedure query_dmabuf_formats;
    Renderer_Get_Drm_Render_Node_Path_Procedure get_drm_render_node_path;
    Renderer_Render_Scene_Procedure render_scene;
    Renderer_Render_Scene_Scaled_Procedure render_scene_scaled;
    Renderer_Render_Scene_To_Shm_Procedure render_scene_to_shm;
    Renderer_Render_Scene_To_Shm_Scaled_Procedure render_scene_to_shm_scaled;
    Renderer_Render_Scene_To_Dmabuf_Procedure render_scene_to_dmabuf;
    Renderer_Render_Scene_To_Dmabuf_Scaled_Procedure render_scene_to_dmabuf_scaled;
    Renderer_Wait_Sync_File_Procedure wait_sync_file;
    Renderer_Create_Release_Sync_File_Procedure create_release_sync_file;
};

struct renderer_state {
    const Renderer *active_renderer;
    void *backend_data;
};

#define active_renderer (active_window_manager_context->renderer_module_state->active_renderer)

bool renderer_initialize(const Renderer *renderer, void *egl_display, void *egl_context) {
    if (renderer == NULL) return false;

    active_renderer = renderer;

    if (renderer->initialize != NULL && !renderer->initialize(egl_display, egl_context)) {
        active_renderer = NULL;
        return false;
    }

    return true;
}

void renderer_shutdown(void) {
    if (active_renderer != NULL && active_renderer->shutdown != NULL) {
        active_renderer->shutdown();
    }

    active_renderer = NULL;
}

bool renderer_upload_shm_texture(Renderer_Texture *texture, const void *pixels, int width, int height, int stride, u32 wayland_shm_format) {
    if (active_renderer == NULL || active_renderer->upload_shm_texture == NULL) return false;

    return active_renderer->upload_shm_texture(texture, pixels, width, height, stride, wayland_shm_format);
}

bool renderer_import_dmabuf_texture(Renderer_Texture *texture, const Wayland_Dmabuf_Buffer *buffer) {
    if (active_renderer == NULL || active_renderer->import_dmabuf_texture == NULL) return false;

    return active_renderer->import_dmabuf_texture(texture, buffer);
}

void renderer_destroy_texture(Renderer_Texture *texture) {
    if (texture == NULL) return;

    if (active_renderer != NULL && active_renderer->destroy_texture != NULL) {
        active_renderer->destroy_texture(texture);
    }

    *texture = (Renderer_Texture) { 0 };
}

void renderer_query_dmabuf_formats(Array_Dmabuf_Format_Modifier *output_formats) {
    if (output_formats == NULL) return;

    if (active_renderer != NULL && active_renderer->query_dmabuf_formats != NULL) {
        active_renderer->query_dmabuf_formats(output_formats);
    }
}

const char *renderer_get_drm_render_node_path(void) {
    if (active_renderer != NULL && active_renderer->get_drm_render_node_path != NULL) {
        return active_renderer->get_drm_render_node_path();
    }

    return NULL;
}

void renderer_render_scene(const Scene_Command_Buffer *command_buffer, int viewport_width, int viewport_height) {
    if (active_renderer == NULL || active_renderer->render_scene == NULL) return;

    active_renderer->render_scene(command_buffer, viewport_width, viewport_height);
}

void renderer_render_scene_scaled(const Scene_Command_Buffer *command_buffer, int logical_width, int logical_height, int framebuffer_width, int framebuffer_height) {
    if (active_renderer == NULL) return;

    if (active_renderer->render_scene_scaled != NULL) {
        active_renderer->render_scene_scaled(command_buffer, logical_width, logical_height, framebuffer_width, framebuffer_height);
        return;
    }

    if (active_renderer->render_scene != NULL) {
        active_renderer->render_scene(command_buffer, framebuffer_width, framebuffer_height);
    }
}

bool renderer_render_scene_to_shm(const Scene_Command_Buffer *command_buffer, void *pixels, int width, int height, int stride, u32 wayland_shm_format) {
    if (active_renderer == NULL || active_renderer->render_scene_to_shm == NULL) return false;

    return active_renderer->render_scene_to_shm(command_buffer, pixels, width, height, stride, wayland_shm_format);
}

bool renderer_render_scene_to_shm_scaled(const Scene_Command_Buffer *command_buffer, int logical_width, int logical_height, void *pixels, int width, int height, int stride, u32 wayland_shm_format) {
    if (active_renderer == NULL) return false;

    if (active_renderer->render_scene_to_shm_scaled != NULL) {
        return active_renderer->render_scene_to_shm_scaled(command_buffer, logical_width, logical_height, pixels, width, height, stride, wayland_shm_format);
    }

    if (active_renderer->render_scene_to_shm != NULL) {
        return active_renderer->render_scene_to_shm(command_buffer, pixels, width, height, stride, wayland_shm_format);
    }

    return false;
}

bool renderer_render_scene_to_dmabuf(const Scene_Command_Buffer *command_buffer, const Wayland_Dmabuf_Buffer *buffer) {
    if (active_renderer == NULL || active_renderer->render_scene_to_dmabuf == NULL) return false;

    return active_renderer->render_scene_to_dmabuf(command_buffer, buffer);
}

bool renderer_render_scene_to_dmabuf_scaled(const Scene_Command_Buffer *command_buffer, int logical_width, int logical_height, const Wayland_Dmabuf_Buffer *buffer) {
    if (active_renderer == NULL) return false;

    if (active_renderer->render_scene_to_dmabuf_scaled != NULL) {
        return active_renderer->render_scene_to_dmabuf_scaled(command_buffer, logical_width, logical_height, buffer);
    }

    if (active_renderer->render_scene_to_dmabuf != NULL) {
        return active_renderer->render_scene_to_dmabuf(command_buffer, buffer);
    }

    return false;
}

bool renderer_wait_sync_file(int sync_file_descriptor) {
    if (active_renderer == NULL || active_renderer->wait_sync_file == NULL || sync_file_descriptor < 0) return false;

    return active_renderer->wait_sync_file(sync_file_descriptor);
}

int renderer_create_release_sync_file(void) {
    if (active_renderer == NULL || active_renderer->create_release_sync_file == NULL) return -1;

    return active_renderer->create_release_sync_file();
}
