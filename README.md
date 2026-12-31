# window_manager

Wayland tiling and floating window manager written in C11 for Linux and OpenBSD.

## Build

Requires a C11 compiler (`cc`) and `wayland-scanner`. `first.sh` detects installed headers and enables optional components automatically.

- **Linux:** `wayland-server`, `wayland-client`, `wayland-egl`, `libdrm`, `gbm`, `EGL`, `GLESv2`, `libinput`, `libseat`, `libudev`, `xkbcommon`, `freetype2`, `fontconfig`, `pam`, `libxcb`, `libxcb-composite`.
- **OpenBSD:** `wayland`, `seatd`, `libinput-openbsd`, `libxkbcommon` (optionally `libudev-openbsd`), Xenocara (`/usr/X11R6`) DRM/Mesa/EGL/GLES2/FreeType/Fontconfig headers, and native BSD Authentication (`<bsd_auth.h>`). For DRM/KMS, enable `seatd` (`rcctl enable seatd && rcctl start seatd`) and add your user to `_seatd`.
- **Optional:** `Fira Code` for the top bar (falls back to the system monospace font), `libpng` for PNG application icons in the launcher, and `libeditor` (`EDITOR_DIRECTORY` or `../editor`) for the launcher search input.

```sh
./first.sh debug
./first.sh release
```

Outputs `build_debug/window_manager` and `build_release/window_manager`.

Optional build flags:

- `--no-nested`: disable the nested Wayland backend
- `--no-drm`: disable the DRM/KMS backend
- `--no-udev`: build DRM/KMS with `libinput_path_create_context` instead of `libudev`
- `--no-freetype`: disable FreeType/Fontconfig text rendering (uses built-in fallback glyphs)
- `--no-pam`: disable PAM authentication on Linux/BSD
- `--no-libpng`: disable PNG icon loading in the application launcher
- `--no-libeditor`: build without `libeditor` for the launcher search box
- `--no-xwayland`: disable XWayland / XCB X11 window management support

## Usage

```sh
window_manager [options]
```

- `-h`, `--help`: print usage and exit
- `-v`, `--version`: print version and exit
- `--backend auto|nested|drm`: select display backend (`auto` uses `nested` when `WAYLAND_DISPLAY` is set, otherwise `drm`)
- `--mod super|alt`: override the compositor modifier key
- `--terminal <command>`: override the terminal command
- `--startup <command>`: spawn a command after the Wayland socket starts
- `--scale <factor>`: override output scale factor (`0.5`–`4.0`)

## Keybindings

`Mod` defaults to `Alt` in nested mode and `Super` on DRM/KMS.

- `Mod + Return`: spawn terminal
- `Mod + Q`: close focused window
- `Mod + Shift + L`: lock screen (unlock with OS login password via PAM or BSD Auth)
- `Mod + D`: toggle application launcher
- `Mod + Shift + E`: quit compositor
- `Mod + J` / `Mod + K`: focus next / previous window
- `Mod + Shift + J` / `Mod + Shift + K`: swap focused tiled window down / up
- `Mod + Shift + Return`: promote focused window to master
- `Mod + H` / `Mod + L`: shrink / grow master split ratio
- `Mod + Space`: toggle floating mode
- `Mod + F`: toggle fullscreen
- `Mod + 1..9`: switch workspace
- `Mod + Shift + 1..9`: move focused window to workspace
- `Mod + Left/Right drag`: move / resize floating window
- `Ctrl + Alt + F1..F12`: switch virtual terminal (DRM/KMS)

## Configuration

Settings are read from `$XDG_CONFIG_HOME/window_manager/settings` (`~/.config/window_manager/settings` on Linux/OpenBSD):

```ini
workspaces = 9
clock_show_seconds = false
output_scale = 0
```

- `workspaces`: number of workspaces (`1`–`20`, default `9`)
- `clock_show_seconds`: show seconds in the top bar clock (`true`/`false`, default `false`)
- `output_scale`: output scale factor (`0` for auto, or `0.5`–`4.0`, default `0`)

