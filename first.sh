#!/bin/sh
set -eu

window_manager_version="0.1.0"
version_define="-DWINDOW_MANAGER_VERSION=\"$window_manager_version\""
compiler="${CC:-cc}"

mode="debug"
allow_nested=1
allow_drm=1
allow_udev=1
allow_freetype=1
allow_pam=1
allow_libpng=1
allow_libeditor=1
allow_xwayland=1

for argument in "$@"; do
    case "$argument" in
        debug|release)
            mode="$argument"
            ;;
        --no-nested)
            allow_nested=0
            ;;
        --no-drm)
            allow_drm=0
            ;;
        --no-udev)
            allow_udev=0
            ;;
        --no-freetype)
            allow_freetype=0
            ;;
        --no-pam)
            allow_pam=0
            ;;
        --no-libpng)
            allow_libpng=0
            ;;
        --no-libeditor)
            allow_libeditor=0
            ;;
        --no-xwayland)
            allow_xwayland=0
            ;;
        *)
            printf "Usage: %s [debug|release] [--no-nested] [--no-drm] [--no-udev] [--no-freetype] [--no-pam] [--no-libpng] [--no-libeditor] [--no-xwayland]\n" "$0" >&2
            exit 1
            ;;
    esac
done

case "$mode" in
    debug)
        output_directory="build_debug"
        optimization_flags="-g -O0"
        ;;
    release)
        output_directory="build_release"
        optimization_flags="-O2 -DNDEBUG"
        ;;
esac

operating_system="$(uname -s)"
include_directories=""
include_flags=""
library_flags=""
define_flags="-DWINDOW_MANAGER_NO_DEFAULT_BACKENDS"
link_libraries="-lwayland-server -lEGL -lGLESv2 -lxkbcommon -lm -lpthread"
extra_objects=""

add_include_directory() {
    candidate_directory="$1"

    if [ -d "$candidate_directory" ]; then
        include_directories="$include_directories $candidate_directory"
        include_flags="$include_flags -I$candidate_directory"
    fi
}

add_library_directory() {
    candidate_directory="$1"

    if [ -d "$candidate_directory" ]; then
        library_flags="$library_flags -L$candidate_directory"
    fi
}

has_header() {
    header_path="$1"

    for directory in $include_directories; do
        if [ -f "$directory/$header_path" ]; then
            return 0
        fi
    done

    return 1
}

header_contains() {
    header_path="$1"
    search_pattern="$2"

    for directory in $include_directories; do
        if [ -f "$directory/$header_path" ] && grep -q "$search_pattern" "$directory/$header_path"; then
            return 0
        fi
    done

    return 1
}

case "$operating_system" in
    Linux)
        add_include_directory "/usr/include"
        add_include_directory "/usr/include/libdrm"
        add_include_directory "/usr/include/freetype2"
        ;;
    OpenBSD)
        add_include_directory "/usr/local/include"
        add_include_directory "/usr/local/include/libdrm"
        add_include_directory "/usr/local/include/freetype2"
        add_include_directory "/usr/X11R6/include"
        add_include_directory "/usr/X11R6/include/libdrm"
        add_include_directory "/usr/X11R6/include/freetype2"
        add_library_directory "/usr/local/lib"
        add_library_directory "/usr/X11R6/lib"
        ;;
    FreeBSD|NetBSD|DragonFly)
        add_include_directory "/usr/include"
        add_include_directory "/usr/include/libdrm"
        add_include_directory "/usr/include/freetype2"
        add_include_directory "/usr/local/include"
        add_include_directory "/usr/local/include/libdrm"
        add_include_directory "/usr/local/include/freetype2"
        add_include_directory "/usr/pkg/include"
        add_include_directory "/usr/pkg/include/libdrm"
        add_include_directory "/usr/pkg/include/freetype2"
        add_include_directory "/usr/X11R6/include"
        add_include_directory "/usr/X11R6/include/libdrm"
        add_include_directory "/usr/X11R6/include/freetype2"
        add_library_directory "/usr/local/lib"
        add_library_directory "/usr/pkg/lib"
        add_library_directory "/usr/X11R6/lib"
        ;;
    *)
        add_include_directory "/usr/include"
        add_include_directory "/usr/local/include"
        add_library_directory "/usr/local/lib"
        ;;
esac

if ! command -v wayland-scanner >/dev/null 2>&1; then
    printf "Error: wayland-scanner not found in PATH\n" >&2
    exit 1
