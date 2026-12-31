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
#include "fractional-scale-v1-server-protocol.h"
#include "tablet-v2-server-protocol.h"
#include "cursor-shape-v1-server-protocol.h"
#include "xdg-activation-v1-server-protocol.h"
#include "drm-lease-v1-server-protocol.h"
#include "linux-drm-syncobj-v1-server-protocol.h"
#include "ext-session-lock-v1-server-protocol.h"
#include "single-pixel-buffer-v1-server-protocol.h"
#include "content-type-v1-server-protocol.h"
#include "ext-idle-notify-v1-server-protocol.h"
#include "ext-foreign-toplevel-list-v1-server-protocol.h"
#include "ext-image-capture-source-v1-server-protocol.h"
#include "ext-image-copy-capture-v1-server-protocol.h"
#include "tearing-control-v1-server-protocol.h"
#include "xwayland-shell-v1-server-protocol.h"
#include "security-context-v1-server-protocol.h"
#include "ext-transient-seat-v1-server-protocol.h"
#include "xdg-toplevel-drag-v1-server-protocol.h"
#include "xdg-toplevel-icon-v1-server-protocol.h"

#define MAXIMUM_DMABUF_PLANES 4
#define MAXIMUM_PENDING_XDG_CONFIGURES 64
#define MAXIMUM_RECENT_INPUT_SERIALS 16
#define MAXIMUM_REGION_RECTANGLES 32
#define MAXIMUM_PRESSED_KEYS 64
#define MAXIMUM_TOUCH_POINTS 16
#define MAXIMUM_TABLET_PATHS 4
#define MAXIMUM_TABLET_TOOL_BUTTONS 16
#define MAXIMUM_TABLET_PAD_GROUPS 16
#define MAXIMUM_TABLET_PAD_BUTTONS 64
#define MAXIMUM_TABLET_PAD_CONTROLS 16
#define MAXIMUM_ACTIVATION_TOKENS 64
#define ACTIVATION_TOKEN_STRING_LENGTH 33
#define MAXIMUM_DRM_LEASE_CONNECTORS 16
#define MAXIMUM_PENDING_SESSION_LOCK_CONFIGURES 64
#define MAXIMUM_TRANSIENT_SEATS 64
#define TRANSIENT_SEAT_GLOBAL_DESTROY_DELAY_MILLISECONDS 5000
#define MAXIMUM_TOPLEVEL_ICON_BUFFERS 16
#define MAXIMUM_TOPLEVEL_ICON_PIXEL_DIMENSION 2048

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
    WAYLAND_SURFACE_ROLE_TABLET_TOOL_CURSOR,
    WAYLAND_SURFACE_ROLE_SESSION_LOCK,
    WAYLAND_SURFACE_ROLE_XWAYLAND,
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

