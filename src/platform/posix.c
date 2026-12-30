#include <fcntl.h>
#include <limits.h>
#include <pwd.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#if defined(WINDOW_MANAGER_ENABLE_DRM_KMS_BACKEND)
#include <xf86drm.h>
#endif

u64 platform_get_time_nanoseconds(void) {
    struct timespec timestamp = { 0 };

    if (clock_gettime(CLOCK_MONOTONIC, &timestamp) != 0) {
        return 0;
    }

    return (u64)timestamp.tv_sec * 1000000000ULL + (u64)timestamp.tv_nsec;
}

u64 platform_get_time_milliseconds(void) {
    return platform_get_time_nanoseconds() / 1000000ULL;
}

bool platform_format_local_clock(char *output, int output_capacity, bool show_seconds) {
    if (output == NULL || output_capacity <= 0) return false;

    time_t now = time(NULL);

    if (now == (time_t)-1) {
        output[0] = '\0';
        return false;
    }

    struct tm local_time = { 0 };

    if (localtime_r(&now, &local_time) == NULL) {
        output[0] = '\0';
        return false;
    }

    const char *format = show_seconds ? "%H:%M:%S" : "%H:%M";
    size_t written     = strftime(output, (size_t)output_capacity, format, &local_time);

    if (written == 0) {
        output[0] = '\0';
        return false;
    }

    return true;
}

bool platform_is_path_separator(u8 byte) {
    return byte == '/';
}

static char *posix_build_application_subdirectory(const char *environment_variable, const char *fallback_home_prefix, const char *subdirectory_suffix, Allocator allocator) {
    const char *base_path = getenv(environment_variable);

    if (base_path != NULL && base_path[0] != '\0') {
        int base_length   = (int)strlen(base_path);
        int suffix_length = (int)strlen(subdirectory_suffix);
        s64 total_size    = (s64)base_length + 1 + (s64)suffix_length + 1;
        char *buffer      = memory_allocate_uninitialized(allocator, total_size);

        snprintf(buffer, (size_t)total_size, "%s/%s", base_path, subdirectory_suffix);

        return buffer;
    }

    const char *home_directory = getenv("HOME");

    if (home_directory == NULL || home_directory[0] == '\0') {
        return NULL;
    }

    int home_length   = (int)strlen(home_directory);
    int prefix_length = (int)strlen(fallback_home_prefix);
    int suffix_length = (int)strlen(subdirectory_suffix);
    s64 total_size    = (s64)home_length + 1 + (s64)prefix_length + 1 + (s64)suffix_length + 1;
    char *buffer      = memory_allocate_uninitialized(allocator, total_size);

    snprintf(buffer, (size_t)total_size, "%s/%s/%s", home_directory, fallback_home_prefix, subdirectory_suffix);

    return buffer;
}

char *platform_get_config_directory(Allocator allocator) {
#if defined(__APPLE__)
    return posix_build_application_subdirectory("XDG_CONFIG_HOME", "Library/Application Support", "window_manager", allocator);
#else
    return posix_build_application_subdirectory("XDG_CONFIG_HOME", ".config", "window_manager", allocator);
#endif
}

bool platform_create_directory(const char *path) {
    if (path == NULL || path[0] == '\0') return false;

    if (mkdir(path, 0755) == 0) return true;

    if (errno == EEXIST || errno == EACCES || errno == EROFS || errno == EPERM || errno == EISDIR) {
        return platform_get_file_info(path).is_directory;
    }

    return false;
}

Platform_File_Info platform_get_file_info(const char *path) {
    Platform_File_Info info = { 0 };

    if (path == NULL || path[0] == '\0') return info;

    struct stat file_status = { 0 };

    if (stat(path, &file_status) != 0) {
        return info;
    }

    info.exists          = true;
    info.is_directory    = S_ISDIR(file_status.st_mode);
    info.is_regular_file = S_ISREG(file_status.st_mode);
    info.byte_size       = (s64)file_status.st_size;

    return info;
}