fi

enable_nested=0
enable_drm=0
enable_udev=0
enable_freetype=0
enable_pam=0
enable_libpng=0
enable_libeditor=0
enable_xwayland=0

if [ "$allow_xwayland" -eq 1 ] && has_header "xcb/xcb.h" && has_header "xcb/composite.h"; then
    enable_xwayland=1
    define_flags="$define_flags -DWINDOW_MANAGER_ENABLE_XWAYLAND=1"
    link_libraries="$link_libraries -lxcb -lxcb-composite"
fi

if [ "$allow_freetype" -eq 1 ] && has_header "ft2build.h" && has_header "fontconfig/fontconfig.h"; then
    enable_freetype=1
    define_flags="$define_flags -DWINDOW_MANAGER_ENABLE_FREETYPE=1"
    link_libraries="$link_libraries -lfreetype -lfontconfig"
fi

if [ "$allow_libpng" -eq 1 ] && has_header "png.h"; then
    enable_libpng=1
    define_flags="$define_flags -DWINDOW_MANAGER_ENABLE_LIBPNG=1"
    link_libraries="$link_libraries -lpng"
fi

if [ "$allow_pam" -eq 1 ] && has_header "security/pam_appl.h"; then
    enable_pam=1
    define_flags="$define_flags -DWINDOW_MANAGER_ENABLE_PAM=1"
    link_libraries="$link_libraries -lpam"
fi

if [ "$allow_nested" -eq 1 ] && has_header "wayland-client.h" && has_header "wayland-egl.h"; then
    enable_nested=1
    define_flags="$define_flags -DWINDOW_MANAGER_ENABLE_NESTED_WAYLAND_BACKEND=1"
    link_libraries="$link_libraries -lwayland-client -lwayland-egl"
fi

if [ "$allow_drm" -eq 1 ] && has_header "xf86drm.h" && has_header "gbm.h" && has_header "libinput.h" && has_header "libseat.h"; then
    enable_drm=1
    define_flags="$define_flags -DWINDOW_MANAGER_ENABLE_DRM_KMS_BACKEND=1"
    link_libraries="$link_libraries -ldrm -lgbm -linput -lseat"

    if header_contains "libinput.h" "libinput_device_tablet_pad_get_num_dials"; then
        define_flags="$define_flags -DWINDOW_MANAGER_LIBINPUT_HAS_TABLET_PAD_DIAL=1"
    fi

    if header_contains "libinput.h" "libinput_device_get_id_bustype"; then
        define_flags="$define_flags -DWINDOW_MANAGER_LIBINPUT_HAS_BUSTYPE=1"
    fi

    if header_contains "libinput.h" "libinput_event_tablet_pad_get_key"; then
        define_flags="$define_flags -DWINDOW_MANAGER_LIBINPUT_HAS_TABLET_PAD_KEY=1"
    fi

    if header_contains "libinput.h" "LIBINPUT_EVENT_GESTURE_HOLD_BEGIN"; then
        define_flags="$define_flags -DWINDOW_MANAGER_LIBINPUT_HAS_GESTURE_HOLD=1"
    fi

    if [ "$allow_udev" -eq 1 ] && has_header "libudev.h"; then
        enable_udev=1
        define_flags="$define_flags -DWINDOW_MANAGER_ENABLE_UDEV=1"
        link_libraries="$link_libraries -ludev"
    fi
fi

if has_header "xf86drm.h" && header_contains "xf86drm.h" "drmSyncobjTimelineWait"; then
    define_flags="$define_flags -DWINDOW_MANAGER_LIBDRM_HAS_SYNCOBJ_TIMELINE=1"

    if [ "$enable_drm" -eq 0 ]; then
        link_libraries="$link_libraries -ldrm"
    fi
fi

if [ "$enable_nested" -eq 0 ] && [ "$enable_drm" -eq 0 ]; then
    printf "Error: no display backend headers found for %s\n" "$operating_system" >&2
    exit 1
fi

protocol_directory="$output_directory/protocols"
mkdir -p "$protocol_directory"

generate_protocol_file() {
    scan_mode="$1"
    xml_path="$2"
    output_path="$3"

    if [ ! -f "$xml_path" ]; then
        printf "Error: missing Wayland protocol XML: %s\n" "$xml_path" >&2
        exit 1
    fi

    if [ ! -f "$output_path" ] || [ "$xml_path" -nt "$output_path" ]; then
        wayland-scanner "$scan_mode" "$xml_path" "$output_path"
    fi
}

