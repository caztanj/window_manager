#if defined(__linux__)
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#elif defined(__OpenBSD__)
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#ifndef _BSD_SOURCE
#define _BSD_SOURCE
#endif
#elif defined(__FreeBSD__) || defined(__NetBSD__) || defined(__DragonFly__)
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#ifndef __BSD_VISIBLE
#define __BSD_VISIBLE 1
#endif
#elif defined(__APPLE__)
#ifndef _DARWIN_C_SOURCE
#define _DARWIN_C_SOURCE
#endif
#endif

#if !defined(WINDOW_MANAGER_ENABLE_NESTED_WAYLAND_BACKEND) && \
    !defined(WINDOW_MANAGER_ENABLE_DRM_KMS_BACKEND) && \
    !defined(WINDOW_MANAGER_NO_DEFAULT_BACKENDS)
#if defined(__linux__) || defined(__OpenBSD__) || defined(__FreeBSD__) || defined(__NetBSD__) || defined(__DragonFly__)
#define WINDOW_MANAGER_ENABLE_NESTED_WAYLAND_BACKEND 1
#define WINDOW_MANAGER_ENABLE_DRM_KMS_BACKEND 1
#if defined(__linux__) && !defined(WINDOW_MANAGER_ENABLE_UDEV)
#define WINDOW_MANAGER_ENABLE_UDEV 1
#endif
#endif
#endif

#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define UNUSED(value) ((void)(value))
#define UNREACHABLE   do { assert(false); abort(); } while (0)
#define UNIMPLEMENTED do { assert(false); abort(); } while (0)

#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))

#ifndef WINDOW_MANAGER_VERSION
#define WINDOW_MANAGER_VERSION "0.1.0"
#endif

#define u8  uint8_t
#define u16 uint16_t
#define u32 uint32_t
#define u64 uint64_t

#define s8  int8_t
#define s16 int16_t
#define s32 int32_t
#define s64 int64_t

#define float32 float
#define float64 double

typedef struct window_manager_context Window_Manager_Context;

typedef struct temporary_storage Temporary_Storage;
typedef struct settings_state Settings_State;
typedef struct wayland_state Wayland_State;
typedef struct window_state Window_State;
typedef struct input_state Input_State;
typedef struct scene_state Scene_State;
typedef struct lock_state Lock_State;
typedef struct launcher_state Launcher_State;
typedef struct actions_state Actions_State;
typedef struct renderer_state Renderer_State;
typedef struct backend_state Backend_State;

typedef struct renderer Renderer;
typedef struct display_backend Display_Backend;
typedef struct output Output;
typedef struct managed_window Managed_Window;
typedef struct scene_command_buffer Scene_Command_Buffer;
typedef struct bar_font_atlas Bar_Font_Atlas;
typedef struct wayland_surface Wayland_Surface;
typedef struct wayland_xdg_surface Wayland_Xdg_Surface;
typedef struct wayland_xdg_toplevel Wayland_Xdg_Toplevel;
typedef struct wayland_xdg_popup Wayland_Xdg_Popup;
typedef struct wayland_dmabuf_buffer Wayland_Dmabuf_Buffer;
typedef struct wayland_single_pixel_buffer Wayland_Single_Pixel_Buffer;
typedef struct wayland_tablet Wayland_Tablet;
typedef struct wayland_tablet_tool Wayland_Tablet_Tool;
typedef struct wayland_tablet_pad Wayland_Tablet_Pad;
typedef struct wayland_tablet_pad_group Wayland_Tablet_Pad_Group;
typedef struct wayland_drm_lease_connector Wayland_Drm_Lease_Connector;
typedef struct wayland_drm_lease Wayland_Drm_Lease;
typedef struct wayland_drm_syncobj_timeline Wayland_Drm_Syncobj_Timeline;
typedef struct wayland_drm_syncobj_surface Wayland_Drm_Syncobj_Surface;
typedef struct wayland_session_lock Wayland_Session_Lock;
typedef struct wayland_session_lock_surface Wayland_Session_Lock_Surface;
typedef struct wayland_xwayland_surface Wayland_Xwayland_Surface;
typedef struct xwayland_window Xwayland_Window;

struct window_manager_context {
    bool should_quit;

    Temporary_Storage *temporary_storage;
    Settings_State *settings_module_state;
    Wayland_State *wayland_module_state;
    Window_State *window_module_state;
    Input_State *input_module_state;
    Scene_State *scene_module_state;
    Lock_State *lock_module_state;
    Launcher_State *launcher_module_state;
    Actions_State *actions_module_state;
    Renderer_State *renderer_module_state;
    Backend_State *backend_module_state;
};