Platform_File_Read_Status platform_read_text_file(const char *path, Allocator allocator, bool reject_binary, String *output_content, int *output_error_number) {
    if (output_error_number != NULL) *output_error_number = 0;

    if (output_content != NULL) *output_content = (String) { 0 };

    if (path == NULL || path[0] == '\0') return PLATFORM_FILE_READ_NOT_FOUND;

    struct stat file_status = { 0 };

    if (stat(path, &file_status) != 0) {
        if (output_error_number != NULL) *output_error_number = errno;
        if (errno == ENOENT || errno == ENOTDIR) return PLATFORM_FILE_READ_NOT_FOUND;
        if (errno == EACCES || errno == EPERM) return PLATFORM_FILE_READ_PERMISSION_DENIED;
        return PLATFORM_FILE_READ_ERROR;
    }

    if (S_ISDIR(file_status.st_mode)) return PLATFORM_FILE_READ_IS_DIRECTORY;
    if (!S_ISREG(file_status.st_mode)) return PLATFORM_FILE_READ_NOT_REGULAR_FILE;

    const s64 maximum_bytes = (s64)64 * 1024 * 1024;

    if ((s64)file_status.st_size > maximum_bytes) return PLATFORM_FILE_READ_TOO_LARGE;

    FILE *file = fopen(path, "rb");

    if (file == NULL) {
        if (output_error_number != NULL) *output_error_number = errno;
        if (errno == EACCES || errno == EPERM) return PLATFORM_FILE_READ_PERMISSION_DENIED;
        return PLATFORM_FILE_READ_ERROR;
    }

    int expected_size = (int)file_status.st_size;
    String content    = string_new_with_capacity_and_allocator(MAX(1, expected_size), allocator);

    if (expected_size > 0) {
        size_t bytes_read = fread(content.data, 1, (size_t)expected_size, file);

        if (bytes_read != (size_t)expected_size && ferror(file)) {
            if (output_error_number != NULL) *output_error_number = errno;
            string_free(&content);
            fclose(file);
            return PLATFORM_FILE_READ_ERROR;
        }

        content.count = (int)bytes_read;
    }

    fclose(file);

    if (reject_binary && bytes_look_binary(content.data, content.count)) {
        string_free(&content);
        return PLATFORM_FILE_READ_BINARY;
    }

    if (output_content != NULL) {
        *output_content = content;
    } else {
        string_free(&content);
    }

    return PLATFORM_FILE_READ_OK;
}

bool platform_read_entire_file(const char *path, Allocator allocator, String *output_content) {
    return platform_read_text_file(path, allocator, false, output_content, NULL) == PLATFORM_FILE_READ_OK;
}

bool platform_write_file_atomically(const char *destination_path, const u8 *bytes, s64 byte_count) {
    if (destination_path == NULL || destination_path[0] == '\0' || byte_count < 0) return false;
    if (byte_count > 0 && bytes == NULL) return false;

    const char *last_slash = strrchr(destination_path, '/');
    size_t directory_length = (last_slash != NULL) ? (size_t)(last_slash - destination_path + 1) : 0;
    const char *suffix      = ".window_manager_tmp_XXXXXX";
    size_t suffix_length    = strlen(suffix);
    char temporary_path[PATH_MAX];

    if (directory_length + suffix_length + 1 >= sizeof(temporary_path)) {
        return false;
    }

    if (directory_length > 0) {
        memcpy(temporary_path, destination_path, directory_length);
    }

    memcpy(temporary_path + directory_length, suffix, suffix_length + 1);

    int file_descriptor = mkstemp(temporary_path);

    if (file_descriptor < 0) {
        return false;
    }

    s64 remaining    = byte_count;
    const u8 *cursor = bytes;
    bool succeeded   = true;

    while (remaining > 0) {
        ssize_t written = write(file_descriptor, cursor, (size_t)remaining);

        if (written > 0) {
            cursor    += written;
            remaining -= (s64)written;
            continue;
        }

        if (written == -1 && errno == EINTR) continue;

        succeeded = false;
        break;
    }

    if (succeeded) {
        while (fsync(file_descriptor) != 0) {
            if (errno == EINTR) continue;
            if (errno == EINVAL || errno == EROFS || errno == ENOTSUP) break;
            succeeded = false;
            break;
        }
    }

    if (close(file_descriptor) != 0) {
        succeeded = false;
    }

    if (!succeeded) {
        unlink(temporary_path);
        return false;
    }

    if (rename(temporary_path, destination_path) != 0) {
        unlink(temporary_path);
        return false;
    }

    return true;
}