compile_protocol_object() {
    source_path="$1"
    object_path="$2"

    if [ ! -f "$object_path" ] || [ "$source_path" -nt "$object_path" ]; then
        # shellcheck disable=SC2086
        "$compiler" -c "$source_path" -o "$object_path" $optimization_flags -std=c11 -Wall -Wextra
    fi
}

generate_protocol_file "server-header" "protocols/xdg-shell.xml" "$protocol_directory/xdg-shell-server-protocol.h"
generate_protocol_file "private-code" "protocols/xdg-shell.xml" "$protocol_directory/xdg-shell-protocol.c"

generate_protocol_file "server-header" "protocols/linux-dmabuf-v1.xml" "$protocol_directory/linux-dmabuf-v1-server-protocol.h"
generate_protocol_file "private-code" "protocols/linux-dmabuf-v1.xml" "$protocol_directory/linux-dmabuf-v1-protocol.c"

generate_protocol_file "server-header" "protocols/xdg-decoration-unstable-v1.xml" "$protocol_directory/xdg-decoration-unstable-v1-server-protocol.h"
generate_protocol_file "private-code" "protocols/xdg-decoration-unstable-v1.xml" "$protocol_directory/xdg-decoration-unstable-v1-protocol.c"

generate_protocol_file "server-header" "protocols/presentation-time.xml" "$protocol_directory/presentation-time-server-protocol.h"
generate_protocol_file "private-code" "protocols/presentation-time.xml" "$protocol_directory/presentation-time-protocol.c"

generate_protocol_file "server-header" "protocols/viewporter.xml" "$protocol_directory/viewporter-server-protocol.h"
generate_protocol_file "private-code" "protocols/viewporter.xml" "$protocol_directory/viewporter-protocol.c"

generate_protocol_file "server-header" "protocols/tablet-v2.xml" "$protocol_directory/tablet-v2-server-protocol.h"
generate_protocol_file "private-code" "protocols/tablet-v2.xml" "$protocol_directory/tablet-v2-protocol.c"

generate_protocol_file "server-header" "protocols/xdg-activation-v1.xml" "$protocol_directory/xdg-activation-v1-server-protocol.h"
generate_protocol_file "private-code" "protocols/xdg-activation-v1.xml" "$protocol_directory/xdg-activation-v1-protocol.c"

generate_protocol_file "server-header" "protocols/drm-lease-v1.xml" "$protocol_directory/drm-lease-v1-server-protocol.h"
generate_protocol_file "private-code" "protocols/drm-lease-v1.xml" "$protocol_directory/drm-lease-v1-protocol.c"

generate_protocol_file "server-header" "protocols/linux-drm-syncobj-v1.xml" "$protocol_directory/linux-drm-syncobj-v1-server-protocol.h"
generate_protocol_file "private-code" "protocols/linux-drm-syncobj-v1.xml" "$protocol_directory/linux-drm-syncobj-v1-protocol.c"

generate_protocol_file "server-header" "protocols/ext-session-lock-v1.xml" "$protocol_directory/ext-session-lock-v1-server-protocol.h"
generate_protocol_file "private-code" "protocols/ext-session-lock-v1.xml" "$protocol_directory/ext-session-lock-v1-protocol.c"

generate_protocol_file "server-header" "protocols/single-pixel-buffer-v1.xml" "$protocol_directory/single-pixel-buffer-v1-server-protocol.h"
generate_protocol_file "private-code" "protocols/single-pixel-buffer-v1.xml" "$protocol_directory/single-pixel-buffer-v1-protocol.c"

generate_protocol_file "server-header" "protocols/content-type-v1.xml" "$protocol_directory/content-type-v1-server-protocol.h"
generate_protocol_file "private-code" "protocols/content-type-v1.xml" "$protocol_directory/content-type-v1-protocol.c"

generate_protocol_file "server-header" "protocols/ext-idle-notify-v1.xml" "$protocol_directory/ext-idle-notify-v1-server-protocol.h"
generate_protocol_file "private-code" "protocols/ext-idle-notify-v1.xml" "$protocol_directory/ext-idle-notify-v1-protocol.c"