static _Thread_local Window_Manager_Context *active_window_manager_context = NULL;

#define quit (active_window_manager_context->should_quit)

#include "allocator.c"
#include "array.c"
#include "string.c"
#include "math.c"
#include "platform/platform.c"
#include "file.c"

#include "wm/settings.c"
#include "wayland/wayland_types.c"
#include "renderers/renderer.c"
#include "backends/backend.c"

bool lock_screen_is_locked(void);
void lock_screen_emit_to_scene(Output *output, Scene_Command_Buffer *output_buffer);
bool wayland_session_lock_is_locked(void);
bool session_is_locked(void);
void wayland_session_lock_emit_to_scene(Output *output, Scene_Command_Buffer *output_buffer);
bool wayland_session_lock_surface_belongs_to_active_lock(const Wayland_Surface *surface);
Wayland_Surface *wayland_session_lock_get_root_surface(Wayland_Surface *surface);
Wayland_Surface *wayland_session_lock_get_mapped_surface_for_output(Output *output);
bool wayland_session_lock_is_lock_client(struct wl_client *client);
void wayland_session_lock_ensure_keyboard_focus(void);
void wayland_session_lock_handle_output_resized(Output *output);
void wayland_session_lock_handle_output_removed(Output *output);
void wayland_session_lock_notify_output_presented(Output *output);
u32 wayland_content_type_resolve_for_output(Output *output);
bool wayland_tearing_control_resolve_for_output(Output *output);
void wayland_fractional_scale_send_preferred_scale(Wayland_Surface *surface, Output *output);
void wayland_fractional_scale_handle_surface_destroy(Wayland_Surface *surface);
void wayland_fractional_scale_notify_output_scale_changed(Output *output);
void wayland_idle_notify_activity(void);
void wayland_idle_notify_set_inhibited(bool inhibited);
bool wayland_idle_notify_is_inhibited(void);
void wayland_foreign_toplevel_notify_mapped(Managed_Window *window);
void wayland_foreign_toplevel_notify_title_changed(Managed_Window *window);
void wayland_foreign_toplevel_notify_application_id_changed(Managed_Window *window);
void wayland_foreign_toplevel_notify_closed(Managed_Window *window);
void wayland_image_capture_source_handle_output_removed(Output *output);
void wayland_image_capture_source_handle_window_closed(Managed_Window *window);
void wayland_image_copy_capture_handle_output_removed(Output *output);
void wayland_image_copy_capture_handle_output_resized(Output *output);
void wayland_image_copy_capture_handle_output_frame(Output *output);
void wayland_image_copy_capture_handle_window_closed(Managed_Window *window);
void wayland_image_copy_capture_handle_surface_committed(Wayland_Surface *surface);
void wayland_image_copy_capture_handle_cursor_changed(void);
void wayland_image_copy_capture_mark_all_dirty(void);
void wayland_cursor_shape_emit_to_scene(Scene_Command_Buffer *output_buffer, u32 shape, float32 cursor_x, float32 cursor_y);
bool wayland_cursor_shape_get_capture_info(u32 shape, int *output_width, int *output_height, int *output_hotspot_x, int *output_hotspot_y);
bool wayland_seat_pointer_serial_is_valid_for_client(struct wl_client *client, u32 serial);
bool wayland_tablet_tool_apply_cursor_shape(struct wl_client *client, Wayland_Tablet_Tool *tool, u32 serial, u32 shape);
bool wayland_xwayland_surface_handle_commit(Wayland_Surface *surface, Wayland_Surface_State *state);
void wayland_xwayland_surface_handle_surface_destroy(Wayland_Surface *surface);
bool wayland_xwayland_shell_client_is_allowed(const struct wl_client *client);
void wayland_xwayland_shell_set_allowed_client(struct wl_client *client);
const Wayland_Security_Context_Client *wayland_security_context_lookup_client(const struct wl_client *client);
bool wayland_security_context_client_is_sandboxed(const struct wl_client *client);
bool wayland_security_context_initialize(void);
void wayland_security_context_shutdown(void);
uint32_t wayland_seat_supported_version(void);
void wayland_seat_bind_for_transient_seat(struct wl_client *client, Wayland_Transient_Seat *transient_seat, uint32_t version, uint32_t identifier);
void wayland_transient_seat_set_capabilities(Wayland_Transient_Seat *transient_seat, u32 capabilities);
bool wayland_transient_seat_initialize(void);
void wayland_transient_seat_shutdown(void);
bool wayland_toplevel_drag_is_active(const Wayland_Xdg_Toplevel_Drag *drag);
Managed_Window *wayland_toplevel_drag_get_active_window(void);
void wayland_toplevel_drag_handle_drag_started(Wayland_Data_Source *source);
void wayland_toplevel_drag_handle_motion(float64 pointer_x, float64 pointer_y);
void wayland_toplevel_drag_handle_drag_ended(Wayland_Data_Source *source, bool drop_accepted);
void wayland_toplevel_drag_handle_data_source_destroyed(Wayland_Data_Source *source);
void wayland_toplevel_drag_handle_window_mapped(Managed_Window *window);
void wayland_toplevel_drag_handle_window_unmapped(Managed_Window *window);
void wayland_toplevel_drag_handle_toplevel_destroyed(Wayland_Xdg_Toplevel *toplevel);
bool wayland_toplevel_drag_initialize(void);
void wayland_toplevel_drag_shutdown(void);
void wayland_toplevel_icon_data_release(Wayland_Xdg_Toplevel_Icon_Data *icon_data);
void wayland_toplevel_icon_commit_for_toplevel(Wayland_Xdg_Toplevel *toplevel);
void wayland_toplevel_icon_clear_for_toplevel(Wayland_Xdg_Toplevel *toplevel);
const Wayland_Xdg_Toplevel_Icon_Data *wayland_toplevel_icon_get_for_window(const Managed_Window *window);
const Wayland_Xdg_Toplevel_Icon_Buffer *wayland_toplevel_icon_select_best_buffer(const Wayland_Xdg_Toplevel_Icon_Data *icon_data, int preferred_logical_size, int preferred_scale);
bool wayland_toplevel_icon_initialize(void);
void wayland_toplevel_icon_shutdown(void);
bool xwayland_initialize(void);
void xwayland_shutdown(void);
const char *xwayland_get_display_name(void);
void xwayland_handle_surface_serial_committed(Wayland_Surface *surface, u64 serial);
void xwayland_handle_surface_committed(Wayland_Surface *surface);
void xwayland_handle_surface_destroyed(Wayland_Surface *surface);
void xwayland_window_configure(Xwayland_Window *xwayland_window, Rectangle_Integer geometry, bool force);
void xwayland_window_set_focused(Xwayland_Window *xwayland_window);
void xwayland_clear_focus(void);
void xwayland_window_request_close(Xwayland_Window *xwayland_window);
void xwayland_window_update_fullscreen_state(Xwayland_Window *xwayland_window, bool fullscreen);
void xwayland_window_update_maximized_state(Xwayland_Window *xwayland_window, bool maximized);
void xwayland_emit_override_redirect_to_scene(Scene_Command_Buffer *output_buffer);
Wayland_Surface *xwayland_find_override_redirect_surface_at(float64 x, float64 y, float64 *output_surface_x, float64 *output_surface_y);
bool xwayland_find_override_redirect_surface_origin(const Wayland_Surface *target, float64 *output_draw_x, float64 *output_draw_y);
const char *window_get_title(const Managed_Window *window);
const char *window_get_application_id(const Managed_Window *window);
Managed_Window *window_create_xwayland(Xwayland_Window *xwayland_window, Wayland_Surface *surface);
void window_send_configure(Managed_Window *window, bool activated, bool force);
bool launcher_is_open(void);
void launcher_close(void);
void launcher_emit_to_scene(Output *output, Scene_Command_Buffer *output_buffer);
bool launcher_update_scroll_animation(float64 delta_seconds);

