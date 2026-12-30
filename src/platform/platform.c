#include "input_codes.c"
#include "drm_formats.c"

typedef struct platform_file_info {
    bool exists;
    bool is_directory;
    bool is_regular_file;
    s64 byte_size;
} Platform_File_Info;

typedef enum {
    PLATFORM_FILE_READ_OK,
    PLATFORM_FILE_READ_NOT_FOUND,
    PLATFORM_FILE_READ_PERMISSION_DENIED,
    PLATFORM_FILE_READ_IS_DIRECTORY,
    PLATFORM_FILE_READ_NOT_REGULAR_FILE,
    PLATFORM_FILE_READ_TOO_LARGE,
    PLATFORM_FILE_READ_BINARY,
    PLATFORM_FILE_READ_ERROR,
} Platform_File_Read_Status;

#define BINARY_FILE_PROBE_BYTES 8192

static bool bytes_look_binary(const u8 *bytes, int byte_count) {
    if (!bytes || byte_count <= 0) return false;

    int probe_length = MIN(byte_count, BINARY_FILE_PROBE_BYTES);

    if (memchr(bytes, '\0', (size_t)probe_length) != NULL) {
        return true;
    }

    int control_byte_count = 0;

    for (int i = 0; i < probe_length; i++) {
        u8 byte = bytes[i];

        if ((byte < 0x20 && byte != '\t' && byte != '\n' && byte != '\r' && byte != '\f' && byte != '\v' && byte != 0x1B) || byte == 0x7F) {
            control_byte_count += 1;
        }
    }

    if (probe_length >= 16 && control_byte_count * 10 > probe_length) {
        return true;
    }

    return false;
}

const char *platform_get_operating_system_name(void);
u64 platform_get_time_nanoseconds(void);
u64 platform_get_time_milliseconds(void);
bool platform_format_local_clock(char *output, int output_capacity, bool show_seconds);
char *platform_get_config_directory(Allocator allocator);
bool platform_is_path_separator(u8 byte);
bool platform_create_directory(const char *path);
Platform_File_Info platform_get_file_info(const char *path);
Platform_File_Read_Status platform_read_text_file(const char *path, Allocator allocator, bool reject_binary, String *output_content, int *output_error_number);
bool platform_read_entire_file(const char *path, Allocator allocator, String *output_content);
bool platform_write_file_atomically(const char *destination_path, const u8 *bytes, s64 byte_count);
void platform_secure_zero_memory(void *pointer, size_t byte_count);
bool platform_get_current_username(char *output, int output_capacity);
bool platform_authenticate_user_sync(const char *username, const char *password);
bool platform_start_user_authentication(const char *password, int *output_result_file_descriptor);
int platform_create_anonymous_file_descriptor_raw(void);
int platform_create_anonymous_file(s64 byte_size);
void platform_install_child_reaper(void);
void platform_set_xwayland_display_name(const char *display_name);
bool platform_spawn_client_process_with_activation_token(const char *command, const char *wayland_socket_name, const char *activation_token);
bool platform_spawn_client_process(const char *command, const char *wayland_socket_name);
bool platform_command_exists_in_path(const char *command_name);
bool platform_is_boot_vga_pci_device(u16 domain, u8 bus, u8 device, u8 function);
bool platform_find_fallback_drm_primary_device_path(char *output_path, int output_capacity);
bool platform_find_fallback_drm_render_node_path(char *output_path, int output_capacity);
const char *const *platform_get_default_input_device_paths(int *output_count);
bool platform_find_primary_drm_device_path(char *output_path, int output_capacity);
bool platform_find_drm_render_node_path(char *output_path, int output_capacity);

#if defined(__linux__) || defined(__OpenBSD__) || defined(__FreeBSD__) || defined(__NetBSD__) || defined(__DragonFly__) || defined(__APPLE__)
#include "posix.c"
#else
#error "Unsupported platform"
#endif

#if defined(__linux__)
#include "linux.c"
#elif defined(__OpenBSD__)
#include "openbsd.c"
#else
#include "generic_unix.c"
#endif