generate_protocol_file "server-header" "protocols/ext-foreign-toplevel-list-v1.xml" "$protocol_directory/ext-foreign-toplevel-list-v1-server-protocol.h"
generate_protocol_file "private-code" "protocols/ext-foreign-toplevel-list-v1.xml" "$protocol_directory/ext-foreign-toplevel-list-v1-protocol.c"

generate_protocol_file "server-header" "protocols/ext-image-capture-source-v1.xml" "$protocol_directory/ext-image-capture-source-v1-server-protocol.h"
generate_protocol_file "private-code" "protocols/ext-image-capture-source-v1.xml" "$protocol_directory/ext-image-capture-source-v1-protocol.c"

generate_protocol_file "server-header" "protocols/ext-image-copy-capture-v1.xml" "$protocol_directory/ext-image-copy-capture-v1-server-protocol.h"
generate_protocol_file "private-code" "protocols/ext-image-copy-capture-v1.xml" "$protocol_directory/ext-image-copy-capture-v1-protocol.c"

generate_protocol_file "server-header" "protocols/tearing-control-v1.xml" "$protocol_directory/tearing-control-v1-server-protocol.h"
generate_protocol_file "private-code" "protocols/tearing-control-v1.xml" "$protocol_directory/tearing-control-v1-protocol.c"

generate_protocol_file "server-header" "protocols/xwayland-shell-v1.xml" "$protocol_directory/xwayland-shell-v1-server-protocol.h"
generate_protocol_file "private-code" "protocols/xwayland-shell-v1.xml" "$protocol_directory/xwayland-shell-v1-protocol.c"

generate_protocol_file "server-header" "protocols/fractional-scale-v1.xml" "$protocol_directory/fractional-scale-v1-server-protocol.h"
generate_protocol_file "private-code" "protocols/fractional-scale-v1.xml" "$protocol_directory/fractional-scale-v1-protocol.c"

generate_protocol_file "server-header" "protocols/cursor-shape-v1.xml" "$protocol_directory/cursor-shape-v1-server-protocol.h"
generate_protocol_file "private-code" "protocols/cursor-shape-v1.xml" "$protocol_directory/cursor-shape-v1-protocol.c"

generate_protocol_file "server-header" "protocols/security-context-v1.xml" "$protocol_directory/security-context-v1-server-protocol.h"
generate_protocol_file "private-code" "protocols/security-context-v1.xml" "$protocol_directory/security-context-v1-protocol.c"

generate_protocol_file "server-header" "protocols/ext-transient-seat-v1.xml" "$protocol_directory/ext-transient-seat-v1-server-protocol.h"
generate_protocol_file "private-code" "protocols/ext-transient-seat-v1.xml" "$protocol_directory/ext-transient-seat-v1-protocol.c"

generate_protocol_file "server-header" "protocols/xdg-toplevel-drag-v1.xml" "$protocol_directory/xdg-toplevel-drag-v1-server-protocol.h"
generate_protocol_file "private-code" "protocols/xdg-toplevel-drag-v1.xml" "$protocol_directory/xdg-toplevel-drag-v1-protocol.c"

generate_protocol_file "server-header" "protocols/xdg-toplevel-icon-v1.xml" "$protocol_directory/xdg-toplevel-icon-v1-server-protocol.h"
generate_protocol_file "private-code" "protocols/xdg-toplevel-icon-v1.xml" "$protocol_directory/xdg-toplevel-icon-v1-protocol.c"

