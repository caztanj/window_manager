#ifndef WAYLAND_TYPES_INCLUDED
#define WAYLAND_TYPES_INCLUDED

#include <wayland-server-core.h>
#include <wayland-server-protocol.h>
#include <xkbcommon/xkbcommon.h>

#include "xdg-shell-server-protocol.h"
#include "linux-dmabuf-v1-server-protocol.h"
#include "xdg-decoration-unstable-v1-server-protocol.h"
#include "presentation-time-server-protocol.h"
#include "viewporter-server-protocol.h"

#define MAXIMUM_DMABUF_PLANES 4
#define MAXIMUM_PENDING_XDG_CONFIGURES 64
#define MAXIMUM_RECENT_INPUT_SERIALS 16
#define MAXIMUM_REGION_RECTANGLES 32
#define MAXIMUM_PRESSED_KEYS 64
#define MAXIMUM_TOUCH_POINTS 16

typedef struct wayland_input_serial_entry {
    u32 serial;
    struct wl_client *client;
    bool is_pointer_button;
} Wayland_Input_Serial_Entry;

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
    WAYLAND_SURFACE_ROLE_DND_ICON,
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

typedef struct wayland_presentation_feedback {
    struct wl_list link;
    struct wl_resource *resource;
} Wayland_Presentation_Feedback;

typedef struct wayland_viewport {
    struct wl_resource *resource;
    Wayland_Surface *surface;
} Wayland_Viewport;

typedef struct wayland_region_data {
    Rectangle_Integer rectangles[MAXIMUM_REGION_RECTANGLES];
    int rectangle_count;
} Wayland_Region_Data;

typedef struct wayland_region {
    struct wl_resource *resource;
    Wayland_Region_Data data;
} Wayland_Region;

typedef struct wayland_surface_state {
    struct wl_resource *buffer_resource;
    struct wl_listener buffer_destroy_listener;
    bool has_buffer_destroy_listener;
    bool has_new_buffer;
    int buffer_x;
    int buffer_y;
    bool has_offset;
    int buffer_scale;
    bool has_buffer_scale;
    u32 buffer_transform;
    bool has_buffer_transform;
    bool has_damage;
    bool has_input_region_update;
    bool has_input_region;
    Wayland_Region_Data input_region;
    bool has_opaque_region_update;
    bool has_opaque_region;
    Wayland_Region_Data opaque_region;
    bool has_viewport_source_update;
    bool has_viewport_source;
    wl_fixed_t viewport_source_x;
    wl_fixed_t viewport_source_y;
    wl_fixed_t viewport_source_width;
    wl_fixed_t viewport_source_height;
    bool has_viewport_destination_update;
    bool has_viewport_destination;
    int viewport_destination_width;
    int viewport_destination_height;
    struct wl_list frame_callbacks;
    struct wl_list release_callbacks;
    struct wl_list presentation_feedbacks;
} Wayland_Surface_State;

typedef struct wayland_subsurface {
    struct wl_list link;
    struct wl_list pending_link;
    struct wl_resource *resource;
    Wayland_Surface *surface;
    Wayland_Surface *parent;
    int position_x;
    int position_y;
    int pending_position_x;
    int pending_position_y;
    bool above_parent;
    bool pending_above_parent;
    bool synchronized;
    Wayland_Surface_State cached;
    bool has_cached_state;
} Wayland_Subsurface;

struct wayland_surface {
    struct wl_list link;
    struct wl_resource *resource;

    Wayland_Surface_Role role;
    void *role_object;
    Wayland_Xdg_Surface *xdg_surface;
    Wayland_Viewport *viewport;

    Wayland_Surface_State pending;
    struct wl_resource *current_buffer_resource;
    struct wl_listener current_buffer_destroy_listener;
    bool has_current_buffer_destroy_listener;
    bool current_buffer_is_dmabuf;

    Renderer_Texture texture;
    int buffer_width;
    int buffer_height;
    int width;
    int height;
    int buffer_scale;
    u32 buffer_transform;
    int buffer_offset_x;
    int buffer_offset_y;
    bool has_viewport_source;
    wl_fixed_t viewport_source_x;
    wl_fixed_t viewport_source_y;
    wl_fixed_t viewport_source_width;
    wl_fixed_t viewport_source_height;
    bool has_viewport_destination;
    int viewport_destination_width;
    int viewport_destination_height;
    Rectangle_Float source_rectangle;
    bool has_input_region;
    Wayland_Region_Data input_region;
    bool has_opaque_region;
    Wayland_Region_Data opaque_region;
    bool mapped;

    struct wl_list pending_frame_callbacks;
    struct wl_list active_frame_callbacks;
    struct wl_list current_release_callbacks;
    struct wl_list committed_presentation_feedbacks;
    bool rendered_in_current_frame;

    struct wl_list subsurfaces_below;
    struct wl_list subsurfaces_above;
    struct wl_list pending_subsurfaces_below;
    struct wl_list pending_subsurfaces_above;
    Wayland_Subsurface *subsurface_data;

    Output *entered_output;
    int last_preferred_buffer_scale;
    u32 last_preferred_buffer_transform;

    bool has_window_geometry;
    Rectangle_Integer window_geometry;
};

typedef struct wayland_xdg_positioner_rules {
    int width;
    int height;
    bool has_size;
    Rectangle_Integer anchor_rectangle;
    bool has_anchor_rectangle;
    u32 anchor;
    u32 gravity;
    u32 constraint_adjustment;
    int offset_x;
    int offset_y;
    bool reactive;
    bool has_parent_size;
    int parent_width;
    int parent_height;
    bool has_parent_configure;
    u32 parent_configure_serial;
} Wayland_Xdg_Positioner_Rules;