#include "wm/fuzzy.c"
#include "wm/window.c"
#include "wm/layout.c"
#include "wm/scene.c"
#include "wm/bar.c"
#include "wm/actions.c"
#include "wm/lock.c"
#include "wm/launcher.c"
#include "wm/input.c"

#include "wayland/wayland_dmabuf.c"
#include "wayland/wayland_single_pixel_buffer.c"
#include "wayland/wayland_compositor.c"
#include "wayland/wayland_xdg_shell.c"
#include "wayland/wayland_seat.c"
#include "wayland/wayland_output.c"
#include "wayland/wayland_presentation.c"
#include "wayland/wayland_viewporter.c"
#include "wayland/wayland_fractional_scale.c"
#include "wayland/wayland_content_type.c"
#include "wayland/wayland_tearing_control.c"
#include "wayland/wayland_tablet.c"
#include "wayland/wayland_cursor_shape.c"
#include "wayland/wayland_activation.c"
#include "wayland/wayland_drm_lease.c"
#include "wayland/wayland_drm_syncobj.c"
#include "wayland/wayland_session_lock.c"
#include "wayland/wayland_idle_notify.c"
#include "wayland/wayland_foreign_toplevel.c"
#include "wayland/wayland_image_capture_source.c"
#include "wayland/wayland_image_copy_capture.c"
#include "wayland/wayland_security_context.c"
#include "wayland/wayland_transient_seat.c"
#include "wayland/wayland_toplevel_drag.c"
#include "wayland/wayland_toplevel_icon.c"
#include "wayland/wayland_xwayland_shell.c"
#include "wayland/wayland_xwayland.c"
#include "wayland/wayland_server.c"