static bool posix_set_close_on_exec(int file_descriptor) {
    int flags = fcntl(file_descriptor, F_GETFD, 0);

    if (flags < 0) return false;

    return fcntl(file_descriptor, F_SETFD, flags | FD_CLOEXEC) == 0;
}

static int posix_create_unlinked_temporary_file(void) {
    static u64 anonymous_file_counter = 0;
    char template_path[PATH_MAX];
    const char *runtime_directory = getenv("XDG_RUNTIME_DIR");

    if (runtime_directory == NULL || runtime_directory[0] == '\0') {
        runtime_directory = "/tmp";
    }

    anonymous_file_counter += 1;
    int length = snprintf(template_path, sizeof(template_path), "%s/window_manager_shm_%ld_%llu_XXXXXX",
                          runtime_directory, (long)getpid(), (unsigned long long)anonymous_file_counter);

    if (length <= 0 || length >= (int)sizeof(template_path)) {
        return -1;
    }

    int file_descriptor = mkstemp(template_path);

    if (file_descriptor < 0) {
        return -1;
    }

    unlink(template_path);

    if (!posix_set_close_on_exec(file_descriptor)) {
        close(file_descriptor);
        return -1;
    }

    return file_descriptor;
}

int platform_create_anonymous_file(s64 byte_size) {
    if (byte_size < 0) return -1;

    int file_descriptor = platform_create_anonymous_file_descriptor_raw();

    if (file_descriptor < 0) {
        file_descriptor = posix_create_unlinked_temporary_file();
    }

    if (file_descriptor < 0) {
        return -1;
    }

    if (byte_size > 0) {
        int truncate_result;

        do {
            truncate_result = ftruncate(file_descriptor, (off_t)byte_size);
        } while (truncate_result < 0 && errno == EINTR);

        if (truncate_result < 0) {
            close(file_descriptor);
            return -1;
        }
    }

    return file_descriptor;
}

static void posix_reap_child_processes(int signal_number) {
    UNUSED(signal_number);

    int saved_errno = errno;

    while (waitpid(-1, NULL, WNOHANG) > 0) {
    }

    errno = saved_errno;
}

void platform_install_child_reaper(void) {
    struct sigaction action = { 0 };

    action.sa_handler = posix_reap_child_processes;
    action.sa_flags   = SA_RESTART | SA_NOCLDSTOP;

    sigemptyset(&action.sa_mask);
    sigaction(SIGCHLD, &action, NULL);
}

static char posix_xwayland_display_name[32] = "";

void platform_set_xwayland_display_name(const char *display_name) {
    if (display_name == NULL || display_name[0] == '\0') {
        posix_xwayland_display_name[0] = '\0';
        return;
    }

    snprintf(posix_xwayland_display_name, sizeof(posix_xwayland_display_name), "%s", display_name);
}

bool platform_spawn_client_process_with_activation_token(const char *command, const char *wayland_socket_name, const char *activation_token) {
    if (command == NULL || command[0] == '\0') return false;

    pid_t process_id = fork();

    if (process_id < 0) {
        fprintf(stderr, "Error: failed to fork process for '%s': %s\n", command, strerror(errno));
        return false;
    }

    if (process_id == 0) {
        setsid();

        if (wayland_socket_name != NULL && wayland_socket_name[0] != '\0') {
            setenv("WAYLAND_DISPLAY", wayland_socket_name, 1);
        }

        if (activation_token != NULL && activation_token[0] != '\0') {
            setenv("XDG_ACTIVATION_TOKEN", activation_token, 1);
        } else {
            unsetenv("XDG_ACTIVATION_TOKEN");
        }

        if (posix_xwayland_display_name[0] != '\0') {
            setenv("DISPLAY", posix_xwayland_display_name, 1);
        } else {
            unsetenv("DISPLAY");
        }

        sigset_t empty_mask;
        sigemptyset(&empty_mask);
        sigprocmask(SIG_SETMASK, &empty_mask, NULL);

        signal(SIGCHLD, SIG_DFL);
        signal(SIGINT, SIG_DFL);
        signal(SIGTERM, SIG_DFL);
        signal(SIGPIPE, SIG_DFL);

        execl("/bin/sh", "sh", "-c", command, (char *)NULL);
        _exit(127);
    }

    return true;
}