struct wayland_single_pixel_buffer {
    struct wl_resource *resource;
    u32 red;
    u32 green;
    u32 blue;
    u32 alpha;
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

typedef struct wayland_fractional_scale {
    struct wl_list link;
    struct wl_resource *resource;
    Wayland_Surface *surface;
    u32 last_sent_scale;
    bool has_sent_scale;
} Wayland_Fractional_Scale;

typedef struct wayland_content_type {
    struct wl_resource *resource;
    Wayland_Surface *surface;
} Wayland_Content_Type;

typedef struct wayland_tearing_control {
    struct wl_resource *resource;
    Wayland_Surface *surface;
} Wayland_Tearing_Control;

typedef struct wayland_idle_notification {
    struct wl_list link;
    struct wl_resource *resource;
    struct wl_event_source *timer_source;
    struct wl_event_source *zero_timeout_idle_source;
    u32 timeout_milliseconds;
    u64 deadline_milliseconds;
    bool has_deadline;
    bool idled;
    bool ignore_inhibitors;
} Wayland_Idle_Notification;

typedef struct wayland_foreign_toplevel_list {
    struct wl_list link;
    struct wl_resource *resource;
    bool stopped;
} Wayland_Foreign_Toplevel_List;

typedef struct wayland_foreign_toplevel_handle {
    struct wl_list link;
    struct wl_resource *resource;
    Wayland_Foreign_Toplevel_List *list;
    Managed_Window *window;
    bool closed;
} Wayland_Foreign_Toplevel_Handle;

typedef enum {
    WAYLAND_IMAGE_CAPTURE_SOURCE_KIND_NONE = 0,
    WAYLAND_IMAGE_CAPTURE_SOURCE_KIND_OUTPUT,
    WAYLAND_IMAGE_CAPTURE_SOURCE_KIND_TOPLEVEL,
    WAYLAND_IMAGE_CAPTURE_SOURCE_KIND_CURSOR,
} Wayland_Image_Capture_Source_Kind;

typedef struct wayland_image_capture_source {
    struct wl_list link;
    struct wl_resource *resource;
    Wayland_Image_Capture_Source_Kind kind;
    Output *output;
    Managed_Window *window;
    bool valid;
} Wayland_Image_Capture_Source;

typedef struct wayland_image_copy_capture_session Wayland_Image_Copy_Capture_Session;
typedef struct wayland_image_copy_capture_cursor_session Wayland_Image_Copy_Capture_Cursor_Session;
typedef struct wayland_image_copy_capture_frame Wayland_Image_Copy_Capture_Frame;

struct wayland_image_copy_capture_session {
    struct wl_list link;
    struct wl_resource *resource;
    Wayland_Image_Copy_Capture_Cursor_Session *cursor_session;
    Wayland_Image_Copy_Capture_Frame *active_frame;
    Wayland_Image_Capture_Source_Kind kind;
    Output *output;
    Managed_Window *window;
    bool paint_cursors;
    bool stopped;
    bool dirty;
    bool has_captured_frame;
    int last_advertised_width;
    int last_advertised_height;
};

struct wayland_image_copy_capture_cursor_session {
    struct wl_list link;
    struct wl_resource *resource;
    Wayland_Image_Copy_Capture_Session *capture_session;
    bool has_capture_session;
    Wayland_Image_Capture_Source_Kind kind;
    Output *output;
    Managed_Window *window;
    bool stopped;
    bool entered;
    int last_position_x;
    int last_position_y;
    int last_hotspot_x;
    int last_hotspot_y;
};

struct wayland_image_copy_capture_frame {
    struct wl_list link;
    struct wl_resource *resource;
    Wayland_Image_Copy_Capture_Session *session;
    Wayland_Image_Capture_Source_Kind kind;
    Output *output;
    Managed_Window *window;
    bool paint_cursors;
    bool source_stopped;
    bool session_had_captured_frame;
    int expected_width;
    int expected_height;
    struct wl_resource *buffer_resource;
    struct wl_listener buffer_destroy_listener;
    bool has_buffer_destroy_listener;
    struct wl_event_source *capture_idle_source;
    bool has_buffer_damage;
    bool captured;
    bool finished;
};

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
    bool has_content_type_update;
    u32 content_type;
    bool has_tearing_hint_update;
    u32 tearing_hint;
    bool has_xwayland_serial_update;
    u64 xwayland_serial;
    Wayland_Drm_Syncobj_Timeline *acquire_timeline;
    u64 acquire_point;
    bool has_acquire_point;
    Wayland_Drm_Syncobj_Timeline *release_timeline;
    u64 release_point;
    bool has_release_point;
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
    Wayland_Xwayland_Surface *xwayland_surface;
    bool has_xwayland_serial;
    u64 xwayland_serial;
    Wayland_Viewport *viewport;
    Wayland_Fractional_Scale *fractional_scale;
    Wayland_Content_Type *content_type;
    u32 current_content_type;
    Wayland_Tearing_Control *tearing_control;
    u32 current_tearing_hint;
    Wayland_Drm_Syncobj_Surface *syncobj_surface;
    Wayland_Drm_Syncobj_Timeline *current_release_timeline;
    u64 current_release_point;
    bool has_current_release_point;
    int pending_acquire_sync_file_descriptor;
    int last_render_sync_file_descriptor;

    Wayland_Surface_State pending;
    struct wl_resource *current_buffer_resource;
    struct wl_listener current_buffer_destroy_listener;
    bool has_current_buffer_destroy_listener;
    bool current_buffer_is_dmabuf;

    Renderer_Texture texture;
    bool has_single_pixel_color;
    Color_Rgba single_pixel_color;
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