compile_protocol_object "$protocol_directory/xdg-shell-protocol.c" "$protocol_directory/xdg-shell-protocol.o"
compile_protocol_object "$protocol_directory/linux-dmabuf-v1-protocol.c" "$protocol_directory/linux-dmabuf-v1-protocol.o"
compile_protocol_object "$protocol_directory/xdg-decoration-unstable-v1-protocol.c" "$protocol_directory/xdg-decoration-unstable-v1-protocol.o"
compile_protocol_object "$protocol_directory/presentation-time-protocol.c" "$protocol_directory/presentation-time-protocol.o"
compile_protocol_object "$protocol_directory/viewporter-protocol.c" "$protocol_directory/viewporter-protocol.o"
compile_protocol_object "$protocol_directory/tablet-v2-protocol.c" "$protocol_directory/tablet-v2-protocol.o"
compile_protocol_object "$protocol_directory/xdg-activation-v1-protocol.c" "$protocol_directory/xdg-activation-v1-protocol.o"
compile_protocol_object "$protocol_directory/drm-lease-v1-protocol.c" "$protocol_directory/drm-lease-v1-protocol.o"
compile_protocol_object "$protocol_directory/linux-drm-syncobj-v1-protocol.c" "$protocol_directory/linux-drm-syncobj-v1-protocol.o"
compile_protocol_object "$protocol_directory/ext-session-lock-v1-protocol.c" "$protocol_directory/ext-session-lock-v1-protocol.o"
compile_protocol_object "$protocol_directory/single-pixel-buffer-v1-protocol.c" "$protocol_directory/single-pixel-buffer-v1-protocol.o"
compile_protocol_object "$protocol_directory/content-type-v1-protocol.c" "$protocol_directory/content-type-v1-protocol.o"
compile_protocol_object "$protocol_directory/ext-idle-notify-v1-protocol.c" "$protocol_directory/ext-idle-notify-v1-protocol.o"
compile_protocol_object "$protocol_directory/ext-foreign-toplevel-list-v1-protocol.c" "$protocol_directory/ext-foreign-toplevel-list-v1-protocol.o"
compile_protocol_object "$protocol_directory/ext-image-capture-source-v1-protocol.c" "$protocol_directory/ext-image-capture-source-v1-protocol.o"
compile_protocol_object "$protocol_directory/ext-image-copy-capture-v1-protocol.c" "$protocol_directory/ext-image-copy-capture-v1-protocol.o"
compile_protocol_object "$protocol_directory/tearing-control-v1-protocol.c" "$protocol_directory/tearing-control-v1-protocol.o"
compile_protocol_object "$protocol_directory/xwayland-shell-v1-protocol.c" "$protocol_directory/xwayland-shell-v1-protocol.o"
compile_protocol_object "$protocol_directory/fractional-scale-v1-protocol.c" "$protocol_directory/fractional-scale-v1-protocol.o"
compile_protocol_object "$protocol_directory/cursor-shape-v1-protocol.c" "$protocol_directory/cursor-shape-v1-protocol.o"
compile_protocol_object "$protocol_directory/security-context-v1-protocol.c" "$protocol_directory/security-context-v1-protocol.o"
compile_protocol_object "$protocol_directory/ext-transient-seat-v1-protocol.c" "$protocol_directory/ext-transient-seat-v1-protocol.o"
compile_protocol_object "$protocol_directory/xdg-toplevel-drag-v1-protocol.c" "$protocol_directory/xdg-toplevel-drag-v1-protocol.o"
compile_protocol_object "$protocol_directory/xdg-toplevel-icon-v1-protocol.c" "$protocol_directory/xdg-toplevel-icon-v1-protocol.o"

if [ "$enable_nested" -eq 1 ]; then
    generate_protocol_file "client-header" "protocols/xdg-shell.xml" "$protocol_directory/xdg-shell-client-protocol.h"
    generate_protocol_file "client-header" "protocols/tablet-v2.xml" "$protocol_directory/tablet-v2-client-protocol.h"
    generate_protocol_file "client-header" "protocols/viewporter.xml" "$protocol_directory/viewporter-client-protocol.h"
    generate_protocol_file "client-header" "protocols/fractional-scale-v1.xml" "$protocol_directory/fractional-scale-v1-client-protocol.h"

    # shellcheck disable=SC2086
    "$compiler" -c src/backends/nested_wayland_host.c -o "$output_directory/nested_wayland_host.o" \
        $optimization_flags -I"$protocol_directory" $include_flags -Wall -Wextra -pedantic -std=c11

    extra_objects="$extra_objects $output_directory/nested_wayland_host.o"
fi

editor_directory="${EDITOR_DIRECTORY:-../editor}"