bool platform_spawn_client_process(const char *command, const char *wayland_socket_name) {
    return platform_spawn_client_process_with_activation_token(command, wayland_socket_name, NULL);
}

void platform_secure_zero_memory(void *pointer, size_t byte_count) {
    if (pointer == NULL || byte_count == 0) return;

    volatile u8 *cursor = (volatile u8 *)pointer;

    for (size_t i = 0; i < byte_count; i++) {
        cursor[i] = 0;
    }
}

bool platform_get_current_username(char *output, int output_capacity) {
    if (output == NULL || output_capacity <= 0) return false;

    output[0] = '\0';

    struct passwd *password_entry = getpwuid(getuid());

    if (password_entry != NULL && password_entry->pw_name != NULL && password_entry->pw_name[0] != '\0') {
        int length = snprintf(output, (size_t)output_capacity, "%s", password_entry->pw_name);
        return length > 0 && length < output_capacity;
    }

    const char *environment_user = getenv("USER");

    if (environment_user != NULL && environment_user[0] != '\0') {
        int length = snprintf(output, (size_t)output_capacity, "%s", environment_user);
        return length > 0 && length < output_capacity;
    }

    return false;
}

bool platform_start_user_authentication(const char *password, int *output_result_file_descriptor) {
    if (password == NULL || output_result_file_descriptor == NULL) return false;

    *output_result_file_descriptor = -1;

    char username[128];

    if (!platform_get_current_username(username, (int)sizeof(username))) {
        return false;
    }

    int result_pipe[2] = { -1, -1 };

    if (pipe(result_pipe) != 0) {
        return false;
    }

    posix_set_close_on_exec(result_pipe[0]);
    posix_set_close_on_exec(result_pipe[1]);

    pid_t process_id = fork();

    if (process_id < 0) {
        close(result_pipe[0]);
        close(result_pipe[1]);
        return false;
    }

    if (process_id == 0) {
        close(result_pipe[0]);

        sigset_t empty_mask;
        sigemptyset(&empty_mask);
        sigprocmask(SIG_SETMASK, &empty_mask, NULL);

        signal(SIGCHLD, SIG_DFL);
        signal(SIGINT, SIG_DFL);
        signal(SIGTERM, SIG_DFL);
        signal(SIGPIPE, SIG_DFL);

        char password_copy[256];
        snprintf(password_copy, sizeof(password_copy), "%s", password);

        bool authenticated = platform_authenticate_user_sync(username, password_copy);
        platform_secure_zero_memory(password_copy, sizeof(password_copy));

        u8 result_byte  = authenticated ? 1 : 0;
        ssize_t written = write(result_pipe[1], &result_byte, 1);
        UNUSED(written);

        close(result_pipe[1]);
        _exit(0);
    }

    close(result_pipe[1]);
    *output_result_file_descriptor = result_pipe[0];
    return true;
}

bool platform_command_exists_in_path(const char *command_name) {
    if (command_name == NULL || command_name[0] == '\0') return false;

    if (strchr(command_name, '/') != NULL) {
        return access(command_name, X_OK) == 0;
    }

    const char *path_environment = getenv("PATH");

    if (path_environment == NULL || path_environment[0] == '\0') {
        return false;
    }

    const char *cursor = path_environment;

    while (*cursor != '\0') {
        const char *separator   = strchr(cursor, ':');
        size_t directory_length = separator ? (size_t)(separator - cursor) : strlen(cursor);
        char candidate_path[PATH_MAX];

        if (directory_length > 0 && directory_length + 1 + strlen(command_name) + 1 < sizeof(candidate_path)) {
            memcpy(candidate_path, cursor, directory_length);
            candidate_path[directory_length] = '/';
            strcpy(candidate_path + directory_length + 1, command_name);

            if (access(candidate_path, X_OK) == 0) {
                return true;
            }
        }

        if (separator == NULL) break;

        cursor = separator + 1;
    }

    return false;
}