    bool has_pending_activation;
    bool has_pending_activation_workspace;
    int pending_activation_workspace;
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

typedef struct wayland_xdg_toplevel_drag Wayland_Xdg_Toplevel_Drag;
typedef struct wayland_xdg_toplevel_icon_data Wayland_Xdg_Toplevel_Icon_Data;

typedef struct wayland_xdg_toplevel_icon_buffer {
    int logical_size;
    int pixel_size;
    int scale;
    u8 *rgba_pixels;
} Wayland_Xdg_Toplevel_Icon_Buffer;

struct wayland_xdg_toplevel_icon_data {
    int reference_count;
    char name[256];
    bool has_name;
    Wayland_Xdg_Toplevel_Icon_Buffer *buffers;
    int buffer_count;
};

typedef struct wayland_xdg_toplevel_icon Wayland_Xdg_Toplevel_Icon;

typedef struct wayland_xdg_toplevel_icon_pending_buffer {
    struct wl_list link;
    Wayland_Xdg_Toplevel_Icon *icon;
    struct wl_resource *buffer_resource;
    struct wl_listener buffer_destroy_listener;
    int logical_size;
    int pixel_size;
    int scale;
    u8 *rgba_pixels;
} Wayland_Xdg_Toplevel_Icon_Pending_Buffer;

struct wayland_xdg_toplevel_icon {
    struct wl_list link;
    struct wl_resource *resource;
    char name[256];
    bool has_name;
    struct wl_list pending_buffers;
    int pending_buffer_count;
    bool immutable;
    Wayland_Xdg_Toplevel_Icon_Data *frozen_data;
};

struct wayland_xdg_toplevel {
    struct wl_list link;
    struct wl_resource *resource;
    struct wl_resource *decoration_resource;
    Wayland_Xdg_Surface *xdg_surface;
    Managed_Window *window;
    Wayland_Xdg_Toplevel_Drag *active_drag;
    Wayland_Xdg_Toplevel_Icon_Data *current_icon;
    Wayland_Xdg_Toplevel_Icon_Data *pending_icon;
    bool has_pending_icon;

    Wayland_Xdg_Toplevel *parent;
    struct wl_list children;
    struct wl_list parent_link;