#include "renderers/gles2.c"

#if defined(WINDOW_MANAGER_ENABLE_NESTED_WAYLAND_BACKEND)
#include "backends/nested_wayland.c"
#endif

#if defined(WINDOW_MANAGER_ENABLE_DRM_KMS_BACKEND)
#include "backends/drm_kms.c"
#endif

Window_Manager_Context *window_manager_context_create_internal(void) {
    Window_Manager_Context *context = calloc(1, sizeof(Window_Manager_Context));

    if (context == NULL) return NULL;

    context->temporary_storage = calloc(1, sizeof(Temporary_Storage));
    context->settings_module_state = calloc(1, sizeof(Settings_State));
    context->wayland_module_state  = calloc(1, sizeof(Wayland_State));
    context->window_module_state   = calloc(1, sizeof(Window_State));
    context->input_module_state    = calloc(1, sizeof(Input_State));
    context->scene_module_state    = calloc(1, sizeof(Scene_State));
    context->lock_module_state     = calloc(1, sizeof(Lock_State));
    context->launcher_module_state = calloc(1, sizeof(Launcher_State));
    context->actions_module_state  = calloc(1, sizeof(Actions_State));
    context->renderer_module_state = calloc(1, sizeof(Renderer_State));
    context->backend_module_state  = calloc(1, sizeof(Backend_State));

    if (context->temporary_storage == NULL || context->settings_module_state == NULL ||
        context->wayland_module_state == NULL || context->window_module_state == NULL ||
        context->input_module_state == NULL || context->scene_module_state == NULL ||
        context->lock_module_state == NULL || context->launcher_module_state == NULL ||
        context->actions_module_state == NULL || context->renderer_module_state == NULL ||
        context->backend_module_state == NULL) {
        free(context->temporary_storage);
        free(context->settings_module_state);
        free(context->wayland_module_state);
        free(context->window_module_state);
        free(context->input_module_state);
        free(context->scene_module_state);
        free(context->lock_module_state);
        free(context->launcher_module_state);
        free(context->actions_module_state);
        free(context->renderer_module_state);
        free(context->backend_module_state);
        free(context);
        return NULL;
    }

    *context->temporary_storage = create_temporary_storage(DEFAULT_TEMPORARY_STORAGE_SIZE);

    Window_Manager_Context *previous_context = active_window_manager_context;
    active_window_manager_context            = context;

    settings_initialize_defaults();
    window_state_initialize();
    lock_state_initialize();
    launcher_state_initialize();
    actions_state_initialize();
    input_state_initialize();
    scene_state_initialize();
    backend_state_initialize();

    active_window_manager_context = previous_context;

    return context;
}

void window_manager_context_destroy_internal(Window_Manager_Context *context) {
    if (context == NULL) return;

    Window_Manager_Context *previous_context      = active_window_manager_context;
    Temporary_Storage *previous_temporary_storage = thread_temporary_storage;

    active_window_manager_context = context;
    thread_temporary_storage      = context->temporary_storage;

    launcher_state_shutdown();
    lock_state_shutdown();
    wayland_server_shutdown();
    bar_shutdown();
    renderer_shutdown();
    backend_shutdown();
    input_state_shutdown();
    actions_state_shutdown();
    window_state_shutdown();
    scene_state_shutdown();
    backend_state_shutdown();
    settings_shutdown();

    destroy_temporary_storage(context->temporary_storage);

    free(context->temporary_storage);
    free(context->settings_module_state);
    free(context->wayland_module_state);
    free(context->window_module_state);
    free(context->input_module_state);
    free(context->scene_module_state);
    free(context->lock_module_state);
    free(context->launcher_module_state);
    free(context->actions_module_state);
    free(context->renderer_module_state);
    free(context->backend_module_state);
    free(context);

    active_window_manager_context = previous_context;
    thread_temporary_storage      = previous_temporary_storage;
}