typedef struct wayland_xdg_positioner {
    struct wl_resource *resource;
    Wayland_Xdg_Positioner_Rules rules;
} Wayland_Xdg_Positioner;

typedef struct wayland_xdg_client {
    struct wl_resource *resource;
    struct wl_list link;
    int surface_count;
    bool ping_pending;
    bool unresponsive;
    u32 pending_ping_serial;
    struct wl_event_source *ping_timer_source;
} Wayland_Xdg_Client;

struct wayland_xdg_surface {
    struct wl_list link;
    struct wl_resource *resource;
    struct wl_resource *wm_base_resource;
    Wayland_Xdg_Client *xdg_client;
    Wayland_Surface *surface;

    bool configured;
    bool initial_commit_done;
    u32 pending_configure_serial;
    u32 sent_configure_serials[MAXIMUM_PENDING_XDG_CONFIGURES];
    int sent_configure_serial_count;
    bool has_acknowledged_configure;
    u32 last_acknowledged_configure_serial;

    bool has_pending_window_geometry;
    Rectangle_Integer pending_window_geometry;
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

    Wayland_Xdg_Toplevel *parent;
    struct wl_list children;
    struct wl_list parent_link;

    char title[256];
    char application_id[256];

    int minimum_width;
    int minimum_height;
    int maximum_width;
    int maximum_height;
    int pending_minimum_width;
    int pending_minimum_height;
    int pending_maximum_width;
    int pending_maximum_height;
    bool has_pending_minimum_size;
    bool has_pending_maximum_size;

    bool requested_fullscreen;
    Output *requested_fullscreen_output;
    bool requested_maximized;

    bool wm_capabilities_sent;
    int last_configure_bounds_width;
    int last_configure_bounds_height;
    int last_configured_width;
    int last_configured_height;
    u32 last_configured_states;
};

struct wayland_xdg_popup {
    struct wl_list link;
    struct wl_resource *resource;
    Wayland_Xdg_Surface *xdg_surface;
    Wayland_Xdg_Surface *parent_xdg_surface;

    Wayland_Xdg_Positioner_Rules positioner_rules;
    Rectangle_Integer relative_geometry;
    bool mapped;
    bool grabbed;
    bool dismissed;
    struct wl_list grab_link;
};

typedef struct wayland_seat_client {
    struct wl_list link;
    struct wl_resource *resource;
} Wayland_Seat_Client;

typedef struct wayland_keyboard_client {
    struct wl_list link;
    struct wl_resource *resource;
} Wayland_Keyboard_Client;

typedef struct wayland_pointer_client {
    struct wl_list link;
    struct wl_resource *resource;
} Wayland_Pointer_Client;

typedef struct wayland_touch_client {
    struct wl_list link;
    struct wl_resource *resource;
} Wayland_Touch_Client;

typedef struct wayland_output_client {
    struct wl_list link;
    struct wl_resource *resource;
    Output *output;
} Wayland_Output_Client;

typedef struct wayland_touch_point {
    bool active;
    s32 id;
    Wayland_Surface *surface;
    float64 surface_x;
    float64 surface_y;
} Wayland_Touch_Point;

typedef struct wayland_data_source {
    struct wl_list link;
    struct wl_resource *resource;
    Array_String mime_types;
    u32 dnd_actions;
    bool actions_set;
    bool used_for_drag;
} Wayland_Data_Source;

typedef struct wayland_data_device {
    struct wl_list link;
    struct wl_resource *resource;
} Wayland_Data_Device;

typedef struct wayland_data_offer {
    struct wl_list link;
    struct wl_resource *resource;
    Wayland_Data_Source *source;
    bool source_valid;
    bool is_dnd;
    bool accepted;
    bool dropped;
    bool finished;
    u32 dnd_actions;
    u32 preferred_action;
    u32 chosen_action;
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
    struct wl_global *presentation_global;
    struct wl_global *viewporter_global;
    struct wl_global *seat_global;
    struct wl_global *data_device_manager_global;

    struct wl_list surfaces;
    struct wl_list xdg_clients;
    struct wl_list xdg_surfaces;
    struct wl_list xdg_toplevels;
    struct wl_list xdg_popups;
    struct wl_list grabbed_popups;
    struct wl_list seat_clients;
    struct wl_list keyboard_clients;
    struct wl_list pointer_clients;
    struct wl_list touch_clients;
    struct wl_list output_clients;
    struct wl_list data_devices;
    struct wl_list data_sources;
    struct wl_list data_offers;

    u32 seat_capabilities;
    u32 pressed_keys[MAXIMUM_PRESSED_KEYS];
    int pressed_key_count;
    Wayland_Touch_Point touch_points[MAXIMUM_TOUCH_POINTS];
    u32 last_pointer_enter_serial;
    struct wl_client *last_pointer_enter_client;

    Wayland_Input_Serial_Entry recent_input_serials[MAXIMUM_RECENT_INPUT_SERIALS];
    int recent_input_serial_write_index;
    int recent_input_serial_count;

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

    bool drag_active;
    Wayland_Data_Source *drag_source;
    Wayland_Surface *drag_origin;
    Wayland_Surface *drag_icon;
    Wayland_Surface *drag_focus;
    Wayland_Data_Offer *drag_offer;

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
