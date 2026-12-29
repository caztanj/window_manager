#ifndef WAYLAND_TYPES_INCLUDED
#define WAYLAND_TYPES_INCLUDED

#include <wayland-server-core.h>
#include <wayland-server-protocol.h>
#include <xkbcommon/xkbcommon.h>

#include "xdg-shell-server-protocol.h"
#include "linux-dmabuf-v1-server-protocol.h"
#include "xdg-decoration-unstable-v1-server-protocol.h"

#define MAXIMUM_DMABUF_PLANES 4

typedef struct dmabuf_format_modifier {
    u32 format;
    u64 modifier;
    bool external_only;
} Dmabuf_Format_Modifier;

ARRAY_OF(Dmabuf_Format_Modifier, dmabuf_format_modifier, Dmabuf_Format_Modifier)

typedef struct renderer_texture {
    u32 texture_id;
    u32 target;
    int width;
    int height;
    bool y_inverted;
    bool swap_red_blue;
    bool force_opaque;
    void *egl_image;
    bool valid;
} Renderer_Texture;

typedef enum {
    WAYLAND_SURFACE_ROLE_NONE = 0,
    WAYLAND_SURFACE_ROLE_XDG_TOPLEVEL,
    WAYLAND_SURFACE_ROLE_XDG_POPUP,
    WAYLAND_SURFACE_ROLE_SUBSURFACE,
    WAYLAND_SURFACE_ROLE_CURSOR,
} Wayland_Surface_Role;

struct wayland_dmabuf_buffer {
    struct wl_resource *resource;
    int width;
    int height;
    u32 format;
    u32 flags;
    int plane_count;
    int file_descriptors[MAXIMUM_DMABUF_PLANES];
    u32 offsets[MAXIMUM_DMABUF_PLANES];
    u32 strides[MAXIMUM_DMABUF_PLANES];
    u64 modifiers[MAXIMUM_DMABUF_PLANES];
    bool has_plane[MAXIMUM_DMABUF_PLANES];
};

typedef struct wayland_dmabuf_params {
    struct wl_resource *resource;
    bool used;
    int file_descriptors[MAXIMUM_DMABUF_PLANES];
    u32 offsets[MAXIMUM_DMABUF_PLANES];
    u32 strides[MAXIMUM_DMABUF_PLANES];
    u64 modifiers[MAXIMUM_DMABUF_PLANES];
    bool has_plane[MAXIMUM_DMABUF_PLANES];
} Wayland_Dmabuf_Params;

typedef struct wayland_frame_callback {
    struct wl_list link;
    struct wl_resource *resource;
} Wayland_Frame_Callback;

typedef struct wayland_region {
    struct wl_resource *resource;
    bool has_bounds;
    Rectangle_Integer bounds;
} Wayland_Region;

typedef struct wayland_surface_state {
    struct wl_resource *buffer_resource;
    struct wl_listener buffer_destroy_listener;
    bool has_buffer_destroy_listener;
    bool has_new_buffer;
    int buffer_x;
    int buffer_y;
    int buffer_scale;
    u32 buffer_transform;
    bool has_damage;
    struct wl_list frame_callbacks;
} Wayland_Surface_State;

typedef struct wayland_subsurface {
    struct wl_list link;
    struct wl_resource *resource;
    Wayland_Surface *surface;
    Wayland_Surface *parent;
    int position_x;
    int position_y;
    int pending_position_x;
    int pending_position_y;
    bool synchronized;
} Wayland_Subsurface;

struct wayland_surface {
    struct wl_list link;
    struct wl_resource *resource;

    Wayland_Surface_Role role;
    void *role_object;

    Wayland_Surface_State pending;
    struct wl_resource *current_buffer_resource;
    struct wl_listener current_buffer_destroy_listener;
    bool has_current_buffer_destroy_listener;
    bool current_buffer_is_dmabuf;

    Renderer_Texture texture;
    int width;
    int height;
    int buffer_scale;
    bool mapped;

    struct wl_list pending_frame_callbacks;
    struct wl_list active_frame_callbacks;

    struct wl_list subsurfaces;
    Wayland_Subsurface *subsurface_data;

    bool has_window_geometry;
    Rectangle_Integer window_geometry;
};

