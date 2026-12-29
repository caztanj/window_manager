# window_manager

Wayland tiling and floating window manager written in C11 for Linux and OpenBSD.

## Build

Requires a C11 compiler (`cc`) and `wayland-scanner`. `first.sh` detects installed headers and enables optional components automatically.

- **Linux:** `wayland-server`, `wayland-client`, `wayland-egl`, `libdrm`, `gbm`, `EGL`, `GLESv2`, `libinput`, `libseat`, `libudev`, `xkbcommon`, `freetype2`, `fontconfig`, `pam`.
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
```

- `workspaces`: number of workspaces (`1`–`20`, default `9`)
- `clock_show_seconds`: show seconds in the top bar clock (`true`/`false`, default `false`)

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