Custom keybindings go in a `[keybindings]` section in `settings` (or in `$XDG_CONFIG_HOME/window_manager/keybindings`):

```ini
[keybindings]
spawn_terminal = Mod+Enter
close_window = Mod+Q
toggle_floating = none
Alt+T = spawn_terminal
```

Modifiers: `Mod`, `Super`, `Ctrl`, `Alt`, `Shift`. Separate multiple shortcuts for one action with spaces or commas, or use `none` to unbind.

Actions: `spawn_terminal`, `close_window`, `lock_screen`, `toggle_launcher`, `quit`, `focus_next`, `focus_previous`, `swap_next`, `swap_previous`, `promote_to_master`, `shrink_master`, `grow_master`, `toggle_floating`, `toggle_fullscreen`, `switch_workspace_1`–`switch_workspace_10`, `move_to_workspace_1`–`move_to_workspace_10`.

## Wayland Protocols

Protocols advertised by the compositor:

| Protocol | Global | Version | Notes |
| --- | --- | --- | --- |
| Core (`wayland`) | `wl_compositor` | 7 | `wl_surface`, `wl_region` (`add`/`subtract`), `wl_callback`, `release`, `get_release`, `preferred_buffer_scale`/`transform`, buffer transform/scale/offset, input/opaque regions, `enter`/`leave` |
| Core (`wayland`) | `wl_subcompositor` | 1 | `wl_subsurface` (positioning, `place_above`/`place_below` parent and siblings, synchronized cached commits, `set_desync` flush, cycle/role validation) |
| Core (`wayland`) | `wl_shm` | `libwayland` | Shared-memory buffers (`ARGB8888`, `XRGB8888`, `ABGR8888`, `XBGR8888`) via `wl_display_init_shm` |
| Core (`wayland`) | `wl_seat` | 9 | Pointer (validated `set_cursor`, `axis_source`/`axis_discrete`/`axis_value120`/`axis_relative_direction`/`axis_stop`), keyboard (XKB v1 keymap, pressed keys on `enter`, repeat info), dynamic `wl_touch` |
| Core (`wayland`) | `wl_data_device_manager` | 4 | Clipboard selection (serial validation, offer invalidation on source destroy) and drag-and-drop (`start_drag`, action negotiation, `finish`, drag icon) |
| Core (`wayland`) | `wl_output` | 4 | Output geometry, live mode updates, scale (v2+), name and description (v4+), and `done` (v2+) |
| `xdg-shell` | `xdg_wm_base` | 6 | `xdg_surface`, `xdg_toplevel`, `xdg_popup`, `xdg_positioner` (`wm_capabilities`, `configure_bounds`, `suspended`, `set_parent`, maximized/fullscreen/resizing states, constraint-adjusted popups, `reposition`, reactive popups, popup grabs, `ping`/`pong`; `show_window_menu` and `set_minimized` are unadvertised) |
| `xdg-decoration-unstable-v1` | `zxdg_decoration_manager_v1` | 1 | Always configures server-side decorations (`server_side`) |
| `linux-dmabuf-v1` | `zwp_linux_dmabuf_v1` | 5 | DMA-BUF import, `create`/`create_immed`, deduplicated legacy format/modifier events (v1–v3), format table/tranche feedback (v4+), full v5 validation (uniform modifiers across planes, format/dimension/plane/bounds checks, `INTERLACED` rejection), expanded RGB/10-bit/YUV formats |
| `presentation-time` | `wp_presentation` | 1 | `CLOCK_MONOTONIC` presentation clock, `wp_presentation_feedback` (`sync_output`, `presented`, `discarded`, DRM page-flip timestamps/sequence/flags) |
| `viewporter` | `wp_viewporter` | 1 | Surface cropping (`set_source`) and scaling (`set_destination`) with `buffer_scale`/`buffer_transform` ordering and full error validation |
| `fractional-scale-v1` | `wp_fractional_scale_manager_v1` | 1 | `wp_fractional_scale_v1` (`preferred_scale` in 1/120 units, deduplicated live updates, `fractional_scale_exists` validation, inert on surface destroy, destroy/recreate), end-to-end fractional output scaling (`output_scale`/`--scale`, logical vs. physical output geometry, `ceil(scale)` on `wl_output.scale`/`preferred_buffer_scale`, scaled GLES2 rendering & output capture, nested host fractional-scale client support) |
| `tablet-v2` | `zwp_tablet_manager_v2` | 2 | Tablets (`name`, `id`, `path`, v2 `bustype`), tools (all axes, buttons, `set_cursor` with role validation & hotspot offset, pointer-emulation fallback), pads (groups, modes, `mode_switch`, buttons, rings, strips, v2 dials, `set_feedback`, focus tracking) |
| `cursor-shape-v1` | `wp_cursor_shape_manager_v1` | 2 | `wp_cursor_shape_device_v1` (all 36 v1/v2 shapes for `wl_pointer` & `zwp_tablet_tool_v2`, version-aware `invalid_shape` validation, serial/focus/lock-screen checks, mutual replacement with `set_cursor`, inert on target destroy, zero-dependency XCursor theme loader with `Inherits`/HiDPI scaling & procedural fallbacks, `ext-image-copy-capture-v1` cursor capture) |
| `xdg-activation-v1` | `xdg_activation_v1` | 1 | `xdg_activation_token_v1` (single-use expiring tokens, serial/focus focus-stealing prevention, `already_used` validation, cross-workspace & pre-map activation, `XDG_ACTIVATION_TOKEN` propagation on spawn) |
| `drm-lease-v1` | `wp_drm_lease_device_v1` | 1 | `wp_drm_lease_connector_v1`, `wp_drm_lease_request_v1`, `wp_drm_lease_v1` (`non-desktop` connector discovery with EDID descriptions, non-master `drm_fd`, `drmModeCreateLease`/`drmModeRevokeLease`, request validation errors, VT switch revocation) |
| `linux-drm-syncobj-v1` | `wp_linux_drm_syncobj_manager_v1` | 1 | `wp_linux_drm_syncobj_timeline_v1`, `wp_linux_drm_syncobj_surface_v1` (explicit DMA-BUF acquire/release timelines, full error validation, handle deduplication & refcounting, EGL native fence acquire wait & release signaling) |
| `ext-session-lock-v1` | `ext_session_lock_manager_v1` | 1 | `ext_session_lock_v1`, `ext_session_lock_surface_v1` (deferred `locked` until all outputs present, full error validation, multi-output resize/hot-remove, strict rendering/input/focus/clipboard isolation, abandoned-lock fallback and recovery) |
| `single-pixel-buffer-v1` | `wp_single_pixel_buffer_manager_v1` | 1 | `create_u32_rgba_buffer` (1×1 premultiplied RGBA `wl_buffer` rendered directly as a solid rectangle with zero GPU texture allocation, full `wp_viewporter`/`buffer_scale`/`wl_buffer.release`/`get_release`/`ext-session-lock-v1` integration, syncobj rejection) |
| `content-type-v1` | `wp_content_type_manager_v1` | 1 | `wp_content_type_v1` (double-buffered `none`/`photo`/`video`/`game` hints, synchronized subsurface caching, `already_constructed` error, inert on surface destroy, reset on destroy, output priority resolution & DRM/KMS `"content type"` connector property forwarding) |
| `ext-idle-notify-v1` | `ext_idle_notifier_v1` | 2 | `ext_idle_notification_v1` (`get_idle_notification`, v2 `get_input_idle_notification`, `idled`/`resumed`, zero and `> INT_MAX` timeouts, full keyboard/pointer/touch/tablet/gesture/VT-resume activity tracking, lock-screen activity wakeups, inhibitor-aware separation) |
| `ext-foreign-toplevel-list-v1` | `ext_foreign_toplevel_list_v1` | 1 | `ext_foreign_toplevel_handle_v1` (unique non-reused 32-char ASCII `identifier`, live `title`/`app_id`/`done`, `closed`, `stop`/`finished`, handle lifetime independent of list) |
| `ext-image-capture-source-v1` | `ext_output_image_capture_source_manager_v1`, `ext_foreign_toplevel_image_capture_source_manager_v1` | 1 | `ext_image_capture_source_v1` (opaque capture sources for `wl_output` and `ext_foreign_toplevel_handle_v1`, inert/invalid source handling on removed outputs and closed windows) |
| `ext-image-copy-capture-v1` | `ext_image_copy_capture_manager_v1` | 1 | `ext_image_copy_capture_session_v1`, `ext_image_copy_capture_frame_v1`, `ext_image_copy_capture_cursor_session_v1` (output/toplevel/cursor capture into `wl_shm` & DMA-BUF, `paint_cursors`, GLES2 offscreen FBO rendering with software SHM fallback, cursor `enter`/`leave`/`position`/`hotspot`, lock-screen blanking, continuous-capture pacing, full error & `failure_reason` validation) |
| `tearing-control-v1` | `wp_tearing_control_manager_v1` | 1 | `wp_tearing_control_v1` (double-buffered `vsync`/`async` hints, synchronized subsurface caching, `tearing_control_exists` error, inert on surface destroy, reset on destroy, fullscreen output policy resolution, DRM/KMS `DRM_MODE_PAGE_FLIP_ASYNC` with VSync fallback & accurate `wp_presentation_feedback` flags) |
| `xwayland-shell-v1` | `xwayland_shell_v1` | 1 | `xwayland_surface_v1` (restricted to Xwayland client, double-buffered 64-bit `set_serial`, `role`/`invalid_serial`/`already_associated` validation), rootless `Xwayland` lifecycle, XCB/Composite X11 window manager (`WL_SURFACE_SERIAL` + legacy `WL_SURFACE_ID` fallback, tiled/floating/maximized/fullscreen sync, override-redirect popups, ICCCM/EWMH atoms, `ext-foreign-toplevel-list-v1` integration, `DISPLAY` propagation) |
| `security-context-v1` | `wp_security_context_manager_v1` | 1 | `wp_security_context_v1` (`create_listener` with `listen_fd`/`close_fd` validation, `set_sandbox_engine`/`set_app_id`/`set_instance_id`/`commit`, `invalid_listen_fd`/`nested`/`already_used`/`already_set`/`invalid_metadata` errors, listener lifetime independent of launcher client, unified `wl_display_set_global_filter` hiding privileged globals from sandboxed clients) |
| `ext-transient-seat-v1` | `ext_transient_seat_manager_v1` | 1 | `ext_transient_seat_v1` (dynamic independent `wl_seat` globals with unique `transient-seat-N` names, `ready`/`denied`, safe `wl_global_remove` + deferred destroy, per-seat isolation across `wl_seat`/`wl_data_device`/`zwp_tablet_seat_v2`/`wp_cursor_shape_device_v1`, hidden from sandboxed clients) |
| `xdg-toplevel-drag-v1` | `xdg_toplevel_drag_manager_v1` | 1 | `xdg_toplevel_drag_v1` (attached mapped/unmapped `xdg_toplevel` moving with DnD cursor offset, floating transition & DnD hit-test exclusion, `drag_icon` suppression, `invalid_source`/`toplevel_attached`/`ongoing_drag` validation) |
| `xdg-toplevel-icon-v1` | `xdg_toplevel_icon_manager_v1` | 1 | `xdg_toplevel_icon_v1` (preferred `icon_size` + `done`, double-buffered `set_icon`, immutable refcounted snapshots with copied RGBA8888 `wl_shm` pixel data, icon name & buffer selection, `invalid_buffer`/`immutable`/`no_buffer` validation) |

## Layout

```text
first.sh
protocols/
src/
  main.c
  core.c
  backends/
  platform/
  renderers/
  wayland/
  wm/
```