typedef struct wayland_xdg_positioner {
    struct wl_resource *resource;
    int width;
    int height;
    Rectangle_Integer anchor_rectangle;
    u32 anchor;
    u32 gravity;
    u32 constraint_adjustment;
    int offset_x;
    int offset_y;
} Wayland_Xdg_Positioner;

typedef struct wayland_xdg_client {
    struct wl_resource *resource;
    struct wl_list link;
} Wayland_Xdg_Client;

struct wayland_xdg_surface {
    struct wl_list link;
    struct wl_resource *resource;
    struct wl_resource *wm_base_resource;
    Wayland_Surface *surface;

    bool configured;
    bool initial_commit_done;
    u32 last_configure_serial;
    u32 pending_configure_serial;
    bool has_window_geometry;
    Rectangle_Integer window_geometry;

    Wayland_Xdg_Toplevel *toplevel;
    Wayland_Xdg_Popup *popup;
};

struct wayland_xdg_toplevel {
    struct wl_list link;
    struct wl_resource *resource;
    struct wl_resource *decoration_resource;
    Wayland_Xdg_Surface *xdg_surface;
    Managed_Window *window;

    char title[256];
    char application_id[256];

    int minimum_width;
    int minimum_height;
    int maximum_width;
    int maximum_height;

    bool requested_fullscreen;
    bool requested_maximized;

    int last_configured_width;
    int last_configured_height;
    u32 last_configured_states;
};

struct wayland_xdg_popup {
    struct wl_list link;
    struct wl_resource *resource;
    Wayland_Xdg_Surface *xdg_surface;
    Wayland_Xdg_Surface *parent_xdg_surface;

    Rectangle_Integer geometry;
    bool mapped;
    bool grabbed;
};

typedef struct wayland_keyboard_client {
    struct wl_list link;
    struct wl_resource *resource;
} Wayland_Keyboard_Client;

typedef struct wayland_pointer_client {
    struct wl_list link;
    struct wl_resource *resource;
} Wayland_Pointer_Client;

typedef struct wayland_data_source {
    struct wl_list link;
    struct wl_resource *resource;
    Array_String mime_types;
} Wayland_Data_Source;

typedef struct wayland_data_device {
    struct wl_list link;
    struct wl_resource *resource;
} Wayland_Data_Device;

typedef struct wayland_data_offer {
    struct wl_resource *resource;
    Wayland_Data_Source *source;
    bool source_valid;
} Wayland_Data_Offer;

struct wayland_state {
    struct wl_display *display;
    struct wl_event_loop *event_loop;
    struct wl_event_source *clock_timer_source;
    char socket_name[108];

    struct wl_global *compositor_global;
    struct wl_global *subcompositor_global;
    struct wl_global *xdg_wm_base_global;
    struct wl_global *xdg_decoration_global;
    struct wl_global *dmabuf_global;
    struct wl_global *seat_global;
    struct wl_global *data_device_manager_global;

    struct wl_list surfaces;
    struct wl_list xdg_surfaces;
    struct wl_list xdg_toplevels;
    struct wl_list xdg_popups;
    struct wl_list keyboard_clients;
    struct wl_list pointer_clients;
    struct wl_list data_devices;
    struct wl_list data_sources;

    struct xkb_context *xkb_context;
    struct xkb_keymap *xkb_keymap;
    struct xkb_state *xkb_state;
    int keymap_file_descriptor;
    size_t keymap_size;

    Wayland_Surface *keyboard_focus;
    Wayland_Surface *pointer_focus;
    Wayland_Surface *cursor_surface;
    int cursor_hotspot_x;
    int cursor_hotspot_y;

    Wayland_Data_Source *selection_source;

    Array_Dmabuf_Format_Modifier dmabuf_formats;
    int dmabuf_format_table_file_descriptor;
    size_t dmabuf_format_table_size;
    u64 dmabuf_main_device_id;

    bool initialized;
    bool dmabuf_initialized;
};

#define wayland_state (active_window_manager_context->wayland_module_state)

static inline u32 wayland_next_serial(void) {
    if (wayland_state->display == NULL) return 1;

    return wl_display_next_serial(wayland_state->display);
}

#endif