if [ "$allow_libeditor" -eq 1 ] && [ -f "$editor_directory/include/editor.h" ] && [ -f "$editor_directory/src/lib.c" ]; then
    enable_libeditor=1
    define_flags="$define_flags -DWINDOW_MANAGER_ENABLE_LIBEDITOR=1"
    include_flags="$include_flags -I$editor_directory/include"

    libeditor_archive_path="$output_directory/libeditor.a"
    libeditor_object_path="$output_directory/libeditor.o"
    libeditor_localized_object_path="$output_directory/libeditor_localized.o"
    libeditor_stamp_path="$output_directory/libeditor.stamp"
    libeditor_stamp_value="$compiler|$optimization_flags|$editor_directory"
    rebuild_libeditor=0

    if [ ! -f "$libeditor_archive_path" ] || [ ! -f "$libeditor_stamp_path" ]; then
        rebuild_libeditor=1
    elif [ "$(cat "$libeditor_stamp_path")" != "$libeditor_stamp_value" ]; then
        rebuild_libeditor=1
    elif [ "$editor_directory/src/lib.c" -nt "$libeditor_archive_path" ] || [ "$editor_directory/include/editor.h" -nt "$libeditor_archive_path" ]; then
        rebuild_libeditor=1
    fi

    if [ "$rebuild_libeditor" -eq 1 ]; then
        # shellcheck disable=SC2086
        "$compiler" -c "$editor_directory/src/lib.c" -o "$libeditor_object_path" \
            $optimization_flags -fPIC -fvisibility=hidden \
            -DEDITOR_BUILDING_LIBRARY -DEDITOR_SHARED -DEDITOR_VERSION=\"1\" \
            -I"$editor_directory/include" -Wall -Wextra -pedantic -std=c11 -pthread

        if [ "$operating_system" = "Darwin" ]; then
            ld -r -exported_symbol '_editor_*' "$libeditor_object_path" -o "$libeditor_localized_object_path"
        elif command -v objcopy >/dev/null 2>&1; then
            objcopy --localize-hidden "$libeditor_object_path" "$libeditor_localized_object_path"
        else
            cp "$libeditor_object_path" "$libeditor_localized_object_path"
        fi

        rm -f "$libeditor_archive_path"
        ar rcs "$libeditor_archive_path" "$libeditor_localized_object_path"
        rm -f "$libeditor_object_path" "$libeditor_localized_object_path"
        printf "%s" "$libeditor_stamp_value" > "$libeditor_stamp_path"
    fi

    extra_objects="$extra_objects $libeditor_archive_path"
fi

printf "Building window_manager %s (%s, os=%s, nested=%d, drm=%d, udev=%d, freetype=%d, pam=%d, libpng=%d, libeditor=%d, xwayland=%d)\n" \
    "$window_manager_version" "$mode" "$operating_system" "$enable_nested" "$enable_drm" "$enable_udev" "$enable_freetype" "$enable_pam" "$enable_libpng" "$enable_libeditor" "$enable_xwayland"

# shellcheck disable=SC2086
"$compiler" src/main.c \
    $extra_objects \
    "$protocol_directory/xdg-shell-protocol.o" \
    "$protocol_directory/linux-dmabuf-v1-protocol.o" \
    "$protocol_directory/xdg-decoration-unstable-v1-protocol.o" \
    "$protocol_directory/presentation-time-protocol.o" \
    "$protocol_directory/viewporter-protocol.o" \
    "$protocol_directory/tablet-v2-protocol.o" \
    "$protocol_directory/xdg-activation-v1-protocol.o" \
    "$protocol_directory/drm-lease-v1-protocol.o" \
    "$protocol_directory/linux-drm-syncobj-v1-protocol.o" \
    "$protocol_directory/ext-session-lock-v1-protocol.o" \
    "$protocol_directory/single-pixel-buffer-v1-protocol.o" \
    "$protocol_directory/content-type-v1-protocol.o" \
    "$protocol_directory/ext-idle-notify-v1-protocol.o" \
    "$protocol_directory/ext-foreign-toplevel-list-v1-protocol.o" \
    "$protocol_directory/ext-image-capture-source-v1-protocol.o" \
    "$protocol_directory/ext-image-copy-capture-v1-protocol.o" \
    "$protocol_directory/tearing-control-v1-protocol.o" \
    "$protocol_directory/xwayland-shell-v1-protocol.o" \
    "$protocol_directory/fractional-scale-v1-protocol.o" \
    "$protocol_directory/cursor-shape-v1-protocol.o" \
    "$protocol_directory/security-context-v1-protocol.o" \
    "$protocol_directory/ext-transient-seat-v1-protocol.o" \
    "$protocol_directory/xdg-toplevel-drag-v1-protocol.o" \
    "$protocol_directory/xdg-toplevel-icon-v1-protocol.o" \
    -o "$output_directory/window_manager" \
    $optimization_flags "$version_define" $define_flags \
    -I"$protocol_directory" $include_flags $library_flags \
    -Wall -Wextra -pedantic -std=c11 \
    $link_libraries
