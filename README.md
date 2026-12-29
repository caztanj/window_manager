# window_manager

Wayland tiling and floating window manager/compositor written in C11 from scratch without third-party compositor libraries (no wlroots/smithay).

Built with the same unity-build and multi-platform architecture as `../editor`: explicit context struct, custom allocators (`default_allocator` and `temporary_allocator`), typed dynamic arrays (`ARRAY_OF`), `String` helpers, OS-isolated platform modules (`src/platform/`), and clean vtable boundaries between display backends, renderer, and scene graph.

## Supported Platforms

- **Linux** (NVIDIA DRM/KMS via `libseat` + `gbm` + `egl-gbm` + `libinput` + optional `libudev`, plus nested Wayland).
- **OpenBSD** (DRM/KMS via `libseat`/`seatd` + `gbm` + `libinput-openbsd` with optional `libudev-openbsd` or path-based `/dev/wskbd` & `/dev/wsmouse` fallback, native `shm_mkstemp`, Xenocara `/usr/X11R6` include/library paths, plus nested Wayland).

Adding a future platform only requires:
1. Adding `src/platform/<platform>.c` implementing the small hook interface declared in `src/platform/platform.c` (OS name, anonymous shared file, DRM node fallbacks, default input device paths).
2. Adding the `#elif` branch in `src/core.c`, `src/platform/platform.c`, and `src/backends/nested_wayland_host.c`.
3. Adding include/library search directories in `first.sh` (and a new backend in `src/backends/` if the platform does not use DRM/KMS or nested Wayland).

## Build

Requires a C11 compiler (`cc` — GCC or Clang) and `wayland-scanner`. `first.sh` automatically detects available headers and enables the `nested`, `drm`, and `udev` components accordingly.

- **Linux** development headers: `wayland-server`, `wayland-client`, `wayland-egl`, `libdrm`, `gbm`, `EGL`, `GLESv2`, `libinput`, `libseat`, `libudev`, `xkbcommon`, `freetype2`, `fontconfig`, `pam`.
- **OpenBSD** packages: `wayland`, `seatd`, `libinput-openbsd`, `libxkbcommon` (and optionally `libudev-openbsd`), plus base Xenocara (`/usr/X11R6`) DRM/Mesa/EGL/GLES2/FreeType/Fontconfig headers and native BSD Authentication (`<bsd_auth.h>`). On OpenBSD, enable and start `seatd` (`rcctl enable seatd && rcctl start seatd`) and add your user to `_seatd` before launching with `--backend drm`.
- For the top bar font, install **Fira Code** (e.g. `ttf-fira-code` on Arch Linux or `fira-code` on OpenBSD). If missing, Fontconfig falls back to the system monospace font.

```sh
./first.sh debug
./first.sh release
```

Optional build flags:

- `--no-nested`: disable the nested Wayland backend
- `--no-drm`: disable the DRM/KMS backend
- `--no-udev`: build DRM/KMS using `libinput_path_create_context` instead of `libudev`
- `--no-freetype`: disable FreeType/Fontconfig bar text rendering (uses built-in fallback glyphs)
- `--no-pam`: disable PAM authentication on Linux/BSD

Outputs `build_debug/window_manager` and `build_release/window_manager`.

## Run

Run nested inside an existing Wayland session:

```sh
./build_debug/window_manager --backend nested
```

Run directly on a TTY (DRM/KMS via `libseat` + `gbm`):

```sh
./build_release/window_manager --backend drm
```

With `--backend auto` (default), nested mode is used when `WAYLAND_DISPLAY` is set and DRM/KMS otherwise.

## Keybindings

`Mod` defaults to `Alt` in nested mode and `Super` on DRM/KMS (override with `--mod super|alt`).

- `Mod + Return`: spawn terminal
- `Mod + Q`: close focused window
- `Mod + Shift + L`: lock screen (unlock with your OS login password via PAM on Linux or BSD Auth on OpenBSD)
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
- `Ctrl + Alt + F1..F12`: switch VT (DRM/KMS backend)

## Configuration

Settings are loaded from `$XDG_CONFIG_HOME/window_manager/settings` (`~/.config/window_manager/settings` on Linux/OpenBSD, `~/Library/Application Support/window_manager/settings` on macOS), using the same `key = value` format as `../editor`:

```ini
workspaces = 9
clock_show_seconds = false
```

- `workspaces`: number of workspaces (`1`–`20`, default `9`)
- `clock_show_seconds`: show seconds in the top bar clock (`true`/`false`, default `false`)

Custom keybindings can be placed in a `[keybindings]` section at the end of the same `settings` file (or in a separate `$XDG_CONFIG_HOME/window_manager/keybindings` fallback file), matching `../editor`:

```ini
[keybindings]
spawn_terminal = Mod+Enter
close_window = Mod+Q
toggle_floating = none
Alt+T = spawn_terminal
```

Modifiers: `Mod` (resolves to `Alt` when nested, `Super` on DRM/KMS), `Super`, `Ctrl`, `Alt`, `Shift`. Separate multiple shortcuts for the same action with spaces or commas, or use `none` to unbind.

Available actions: `spawn_terminal`, `close_window`, `lock_screen`, `quit`, `focus_next`, `focus_previous`, `swap_next`, `swap_previous`, `promote_to_master`, `shrink_master`, `grow_master`, `toggle_floating`, `toggle_fullscreen`, `switch_workspace_1`–`switch_workspace_10`, `move_to_workspace_1`–`move_to_workspace_10`.

## Layout

```text
first.sh
protocols/
  xdg-shell.xml
  linux-dmabuf-v1.xml
  xdg-decoration-unstable-v1.xml
src/
  main.c
  core.c
  allocator.c
  array.c
  string.c
  math.c
  file.c
  platform/
    platform.c
    input_codes.c
    drm_formats.c
    posix.c
    linux.c
    openbsd.c
    generic_unix.c
  wm/
    settings.c
    window.c
    layout.c
    scene.c
    bar.c
    actions.c
    lock.c
    input.c
  wayland/
    wayland_types.c
    wayland_dmabuf.c
    wayland_compositor.c
    wayland_xdg_shell.c
    wayland_seat.c
    wayland_output.c
    wayland_server.c
  renderers/
    renderer.c
    gles2.c
  backends/
    backend.c
    nested_wayland_host.c
    nested_wayland.c
    drm_kms.c
```

## Animation-Ready Architecture

Each `Managed_Window` separates logical layout state (`logical_geometry`) from visual presentation state (`visual_geometry`, `visual_opacity`, `visual_scale`, `visual_corner_radius`). Every rendered frame calls `window_manager_update_visual_state(delta_seconds)` before building the `Scene_Command_Buffer`. Animations are not enabled yet (it snaps visual state to logical state and returns `false`), leaving a single well-defined hook for future interpolation/springs.