    char title[256];
    char application_id[256];
    bool has_title;
    bool has_application_id;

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

typedef struct wayland_transient_seat Wayland_Transient_Seat;

typedef struct wayland_seat_client {
    struct wl_list link;
    struct wl_resource *resource;
    Wayland_Transient_Seat *transient_seat;
    bool is_transient_seat;
} Wayland_Seat_Client;

typedef struct wayland_keyboard_client {
    struct wl_list link;
    struct wl_resource *resource;
    Wayland_Transient_Seat *transient_seat;
    bool is_transient_seat;
} Wayland_Keyboard_Client;

typedef struct wayland_pointer_client {
    struct wl_list link;
    struct wl_resource *resource;
    Wayland_Transient_Seat *transient_seat;
    bool is_transient_seat;
} Wayland_Pointer_Client;

typedef struct wayland_touch_client {
    struct wl_list link;
    struct wl_resource *resource;
    Wayland_Transient_Seat *transient_seat;
    bool is_transient_seat;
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

typedef struct tablet_device_description {
    void *backend_device;
    void *device_group;
    const char *name;
    u32 vendor_identifier;
    u32 product_identifier;
    bool has_vendor_product_identifier;
    u32 bus_type;
    bool has_bus_type;
    const char *paths[MAXIMUM_TABLET_PATHS];
    int path_count;
} Tablet_Device_Description;

typedef struct tablet_tool_description {
    void *backend_tool;
    Wayland_Tablet *owner_tablet;
    u32 tool_type;
    u64 hardware_serial;
    bool has_hardware_serial;
    u64 hardware_identifier_wacom;
    bool has_hardware_identifier_wacom;
    u32 capability_mask;
} Tablet_Tool_Description;

typedef struct tablet_tool_frame_event {
    u32 time_milliseconds;
    bool has_proximity_change;
    bool proximity_in;
    bool has_tip_change;
    bool tip_down;
    bool has_position;
    float64 global_x;
    float64 global_y;
    bool has_pressure;
    u32 pressure_value;
    bool has_distance;
    u32 distance_value;
    bool has_tilt;
    float64 tilt_x;
    float64 tilt_y;
    bool has_rotation;
    float64 rotation_degrees;
    bool has_slider;
    s32 slider_value;
    bool has_wheel;
    float64 wheel_degrees;
    s32 wheel_clicks;
    bool has_button;
    u32 button_code;
    bool button_pressed;
} Tablet_Tool_Frame_Event;

typedef struct tablet_pad_group_description {
    u32 mode_count;
    u32 current_mode;
    u32 buttons[MAXIMUM_TABLET_PAD_BUTTONS];
    int button_count;
    u32 rings[MAXIMUM_TABLET_PAD_CONTROLS];
    int ring_count;
    u32 strips[MAXIMUM_TABLET_PAD_CONTROLS];
    int strip_count;
    u32 dials[MAXIMUM_TABLET_PAD_CONTROLS];
    int dial_count;
} Tablet_Pad_Group_Description;

typedef struct tablet_pad_description {
    void *backend_device;
    void *device_group;
    Wayland_Tablet *attached_tablet;
    const char *path;
    u32 button_count;
    u32 ring_count;
    u32 strip_count;
    u32 dial_count;
    Tablet_Pad_Group_Description groups[MAXIMUM_TABLET_PAD_GROUPS];
    int group_count;
} Tablet_Pad_Description;

typedef struct wayland_tablet_seat_client {
    struct wl_list link;
    struct wl_resource *resource;
} Wayland_Tablet_Seat_Client;

struct wayland_tablet {
    struct wl_list link;
    struct wl_list resources;
    void *backend_device;
    void *device_group;
    char name[256];
    u32 vendor_identifier;
    u32 product_identifier;
    bool has_vendor_product_identifier;
    u32 bus_type;
    bool has_bus_type;
    char paths[MAXIMUM_TABLET_PATHS][256];
    int path_count;
    bool removed;
};

typedef struct wayland_tablet_resource {
    struct wl_list link;
    struct wl_resource *resource;
    Wayland_Tablet *tablet;
    Wayland_Tablet_Seat_Client *seat_client;
} Wayland_Tablet_Resource;

struct wayland_tablet_tool {
    struct wl_list link;
    struct wl_list resources;
    void *backend_tool;
    Wayland_Tablet *owner_tablet;
    u32 tool_type;
    u64 hardware_serial;
    bool has_hardware_serial;
    u64 hardware_identifier_wacom;
    bool has_hardware_identifier_wacom;
    u32 capability_mask;

    bool in_proximity;
    bool tip_down;
    Wayland_Tablet *current_tablet;
    Wayland_Surface *focus_surface;
    Wayland_Surface *grab_surface;
    float64 global_x;
    float64 global_y;
    float64 surface_x;
    float64 surface_y;
    u32 last_proximity_in_serial;
    struct wl_client *last_proximity_in_client;

    u32 pressed_buttons[MAXIMUM_TABLET_TOOL_BUTTONS];
    int pressed_button_count;

    bool pointer_emulation_active;
    bool emulated_tip_down;
    u32 emulated_buttons[MAXIMUM_TABLET_TOOL_BUTTONS];
    int emulated_button_count;

    bool cursor_hidden;
    Wayland_Surface *cursor_surface;
    int cursor_hotspot_x;
    int cursor_hotspot_y;
    bool has_cursor_shape;
    u32 cursor_shape;
    bool removed;
};

typedef struct wayland_tablet_tool_resource {
    struct wl_list link;
    struct wl_resource *resource;
    Wayland_Tablet_Tool *tool;
    Wayland_Tablet_Seat_Client *seat_client;
} Wayland_Tablet_Tool_Resource;

struct wayland_tablet_pad_group {
    Wayland_Tablet_Pad *pad;
    u32 index;
    u32 mode_count;
    u32 current_mode;
    u32 buttons[MAXIMUM_TABLET_PAD_BUTTONS];
    int button_count;
    u32 rings[MAXIMUM_TABLET_PAD_CONTROLS];
    int ring_count;
    u32 strips[MAXIMUM_TABLET_PAD_CONTROLS];
    int strip_count;
    u32 dials[MAXIMUM_TABLET_PAD_CONTROLS];
    int dial_count;
    u32 last_mode_switch_serial;
    struct wl_client *last_mode_switch_client;
    struct wl_list resources;
};

struct wayland_tablet_pad {
    struct wl_list link;
    struct wl_list resources;
    void *backend_device;
    void *device_group;
    Wayland_Tablet *attached_tablet;
    char path[256];
    u32 button_count;
    u32 ring_count;
    u32 strip_count;
    u32 dial_count;
    Wayland_Tablet_Pad_Group groups[MAXIMUM_TABLET_PAD_GROUPS];
    int group_count;
    char button_feedback[MAXIMUM_TABLET_PAD_BUTTONS][128];
    char ring_feedback[MAXIMUM_TABLET_PAD_CONTROLS][128];
    char strip_feedback[MAXIMUM_TABLET_PAD_CONTROLS][128];
    char dial_feedback[MAXIMUM_TABLET_PAD_CONTROLS][128];
    Wayland_Surface *focus_surface;
    Wayland_Tablet *focus_tablet;
    bool removed;
};

typedef struct wayland_tablet_pad_resource {
    struct wl_list link;
    struct wl_resource *resource;
    Wayland_Tablet_Pad *pad;
    Wayland_Tablet_Seat_Client *seat_client;
    struct wl_list group_resources;
} Wayland_Tablet_Pad_Resource;

typedef enum {
    WAYLAND_CURSOR_SHAPE_DEVICE_KIND_POINTER = 0,
    WAYLAND_CURSOR_SHAPE_DEVICE_KIND_TABLET_TOOL,
} Wayland_Cursor_Shape_Device_Kind;

typedef struct wayland_cursor_shape_device {
    struct wl_list link;
    struct wl_resource *resource;
    Wayland_Cursor_Shape_Device_Kind kind;
    struct wl_resource *target_resource;
    struct wl_listener target_destroy_listener;
    bool has_target_destroy_listener;
    Wayland_Tablet_Tool *tablet_tool;
    bool inert;
} Wayland_Cursor_Shape_Device;

typedef struct wayland_tablet_pad_group_resource {
    struct wl_list link;
    struct wl_list pad_link;
    struct wl_resource *resource;
    Wayland_Tablet_Pad_Group *group;
    Wayland_Tablet_Pad_Resource *pad_resource;
    struct wl_list ring_resources;
    struct wl_list strip_resources;
    struct wl_list dial_resources;
} Wayland_Tablet_Pad_Group_Resource;

typedef struct wayland_tablet_pad_ring_resource {
    struct wl_list link;
    struct wl_resource *resource;
    Wayland_Tablet_Pad_Group *group;
    u32 ring_index;
} Wayland_Tablet_Pad_Ring_Resource;

typedef struct wayland_tablet_pad_strip_resource {
    struct wl_list link;
    struct wl_resource *resource;
    Wayland_Tablet_Pad_Group *group;
    u32 strip_index;
} Wayland_Tablet_Pad_Strip_Resource;

typedef struct wayland_tablet_pad_dial_resource {
    struct wl_list link;
    struct wl_resource *resource;
    Wayland_Tablet_Pad_Group *group;
    u32 dial_index;
} Wayland_Tablet_Pad_Dial_Resource;

typedef struct wayland_activation_token_builder {
    struct wl_list link;
    struct wl_resource *resource;
    bool committed;
    bool has_serial;
    bool serial_valid;
    bool has_requesting_surface;
    Wayland_Surface *requesting_surface;
    char application_identifier[256];
} Wayland_Activation_Token_Builder;

typedef struct wayland_activation_token {
    struct wl_list link;
    char token[ACTIVATION_TOKEN_STRING_LENGTH];
    char application_identifier[256];
    int workspace_index;
    bool has_workspace;
    u64 created_timestamp_nanoseconds;
} Wayland_Activation_Token;

typedef struct wayland_drm_lease_device_client {
    struct wl_list link;
    struct wl_resource *resource;
    bool released;
} Wayland_Drm_Lease_Device_Client;

struct wayland_drm_lease_connector {
    struct wl_list link;
    struct wl_list resources;
    u32 connector_identifier;
    char name[64];
    char description[256];
    Wayland_Drm_Lease *active_lease;
    bool removed;
};

typedef struct wayland_drm_lease_connector_resource {
    struct wl_list link;
    struct wl_resource *resource;
    Wayland_Drm_Lease_Connector *connector;
    Wayland_Drm_Lease_Device_Client *device_client;
    bool withdrawn;
} Wayland_Drm_Lease_Connector_Resource;

typedef struct wayland_drm_lease_request {
    struct wl_list link;
    struct wl_resource *resource;
    Wayland_Drm_Lease_Device_Client *device_client;
    Wayland_Drm_Lease_Connector_Resource *connector_resources[MAXIMUM_DRM_LEASE_CONNECTORS];
    Wayland_Drm_Lease_Connector *connectors[MAXIMUM_DRM_LEASE_CONNECTORS];
    int connector_count;
    bool has_invalid_connector;
} Wayland_Drm_Lease_Request;

struct wayland_drm_lease {
    struct wl_list link;
    struct wl_resource *resource;
    u32 lessee_identifier;
    Wayland_Drm_Lease_Connector *connectors[MAXIMUM_DRM_LEASE_CONNECTORS];
    int connector_count;
    bool active;
};

struct wayland_drm_syncobj_timeline {
    struct wl_list link;
    int reference_count;
    u32 syncobj_handle;
    bool has_kernel_handle;
};

typedef struct wayland_drm_syncobj_timeline_resource {
    struct wl_resource *resource;
    Wayland_Drm_Syncobj_Timeline *timeline;
} Wayland_Drm_Syncobj_Timeline_Resource;

struct wayland_drm_syncobj_surface {
    struct wl_resource *resource;
    Wayland_Surface *surface;
};

typedef struct wayland_session_lock_configure_entry {
    u32 serial;
    u32 width;
    u32 height;
} Wayland_Session_Lock_Configure_Entry;

struct wayland_session_lock_surface {
    struct wl_list link;
    struct wl_resource *resource;
    Wayland_Session_Lock *session_lock;
    Wayland_Surface *surface;
    Output *output;
    bool inert;
    bool configure_sent;
    bool mapped;
    Wayland_Session_Lock_Configure_Entry sent_configures[MAXIMUM_PENDING_SESSION_LOCK_CONFIGURES];
    int sent_configure_count;
    bool has_acknowledged_configure;
    u32 acknowledged_width;
    u32 acknowledged_height;
    u32 last_acknowledged_configure_serial;
};

struct wayland_session_lock {
    struct wl_list link;
    struct wl_resource *resource;
    struct wl_client *client;
    struct wl_list surfaces;
    bool locked;
    bool finished;
    bool unlocked;
    bool took_over_abandoned_lock;
};

struct wayland_xwayland_surface {
    struct wl_list link;
    struct wl_resource *resource;
    Wayland_Surface *surface;
    bool has_committed_serial;
    u64 serial;
    Xwayland_Window *window;
};

struct xwayland_window {
    struct wl_list link;
    u32 window_id;
    u32 parent_window_id;
    bool override_redirect;
    bool x11_mapped;
    bool has_surface_serial;
    u64 surface_serial;
    bool has_legacy_surface_id;
    u32 legacy_surface_id;
    Wayland_Surface *surface;
    Managed_Window *managed_window;
    Rectangle_Integer geometry;
    char title[256];
    char application_id[256];
    bool has_title;
    bool has_application_id;
    bool supports_delete_window;
    bool supports_take_focus;
    bool fullscreen;
    bool maximized;
    bool floating_hint;
    int minimum_width;
    int minimum_height;
    int maximum_width;
    int maximum_height;
};

typedef struct wayland_data_source {
    struct wl_list link;
    struct wl_resource *resource;
    Array_String mime_types;
    u32 dnd_actions;
    bool actions_set;
    bool used_for_drag;
    bool used_for_selection;
    bool used_for_toplevel_drag;
    Wayland_Xdg_Toplevel_Drag *toplevel_drag;
    struct wl_resource *toplevel_drag_manager_resource;
} Wayland_Data_Source;

struct wayland_xdg_toplevel_drag {
    struct wl_list link;
    struct wl_resource *resource;
    Wayland_Data_Source *data_source;
    Wayland_Xdg_Toplevel *attached_toplevel;
    int x_offset;
    int y_offset;
    bool started;
    bool ended;
};

typedef struct wayland_data_device {
    struct wl_list link;
    struct wl_resource *resource;
    bool is_transient_seat;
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

typedef struct wayland_security_context {
    struct wl_resource *resource;
    int listen_file_descriptor;
    int close_file_descriptor;
    char sandbox_engine[256];
    char application_id[256];
    char instance_id[256];
    bool has_sandbox_engine;
    bool has_application_id;
    bool has_instance_id;
    bool committed;
} Wayland_Security_Context;

typedef struct wayland_security_context_listener {
    struct wl_list link;
    int listen_file_descriptor;
    int close_file_descriptor;
    struct wl_event_source *listen_event_source;
    struct wl_event_source *close_event_source;
    char sandbox_engine[256];
    char application_id[256];
    char instance_id[256];
    bool has_sandbox_engine;
    bool has_application_id;
    bool has_instance_id;
} Wayland_Security_Context_Listener;

typedef struct wayland_security_context_client {
    struct wl_list link;
    struct wl_client *client;
    struct wl_listener destroy_listener;
    char sandbox_engine[256];
    char application_id[256];
    char instance_id[256];
    bool has_sandbox_engine;
    bool has_application_id;
    bool has_instance_id;
} Wayland_Security_Context_Client;

struct wayland_transient_seat {
    struct wl_list link;
    struct wl_resource *resource;
    struct wl_global *seat_global;
    struct wl_event_source *destroy_timer_source;
    struct wl_list seat_clients;
    struct wl_list pointer_clients;
    struct wl_list keyboard_clients;
    struct wl_list touch_clients;
    char name[64];
    u32 capabilities;
    u32 ever_had_capabilities;
    bool removed;
};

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
    struct wl_global *fractional_scale_manager_global;
    struct wl_global *tablet_manager_global;
    struct wl_global *cursor_shape_manager_global;
    struct wl_global *xdg_activation_global;
    struct wl_global *drm_lease_device_global;
    struct wl_global *drm_syncobj_manager_global;
    struct wl_global *session_lock_manager_global;
    struct wl_global *single_pixel_buffer_manager_global;
    struct wl_global *content_type_manager_global;
    struct wl_global *tearing_control_manager_global;
    struct wl_global *idle_notifier_global;
    struct wl_global *foreign_toplevel_list_global;
    struct wl_global *output_image_capture_source_manager_global;
    struct wl_global *foreign_toplevel_image_capture_source_manager_global;
    struct wl_global *image_copy_capture_manager_global;
    struct wl_global *xwayland_shell_global;
    struct wl_global *security_context_manager_global;
    struct wl_global *transient_seat_manager_global;
    struct wl_global *xdg_toplevel_drag_manager_global;
    struct wl_global *xdg_toplevel_icon_manager_global;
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
    struct wl_list tablet_seats;
    struct wl_list tablets;
    struct wl_list tablet_tools;
    struct wl_list tablet_pads;
    struct wl_list cursor_shape_devices;
    struct wl_list activation_token_builders;
    struct wl_list activation_tokens;
    struct wl_list drm_lease_devices;
    struct wl_list drm_lease_connectors;
    struct wl_list drm_lease_requests;
    struct wl_list drm_leases;
    struct wl_list drm_syncobj_timelines;
    struct wl_list session_locks;
    struct wl_list fractional_scales;
    struct wl_list idle_notifications;
    struct wl_list foreign_toplevel_lists;
    struct wl_list foreign_toplevel_handles;
    struct wl_list image_capture_sources;
    struct wl_list image_copy_capture_sessions;
    struct wl_list image_copy_capture_cursor_sessions;
    struct wl_list image_copy_capture_frames;
    struct wl_list xwayland_surfaces;
    struct wl_list xwayland_windows;
    struct wl_list security_context_listeners;
    struct wl_list security_context_clients;
    struct wl_list transient_seats;
    struct wl_list toplevel_drags;
    struct wl_list toplevel_icons;
    struct wl_list output_clients;
    struct wl_list data_devices;
    struct wl_list data_sources;
    struct wl_list data_offers;

    u64 activation_token_counter;
    u64 foreign_toplevel_identifier_counter;
    u64 transient_seat_counter;
    int active_transient_seat_count;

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
    bool has_cursor_shape;
    u32 cursor_shape;
    void *cursor_shape_cache;

    Wayland_Data_Source *selection_source;

    Wayland_Session_Lock *active_session_lock;
    bool session_locked;
    bool session_lock_abandoned;
    bool idle_inhibited;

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
    bool drm_lease_initialized;
    int drm_syncobj_file_descriptor;
    bool drm_syncobj_initialized;
    u32 drm_syncobj_synthetic_handle_counter;
    bool drm_syncobj_use_synthetic_handles;
    void *xwayland_runtime_state;
};

#define wayland_state (active_window_manager_context->wayland_module_state)

static inline u32 wayland_next_serial(void) {
    if (wayland_state->display == NULL) return 1;

    return wl_display_next_serial(wayland_state->display);
}

#endif