static bool posix_pick_first_existing_path(const char *const *candidates, int candidate_count, char *output_path, int output_capacity) {
    if (output_path == NULL || output_capacity <= 0) return false;

    for (int i = 0; i < candidate_count; i++) {
        if (candidates[i] == NULL || candidates[i][0] == '\0') continue;

        if (access(candidates[i], F_OK) == 0) {
            int length = snprintf(output_path, (size_t)output_capacity, "%s", candidates[i]);
            return length > 0 && length < output_capacity;
        }
    }

    return false;
}

bool platform_find_primary_drm_device_path(char *output_path, int output_capacity) {
    if (output_path == NULL || output_capacity <= 0) return false;

#if defined(WINDOW_MANAGER_ENABLE_DRM_KMS_BACKEND)
    drmDevicePtr devices[16];
    int device_count = drmGetDevices2(0, devices, 16);

    if (device_count > 0) {
        char fallback_path[PATH_MAX] = { 0 };
        bool found_boot_vga          = false;

        for (int i = 0; i < device_count; i++) {
            drmDevicePtr device = devices[i];

            if (!(device->available_nodes & (1 << DRM_NODE_PRIMARY))) continue;

            const char *primary_node = device->nodes[DRM_NODE_PRIMARY];

            if (primary_node == NULL || primary_node[0] == '\0') continue;

            if (device->bustype == DRM_BUS_PCI && device->businfo.pci != NULL &&
                platform_is_boot_vga_pci_device(device->businfo.pci->domain,
                                                device->businfo.pci->bus,
                                                device->businfo.pci->dev,
                                                device->businfo.pci->func)) {
                int length = snprintf(output_path, (size_t)output_capacity, "%s", primary_node);
                found_boot_vga = (length > 0 && length < output_capacity);
                break;
            }

            if (fallback_path[0] == '\0') {
                snprintf(fallback_path, sizeof(fallback_path), "%s", primary_node);
            }
        }

        drmFreeDevices(devices, device_count);

        if (found_boot_vga) return true;

        if (fallback_path[0] != '\0') {
            int length = snprintf(output_path, (size_t)output_capacity, "%s", fallback_path);
            return length > 0 && length < output_capacity;
        }
    }
#endif

    return platform_find_fallback_drm_primary_device_path(output_path, output_capacity);
}

bool platform_find_drm_render_node_path(char *output_path, int output_capacity) {
    if (output_path == NULL || output_capacity <= 0) return false;

#if defined(WINDOW_MANAGER_ENABLE_DRM_KMS_BACKEND)
    drmDevicePtr devices[16];
    int device_count = drmGetDevices2(0, devices, 16);

    if (device_count > 0) {
        char fallback_path[PATH_MAX] = { 0 };
        bool found_render_node       = false;

        for (int i = 0; i < device_count; i++) {
            drmDevicePtr device = devices[i];

            if (!(device->available_nodes & (1 << DRM_NODE_RENDER))) continue;

            const char *render_node = device->nodes[DRM_NODE_RENDER];

            if (render_node == NULL || render_node[0] == '\0') continue;

            if (device->bustype == DRM_BUS_PCI && device->businfo.pci != NULL &&
                platform_is_boot_vga_pci_device(device->businfo.pci->domain,
                                                device->businfo.pci->bus,
                                                device->businfo.pci->dev,
                                                device->businfo.pci->func)) {
                int length = snprintf(output_path, (size_t)output_capacity, "%s", render_node);
                found_render_node = (length > 0 && length < output_capacity);
                break;
            }

            if (fallback_path[0] == '\0') {
                snprintf(fallback_path, sizeof(fallback_path), "%s", render_node);
            }
        }

        drmFreeDevices(devices, device_count);

        if (found_render_node) return true;

        if (fallback_path[0] != '\0') {
            int length = snprintf(output_path, (size_t)output_capacity, "%s", fallback_path);
            return length > 0 && length < output_capacity;
        }
    }
#endif

    return platform_find_fallback_drm_render_node_path(output_path, output_capacity);
}
