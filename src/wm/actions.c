#include <xkbcommon/xkbcommon-keysyms.h>

#define KEYBINDING_MODIFIER_MOD     (1U << 0)
#define KEYBINDING_MODIFIER_SUPER   (1U << 1)
#define KEYBINDING_MODIFIER_ALT     (1U << 2)
#define KEYBINDING_MODIFIER_CONTROL (1U << 3)
#define KEYBINDING_MODIFIER_SHIFT   (1U << 4)

typedef struct keybinding_shortcut {
    u32 modifiers;
    u32 keysym;
} Keybinding_Shortcut;

static inline bool keybinding_shortcut_equals(Keybinding_Shortcut left, Keybinding_Shortcut right) {
    return left.modifiers == right.modifiers && left.keysym == right.keysym;
}

typedef enum {
    ACTION_NONE = -1,
    ACTION_SPAWN_TERMINAL = 0,
    ACTION_CLOSE_WINDOW,
    ACTION_LOCK_SCREEN,
    ACTION_TOGGLE_LAUNCHER,
    ACTION_QUIT,
    ACTION_FOCUS_NEXT,
    ACTION_FOCUS_PREVIOUS,
    ACTION_SWAP_NEXT,
    ACTION_SWAP_PREVIOUS,
    ACTION_PROMOTE_TO_MASTER,
    ACTION_SHRINK_MASTER,
    ACTION_GROW_MASTER,
    ACTION_TOGGLE_FLOATING,
    ACTION_TOGGLE_FULLSCREEN,
    ACTION_SWITCH_WORKSPACE_1,
    ACTION_SWITCH_WORKSPACE_2,
    ACTION_SWITCH_WORKSPACE_3,
    ACTION_SWITCH_WORKSPACE_4,
    ACTION_SWITCH_WORKSPACE_5,
    ACTION_SWITCH_WORKSPACE_6,
    ACTION_SWITCH_WORKSPACE_7,
    ACTION_SWITCH_WORKSPACE_8,
    ACTION_SWITCH_WORKSPACE_9,
    ACTION_SWITCH_WORKSPACE_10,
    ACTION_MOVE_TO_WORKSPACE_1,
    ACTION_MOVE_TO_WORKSPACE_2,
    ACTION_MOVE_TO_WORKSPACE_3,
    ACTION_MOVE_TO_WORKSPACE_4,
    ACTION_MOVE_TO_WORKSPACE_5,
    ACTION_MOVE_TO_WORKSPACE_6,
    ACTION_MOVE_TO_WORKSPACE_7,
    ACTION_MOVE_TO_WORKSPACE_8,
    ACTION_MOVE_TO_WORKSPACE_9,
    ACTION_MOVE_TO_WORKSPACE_10,
    ACTION_COUNT,
} Action_Id;

typedef void (*Action_Procedure)(int argument);

typedef struct action {
    Action_Id id;
    const char *name;
    const char *label;
    Action_Procedure procedure;
    int argument;
} Action;

typedef struct keybinding {
    Keybinding_Shortcut shortcut;
    Action_Id action_id;
} Keybinding;

ARRAY_OF(Keybinding, keybinding, Keybinding)

struct actions_state {
    Array_Keybinding active_keybindings;
};

#define actions_state (active_window_manager_context->actions_module_state)

bool wayland_activation_create_compositor_token(int workspace_index, const char *application_identifier, char *output_token, size_t output_capacity);

static void action_spawn_terminal(int argument) {
    UNUSED(argument);

    char activation_token[ACTIVATION_TOKEN_STRING_LENGTH];
    bool has_token = wayland_activation_create_compositor_token(window_state->active_workspace_index, NULL, activation_token, sizeof(activation_token));
    platform_spawn_client_process_with_activation_token(settings.terminal_command, wayland_state->socket_name, has_token ? activation_token : NULL);
}

static void action_close_window(int argument) {
    UNUSED(argument);
    window_close_focused();
}

void lock_screen_lock(void);
void launcher_toggle(void);

static void action_lock_screen(int argument) {
    UNUSED(argument);
    lock_screen_lock();
}

static void action_toggle_launcher(int argument) {
    UNUSED(argument);
    launcher_toggle();
}

static void action_quit(int argument) {
    UNUSED(argument);
    quit = true;
}

static void action_focus_next(int argument) {
    UNUSED(argument);
    window_cycle_focus(1);
}

static void action_focus_previous(int argument) {
    UNUSED(argument);
    window_cycle_focus(-1);
}

static void action_swap_next(int argument) {
    UNUSED(argument);
    window_swap_tiled_in_workspace(1);
}

static void action_swap_previous(int argument) {
    UNUSED(argument);
    window_swap_tiled_in_workspace(-1);
}

static void action_promote_to_master(int argument) {
    UNUSED(argument);
    window_promote_focused_to_master();
}

static void action_shrink_master(int argument) {
    UNUSED(argument);
    window_adjust_master_ratio(-0.05f);
}

static void action_grow_master(int argument) {
    UNUSED(argument);
    window_adjust_master_ratio(0.05f);
}

static void action_toggle_floating(int argument) {
    UNUSED(argument);
    window_toggle_floating(window_get_focused());
}

static void action_toggle_fullscreen(int argument) {
    UNUSED(argument);
    window_toggle_fullscreen(window_get_focused());
}

static void action_switch_workspace(int workspace_index) {
    if (workspace_index >= 0 && workspace_index < settings.workspace_count) {
        window_switch_workspace(workspace_index);
    }
}

static void action_move_to_workspace(int workspace_index) {
    if (workspace_index >= 0 && workspace_index < settings.workspace_count) {
        window_move_focused_to_workspace(workspace_index);
    }
}

const Action actions[ACTION_COUNT] = {
    [ACTION_SPAWN_TERMINAL]      = { ACTION_SPAWN_TERMINAL,      "spawn_terminal",      "Spawn Terminal",          action_spawn_terminal,    0 },
    [ACTION_CLOSE_WINDOW]        = { ACTION_CLOSE_WINDOW,        "close_window",        "Close Focused Window",    action_close_window,      0 },
    [ACTION_LOCK_SCREEN]         = { ACTION_LOCK_SCREEN,         "lock_screen",         "Lock Screen",                action_lock_screen,       0 },
    [ACTION_TOGGLE_LAUNCHER]     = { ACTION_TOGGLE_LAUNCHER,     "toggle_launcher",     "Toggle Application Launcher", action_toggle_launcher,   0 },
    [ACTION_QUIT]                = { ACTION_QUIT,                "quit",                "Quit Compositor",            action_quit,              0 },
    [ACTION_FOCUS_NEXT]          = { ACTION_FOCUS_NEXT,          "focus_next",          "Focus Next Window",       action_focus_next,        0 },
    [ACTION_FOCUS_PREVIOUS]      = { ACTION_FOCUS_PREVIOUS,      "focus_previous",      "Focus Previous Window",   action_focus_previous,    0 },
    [ACTION_SWAP_NEXT]           = { ACTION_SWAP_NEXT,           "swap_next",           "Swap Tiled Window Down",  action_swap_next,         0 },
    [ACTION_SWAP_PREVIOUS]       = { ACTION_SWAP_PREVIOUS,       "swap_previous",       "Swap Tiled Window Up",    action_swap_previous,     0 },
    [ACTION_PROMOTE_TO_MASTER]   = { ACTION_PROMOTE_TO_MASTER,   "promote_to_master",   "Promote to Master",       action_promote_to_master, 0 },
    [ACTION_SHRINK_MASTER]       = { ACTION_SHRINK_MASTER,       "shrink_master",       "Shrink Master Ratio",     action_shrink_master,     0 },
    [ACTION_GROW_MASTER]         = { ACTION_GROW_MASTER,         "grow_master",         "Grow Master Ratio",       action_grow_master,       0 },
    [ACTION_TOGGLE_FLOATING]     = { ACTION_TOGGLE_FLOATING,     "toggle_floating",     "Toggle Floating Mode",    action_toggle_floating,   0 },
    [ACTION_TOGGLE_FULLSCREEN]   = { ACTION_TOGGLE_FULLSCREEN,   "toggle_fullscreen",   "Toggle Fullscreen",       action_toggle_fullscreen, 0 },
    [ACTION_SWITCH_WORKSPACE_1]  = { ACTION_SWITCH_WORKSPACE_1,  "switch_workspace_1",  "Switch to Workspace 1",   action_switch_workspace,  0 },
    [ACTION_SWITCH_WORKSPACE_2]  = { ACTION_SWITCH_WORKSPACE_2,  "switch_workspace_2",  "Switch to Workspace 2",   action_switch_workspace,  1 },
    [ACTION_SWITCH_WORKSPACE_3]  = { ACTION_SWITCH_WORKSPACE_3,  "switch_workspace_3",  "Switch to Workspace 3",   action_switch_workspace,  2 },
    [ACTION_SWITCH_WORKSPACE_4]  = { ACTION_SWITCH_WORKSPACE_4,  "switch_workspace_4",  "Switch to Workspace 4",   action_switch_workspace,  3 },
    [ACTION_SWITCH_WORKSPACE_5]  = { ACTION_SWITCH_WORKSPACE_5,  "switch_workspace_5",  "Switch to Workspace 5",   action_switch_workspace,  4 },
    [ACTION_SWITCH_WORKSPACE_6]  = { ACTION_SWITCH_WORKSPACE_6,  "switch_workspace_6",  "Switch to Workspace 6",   action_switch_workspace,  5 },
    [ACTION_SWITCH_WORKSPACE_7]  = { ACTION_SWITCH_WORKSPACE_7,  "switch_workspace_7",  "Switch to Workspace 7",   action_switch_workspace,  6 },
    [ACTION_SWITCH_WORKSPACE_8]  = { ACTION_SWITCH_WORKSPACE_8,  "switch_workspace_8",  "Switch to Workspace 8",   action_switch_workspace,  7 },
    [ACTION_SWITCH_WORKSPACE_9]  = { ACTION_SWITCH_WORKSPACE_9,  "switch_workspace_9",  "Switch to Workspace 9",   action_switch_workspace,  8 },
    [ACTION_SWITCH_WORKSPACE_10] = { ACTION_SWITCH_WORKSPACE_10, "switch_workspace_10", "Switch to Workspace 10",  action_switch_workspace,  9 },
    [ACTION_MOVE_TO_WORKSPACE_1] = { ACTION_MOVE_TO_WORKSPACE_1, "move_to_workspace_1", "Move to Workspace 1",     action_move_to_workspace, 0 },
    [ACTION_MOVE_TO_WORKSPACE_2] = { ACTION_MOVE_TO_WORKSPACE_2, "move_to_workspace_2", "Move to Workspace 2",     action_move_to_workspace, 1 },
    [ACTION_MOVE_TO_WORKSPACE_3] = { ACTION_MOVE_TO_WORKSPACE_3, "move_to_workspace_3", "Move to Workspace 3",     action_move_to_workspace, 2 },
    [ACTION_MOVE_TO_WORKSPACE_4] = { ACTION_MOVE_TO_WORKSPACE_4, "move_to_workspace_4", "Move to Workspace 4",     action_move_to_workspace, 3 },
    [ACTION_MOVE_TO_WORKSPACE_5] = { ACTION_MOVE_TO_WORKSPACE_5, "move_to_workspace_5", "Move to Workspace 5",     action_move_to_workspace, 4 },
    [ACTION_MOVE_TO_WORKSPACE_6] = { ACTION_MOVE_TO_WORKSPACE_6, "move_to_workspace_6", "Move to Workspace 6",     action_move_to_workspace, 5 },
    [ACTION_MOVE_TO_WORKSPACE_7] = { ACTION_MOVE_TO_WORKSPACE_7, "move_to_workspace_7", "Move to Workspace 7",     action_move_to_workspace, 6 },
    [ACTION_MOVE_TO_WORKSPACE_8] = { ACTION_MOVE_TO_WORKSPACE_8, "move_to_workspace_8", "Move to Workspace 8",     action_move_to_workspace, 7 },
    [ACTION_MOVE_TO_WORKSPACE_9] = { ACTION_MOVE_TO_WORKSPACE_9, "move_to_workspace_9", "Move to Workspace 9",     action_move_to_workspace, 8 },
    [ACTION_MOVE_TO_WORKSPACE_10]= { ACTION_MOVE_TO_WORKSPACE_10,"move_to_workspace_10","Move to Workspace 10",    action_move_to_workspace, 9 },
};

_Static_assert(sizeof(actions) / sizeof(actions[0]) == ACTION_COUNT, "actions table must match ACTION_COUNT");

const Keybinding default_keybindings[] = {
    { { KEYBINDING_MODIFIER_MOD,                                XKB_KEY_Return }, ACTION_SPAWN_TERMINAL      },
    { { KEYBINDING_MODIFIER_MOD,                                XKB_KEY_q      }, ACTION_CLOSE_WINDOW        },
    { { KEYBINDING_MODIFIER_MOD | KEYBINDING_MODIFIER_SHIFT,    XKB_KEY_l      }, ACTION_LOCK_SCREEN         },
    { { KEYBINDING_MODIFIER_MOD,                                XKB_KEY_d      }, ACTION_TOGGLE_LAUNCHER     },
    { { KEYBINDING_MODIFIER_MOD | KEYBINDING_MODIFIER_SHIFT,    XKB_KEY_e      }, ACTION_QUIT                },
    { { KEYBINDING_MODIFIER_MOD,                                XKB_KEY_j      }, ACTION_FOCUS_NEXT          },
    { { KEYBINDING_MODIFIER_MOD,                                XKB_KEY_Down   }, ACTION_FOCUS_NEXT          },
    { { KEYBINDING_MODIFIER_MOD,                                XKB_KEY_k      }, ACTION_FOCUS_PREVIOUS      },
    { { KEYBINDING_MODIFIER_MOD,                                XKB_KEY_Up     }, ACTION_FOCUS_PREVIOUS      },
    { { KEYBINDING_MODIFIER_MOD | KEYBINDING_MODIFIER_SHIFT,    XKB_KEY_j      }, ACTION_SWAP_NEXT           },
    { { KEYBINDING_MODIFIER_MOD | KEYBINDING_MODIFIER_SHIFT,    XKB_KEY_k      }, ACTION_SWAP_PREVIOUS       },
    { { KEYBINDING_MODIFIER_MOD | KEYBINDING_MODIFIER_SHIFT,    XKB_KEY_Return }, ACTION_PROMOTE_TO_MASTER   },
    { { KEYBINDING_MODIFIER_MOD,                                XKB_KEY_h      }, ACTION_SHRINK_MASTER       },
    { { KEYBINDING_MODIFIER_MOD,                                XKB_KEY_l      }, ACTION_GROW_MASTER         },
    { { KEYBINDING_MODIFIER_MOD,                                XKB_KEY_space  }, ACTION_TOGGLE_FLOATING     },
    { { KEYBINDING_MODIFIER_MOD,                                XKB_KEY_f      }, ACTION_TOGGLE_FULLSCREEN   },
    { { KEYBINDING_MODIFIER_MOD,                                XKB_KEY_1      }, ACTION_SWITCH_WORKSPACE_1  },
    { { KEYBINDING_MODIFIER_MOD,                                XKB_KEY_2      }, ACTION_SWITCH_WORKSPACE_2  },
    { { KEYBINDING_MODIFIER_MOD,                                XKB_KEY_3      }, ACTION_SWITCH_WORKSPACE_3  },
    { { KEYBINDING_MODIFIER_MOD,                                XKB_KEY_4      }, ACTION_SWITCH_WORKSPACE_4  },
    { { KEYBINDING_MODIFIER_MOD,                                XKB_KEY_5      }, ACTION_SWITCH_WORKSPACE_5  },
    { { KEYBINDING_MODIFIER_MOD,                                XKB_KEY_6      }, ACTION_SWITCH_WORKSPACE_6  },
    { { KEYBINDING_MODIFIER_MOD,                                XKB_KEY_7      }, ACTION_SWITCH_WORKSPACE_7  },
    { { KEYBINDING_MODIFIER_MOD,                                XKB_KEY_8      }, ACTION_SWITCH_WORKSPACE_8  },
    { { KEYBINDING_MODIFIER_MOD,                                XKB_KEY_9      }, ACTION_SWITCH_WORKSPACE_9  },
    { { KEYBINDING_MODIFIER_MOD,                                XKB_KEY_0      }, ACTION_SWITCH_WORKSPACE_10 },
    { { KEYBINDING_MODIFIER_MOD | KEYBINDING_MODIFIER_SHIFT,    XKB_KEY_1      }, ACTION_MOVE_TO_WORKSPACE_1 },
    { { KEYBINDING_MODIFIER_MOD | KEYBINDING_MODIFIER_SHIFT,    XKB_KEY_2      }, ACTION_MOVE_TO_WORKSPACE_2 },
    { { KEYBINDING_MODIFIER_MOD | KEYBINDING_MODIFIER_SHIFT,    XKB_KEY_3      }, ACTION_MOVE_TO_WORKSPACE_3 },
    { { KEYBINDING_MODIFIER_MOD | KEYBINDING_MODIFIER_SHIFT,    XKB_KEY_4      }, ACTION_MOVE_TO_WORKSPACE_4 },
    { { KEYBINDING_MODIFIER_MOD | KEYBINDING_MODIFIER_SHIFT,    XKB_KEY_5      }, ACTION_MOVE_TO_WORKSPACE_5 },
    { { KEYBINDING_MODIFIER_MOD | KEYBINDING_MODIFIER_SHIFT,    XKB_KEY_6      }, ACTION_MOVE_TO_WORKSPACE_6 },
    { { KEYBINDING_MODIFIER_MOD | KEYBINDING_MODIFIER_SHIFT,    XKB_KEY_7      }, ACTION_MOVE_TO_WORKSPACE_7 },
    { { KEYBINDING_MODIFIER_MOD | KEYBINDING_MODIFIER_SHIFT,    XKB_KEY_8      }, ACTION_MOVE_TO_WORKSPACE_8 },
    { { KEYBINDING_MODIFIER_MOD | KEYBINDING_MODIFIER_SHIFT,    XKB_KEY_9      }, ACTION_MOVE_TO_WORKSPACE_9 },
    { { KEYBINDING_MODIFIER_MOD | KEYBINDING_MODIFIER_SHIFT,    XKB_KEY_0      }, ACTION_MOVE_TO_WORKSPACE_10 },
};

const int default_keybinding_count = (int)(sizeof(default_keybindings) / sizeof(default_keybindings[0]));

static char actions_ascii_to_lower(char character) {
    if (character >= 'A' && character <= 'Z') {
        return (char)(character - 'A' + 'a');
    }

    return character;
}

static bool string_equals_cstring_case_insensitive(String text, const char *cstring) {
    int length = (int)strlen(cstring);

    if (text.count != length) return false;

    for (int i = 0; i < length; i++) {
        if (actions_ascii_to_lower((char)text.data[i]) != actions_ascii_to_lower(cstring[i])) {
            return false;
        }
    }

    return true;
}

static const Action *find_action_by_name(String name) {
    for (int i = 0; i < ACTION_COUNT; i++) {
        if (string_equals_cstring(name, actions[i].name)) {
            return &actions[i];
        }
    }

    return NULL;
}

int format_keybinding_shortcut(Keybinding_Shortcut shortcut, char *output, int output_capacity) {
    if (output == NULL || output_capacity <= 0) return 0;

    output[0] = '\0';

    if (shortcut.keysym == 0) return 0;

    int written = 0;

    if ((shortcut.modifiers & KEYBINDING_MODIFIER_MOD) != 0) {
        int added = snprintf(output + written, (size_t)(output_capacity - written), "Mod+");
        if (added > 0) written = MIN(output_capacity - 1, written + added);
    }

    if ((shortcut.modifiers & KEYBINDING_MODIFIER_SUPER) != 0) {
        int added = snprintf(output + written, (size_t)(output_capacity - written), "Super+");
        if (added > 0) written = MIN(output_capacity - 1, written + added);
    }

    if ((shortcut.modifiers & KEYBINDING_MODIFIER_CONTROL) != 0) {
        int added = snprintf(output + written, (size_t)(output_capacity - written), "Ctrl+");
        if (added > 0) written = MIN(output_capacity - 1, written + added);
    }

    if ((shortcut.modifiers & KEYBINDING_MODIFIER_ALT) != 0) {
        int added = snprintf(output + written, (size_t)(output_capacity - written), "Alt+");
        if (added > 0) written = MIN(output_capacity - 1, written + added);
    }

    if ((shortcut.modifiers & KEYBINDING_MODIFIER_SHIFT) != 0) {
        int added = snprintf(output + written, (size_t)(output_capacity - written), "Shift+");
        if (added > 0) written = MIN(output_capacity - 1, written + added);
    }

    const char *base_name    = NULL;
    char single_character[2] = { 0, 0 };
    char function_name[16]   = { 0 };

    switch (shortcut.keysym) {
        case XKB_KEY_Return:    base_name = "Enter"; break;
        case XKB_KEY_Tab:       base_name = "Tab"; break;
        case XKB_KEY_BackSpace: base_name = "Backspace"; break;
        case XKB_KEY_Delete:    base_name = "Delete"; break;
        case XKB_KEY_Escape:    base_name = "Esc"; break;
        case XKB_KEY_space:     base_name = "Space"; break;
        case XKB_KEY_Home:      base_name = "Home"; break;
        case XKB_KEY_End:       base_name = "End"; break;
        case XKB_KEY_Page_Up:   base_name = "PageUp"; break;
        case XKB_KEY_Page_Down: base_name = "PageDown"; break;
        case XKB_KEY_Up:        base_name = "Up"; break;
        case XKB_KEY_Down:      base_name = "Down"; break;
        case XKB_KEY_Left:      base_name = "Left"; break;
        case XKB_KEY_Right:     base_name = "Right"; break;
        default:
            if (shortcut.keysym >= XKB_KEY_F1 && shortcut.keysym <= XKB_KEY_F12) {
                snprintf(function_name, sizeof(function_name), "F%u", (unsigned int)(shortcut.keysym - XKB_KEY_F1 + 1));
                base_name = function_name;
            } else if (shortcut.keysym >= 'a' && shortcut.keysym <= 'z') {
                single_character[0] = (char)(shortcut.keysym - 'a' + 'A');
                base_name           = single_character;
            } else if (shortcut.keysym >= 33 && shortcut.keysym <= 126) {
                single_character[0] = (char)shortcut.keysym;
                base_name           = single_character;
            }

            break;
    }

    if (base_name != NULL && written < output_capacity - 1) {
        int added = snprintf(output + written, (size_t)(output_capacity - written), "%s", base_name);
        if (added > 0) written = MIN(output_capacity - 1, written + added);
    }

    return written;
}

bool parse_keybinding_shortcut(String shortcut, Keybinding_Shortcut *output_shortcut) {
    if (output_shortcut == NULL || shortcut.count <= 0) return false;

    u32 modifiers = 0;
    int position  = 0;
    String token  = { 0 };

    while (position <= shortcut.count) {
        int next_plus = -1;

        for (int i = position; i < shortcut.count; i++) {
            if (shortcut.data[i] == '+') {
                next_plus = i;
                break;
            }
        }

        if (next_plus == position && next_plus + 1 == shortcut.count) {
            token    = slice(shortcut, position, 1);
            position = shortcut.count + 1;
        } else if (next_plus >= 0) {
            token    = string_trim_ascii_whitespace(slice(shortcut, position, next_plus - position));
            position = next_plus + 1;
        } else {
            token    = string_trim_ascii_whitespace(slice(shortcut, position, shortcut.count - position));
            position = shortcut.count + 1;
        }

        if (token.count == 0) continue;

        if (position <= shortcut.count) {
            if (string_equals_cstring_case_insensitive(token, "Mod")) {
                modifiers |= KEYBINDING_MODIFIER_MOD;
            } else if (string_equals_cstring_case_insensitive(token, "Super") ||
                       string_equals_cstring_case_insensitive(token, "Logo") ||
                       string_equals_cstring_case_insensitive(token, "Cmd") ||
                       string_equals_cstring_case_insensitive(token, "Command")) {
                modifiers |= KEYBINDING_MODIFIER_SUPER;
            } else if (string_equals_cstring_case_insensitive(token, "Ctrl") ||
                       string_equals_cstring_case_insensitive(token, "Control")) {
                modifiers |= KEYBINDING_MODIFIER_CONTROL;
            } else if (string_equals_cstring_case_insensitive(token, "Alt") ||
                       string_equals_cstring_case_insensitive(token, "Opt") ||
                       string_equals_cstring_case_insensitive(token, "Option")) {
                modifiers |= KEYBINDING_MODIFIER_ALT;
            } else if (string_equals_cstring_case_insensitive(token, "Shift")) {
                modifiers |= KEYBINDING_MODIFIER_SHIFT;
            } else {
                return false;
            }
        }
    }

    if (token.count == 0) return false;

    u32 keysym = 0;

    if (string_equals_cstring_case_insensitive(token, "Enter") || string_equals_cstring_case_insensitive(token, "Return")) {
        keysym = XKB_KEY_Return;
    } else if (string_equals_cstring_case_insensitive(token, "Tab")) {
        keysym = XKB_KEY_Tab;
    } else if (string_equals_cstring_case_insensitive(token, "Backspace")) {
        keysym = XKB_KEY_BackSpace;
    } else if (string_equals_cstring_case_insensitive(token, "Delete")) {
        keysym = XKB_KEY_Delete;
    } else if (string_equals_cstring_case_insensitive(token, "Esc") || string_equals_cstring_case_insensitive(token, "Escape")) {
        keysym = XKB_KEY_Escape;
    } else if (string_equals_cstring_case_insensitive(token, "Space")) {
        keysym = XKB_KEY_space;
    } else if (string_equals_cstring_case_insensitive(token, "Home")) {
        keysym = XKB_KEY_Home;
    } else if (string_equals_cstring_case_insensitive(token, "End")) {
        keysym = XKB_KEY_End;
    } else if (string_equals_cstring_case_insensitive(token, "PageUp")) {
        keysym = XKB_KEY_Page_Up;
    } else if (string_equals_cstring_case_insensitive(token, "PageDown")) {
        keysym = XKB_KEY_Page_Down;
    } else if (string_equals_cstring_case_insensitive(token, "Up")) {
        keysym = XKB_KEY_Up;
    } else if (string_equals_cstring_case_insensitive(token, "Down")) {
        keysym = XKB_KEY_Down;
    } else if (string_equals_cstring_case_insensitive(token, "Left")) {
        keysym = XKB_KEY_Left;
    } else if (string_equals_cstring_case_insensitive(token, "Right")) {
        keysym = XKB_KEY_Right;
    } else if ((token.data[0] == 'F' || token.data[0] == 'f') && (token.count == 2 || token.count == 3)) {
        int function_number = 0;
        bool valid_digits   = true;

        for (int i = 1; i < token.count; i++) {
            if (token.data[i] < '0' || token.data[i] > '9') {
                valid_digits = false;
                break;
            }

            function_number = function_number * 10 + (int)(token.data[i] - '0');
        }

        if (!valid_digits || function_number < 1 || function_number > 12) {
            return false;
        }

        keysym = (u32)(XKB_KEY_F1 + (function_number - 1));
    } else if (token.count == 1 && token.data[0] >= 33 && token.data[0] <= 126) {
        u8 character = token.data[0];

        if (character >= 'A' && character <= 'Z') {
            character = (u8)(character - 'A' + 'a');
        }

        keysym = (u32)character;
    } else {
        return false;
    }

    *output_shortcut = (Keybinding_Shortcut) {
        .modifiers = modifiers,
        .keysym    = keysym,
    };

    return true;
}

void ensure_active_keybindings_initialized(void) {
    if (actions_state->active_keybindings.data == NULL) {
        actions_state->active_keybindings = array_keybinding_new();
    }

    if (actions_state->active_keybindings.count > 0) return;

    for (int i = 0; i < default_keybinding_count; i++) {
        array_keybinding_add(&actions_state->active_keybindings, default_keybindings[i]);
    }
}

void actions_state_initialize(void) {
    actions_state->active_keybindings = array_keybinding_new();
    reset_keybindings_to_defaults_for_settings_load();
}

void actions_state_shutdown(void) {
    array_keybinding_free(&actions_state->active_keybindings);
}

static void set_active_keybinding(Keybinding_Shortcut shortcut, Action_Id action_id) {
    ensure_active_keybindings_initialized();

    for (int i = 0; i < actions_state->active_keybindings.count; i++) {
        if (keybinding_shortcut_equals(actions_state->active_keybindings.data[i].shortcut, shortcut)) {
            actions_state->active_keybindings.data[i].action_id = action_id;
            return;
        }
    }

    array_keybinding_add(&actions_state->active_keybindings, (Keybinding) {
        .shortcut  = shortcut,
        .action_id = action_id,
    });
}

static void remove_all_keybindings_for_action_internal(Action_Id action_id) {
    for (int i = 0; i < actions_state->active_keybindings.count; i++) {
        if (actions_state->active_keybindings.data[i].action_id == action_id) {
            actions_state->active_keybindings.data[i].action_id = ACTION_NONE;
        }
    }
}

static int collect_shortcuts_for_action_from_array(const Keybinding *bindings, int binding_count, Action_Id action_id, Keybinding_Shortcut *output_shortcuts, int maximum_shortcuts) {
    int count = 0;

    for (int i = 0; i < binding_count; i++) {
        if (bindings[i].action_id != action_id) continue;

        Keybinding_Shortcut shortcut = bindings[i].shortcut;
        bool duplicate               = false;

        for (int existing_index = 0; existing_index < count; existing_index++) {
            if (keybinding_shortcut_equals(output_shortcuts[existing_index], shortcut)) {
                duplicate = true;
                break;
            }
        }

        if (!duplicate && count < maximum_shortcuts) {
            output_shortcuts[count++] = shortcut;
        }
    }

    return count;
}

static int collect_action_shortcuts(Action_Id action_id, Keybinding_Shortcut *output_shortcuts, int maximum_shortcuts) {
    const Keybinding *bindings = (actions_state->active_keybindings.count > 0) ? actions_state->active_keybindings.data : default_keybindings;
    int binding_count          = (actions_state->active_keybindings.count > 0) ? actions_state->active_keybindings.count : default_keybinding_count;

    return collect_shortcuts_for_action_from_array(bindings, binding_count, action_id, output_shortcuts, maximum_shortcuts);
}

static int collect_default_action_shortcuts(Action_Id action_id, Keybinding_Shortcut *output_shortcuts, int maximum_shortcuts) {
    return collect_shortcuts_for_action_from_array(default_keybindings, default_keybinding_count, action_id, output_shortcuts, maximum_shortcuts);
}

bool is_action_keybinding_modified(Action_Id action_id) {
    Keybinding_Shortcut active_shortcuts[16];
    Keybinding_Shortcut default_shortcuts[16];

    int active_count  = collect_action_shortcuts(action_id, active_shortcuts, 16);
    int default_count = collect_default_action_shortcuts(action_id, default_shortcuts, 16);

    if (active_count != default_count) return true;

    for (int i = 0; i < active_count; i++) {
        bool found = false;

        for (int other_index = 0; other_index < default_count; other_index++) {
            if (keybinding_shortcut_equals(active_shortcuts[i], default_shortcuts[other_index])) {
                found = true;
                break;
            }
        }

        if (!found) return true;
    }

    return false;
}

void reset_keybindings_to_defaults_for_settings_load(void) {
    if (actions_state->active_keybindings.data == NULL) {
        actions_state->active_keybindings = array_keybinding_new();
    }

    actions_state->active_keybindings.count = 0;

    for (int i = 0; i < default_keybinding_count; i++) {
        array_keybinding_add(&actions_state->active_keybindings, default_keybindings[i]);
    }
}

void parse_keybindings_settings_line(String line) {
    Split_From_Left_Result pair = split_from_left(line, '=');

    if (!pair.found) return;

    String left_side  = string_trim_ascii_whitespace(pair.left);
    String right_side = string_trim_ascii_whitespace(pair.right);

    if (left_side.count == 0 || right_side.count == 0) return;

    ensure_active_keybindings_initialized();

    const Action *action = find_action_by_name(left_side);

    if (action != NULL) {
        remove_all_keybindings_for_action_internal(action->id);

        if (string_equals_cstring_case_insensitive(right_side, "none")) {
            return;
        }

        int position = 0;

        while (position < right_side.count) {
            while (position < right_side.count && (right_side.data[position] == ' ' || right_side.data[position] == '\t')) {
                position += 1;
            }

            if (position >= right_side.count) break;

            int token_start = position;

            while (position < right_side.count && right_side.data[position] != ' ' && right_side.data[position] != '\t') {
                position += 1;
            }

            String token = slice(right_side, token_start, position - token_start);

            if (token.count > 1 && token.data[token.count - 1] == ',' && token.data[token.count - 2] != '+') {
                token = slice(token, 0, token.count - 1);
            }

            Keybinding_Shortcut parsed_shortcut = { 0 };

            if (parse_keybinding_shortcut(token, &parsed_shortcut)) {
                set_active_keybinding(parsed_shortcut, action->id);
            }
        }

        return;
    }

    Keybinding_Shortcut legacy_shortcut = { 0 };

    if (!parse_keybinding_shortcut(left_side, &legacy_shortcut)) return;

    if (string_equals_cstring_case_insensitive(right_side, "none")) {
        set_active_keybinding(legacy_shortcut, ACTION_NONE);
        return;
    }

    const Action *legacy_action = find_action_by_name(right_side);

    if (legacy_action != NULL) {
        set_active_keybinding(legacy_shortcut, legacy_action->id);
    }
}

void append_keybindings_to_settings_content(String *content) {
    if (content == NULL) return;

    bool has_modified_keybinding = false;

    for (int i = 0; i < ACTION_COUNT; i++) {
        if (is_action_keybinding_modified((Action_Id)i)) {
            has_modified_keybinding = true;
            break;
        }
    }

    if (!has_modified_keybinding) return;

    string_append_cstring(content, "\n[keybindings]\n");

    for (int i = 0; i < ACTION_COUNT; i++) {
        Action_Id action_id = (Action_Id)i;

        if (!is_action_keybinding_modified(action_id)) continue;

        Keybinding_Shortcut shortcuts[16];
        int shortcut_count = collect_action_shortcuts(action_id, shortcuts, 16);

        string_append_cstring(content, actions[i].name);
        string_append_cstring(content, " = ");

        if (shortcut_count == 0) {
            string_append_cstring(content, "none\n");
            continue;
        }

        for (int shortcut_index = 0; shortcut_index < shortcut_count; shortcut_index++) {
            char formatted_shortcut[64];
            format_keybinding_shortcut(shortcuts[shortcut_index], formatted_shortcut, (int)sizeof(formatted_shortcut));

            if (formatted_shortcut[0] == '\0') continue;

            if (shortcut_index > 0) {
                string_append_byte(content, ' ');
            }

            string_append_cstring(content, formatted_shortcut);
        }

        string_append_byte(content, '\n');
    }
}

void load_user_keybindings(void) {
    if (settings_had_keybindings_section && actions_state->active_keybindings.count > 0) {
        return;
    }

    ensure_active_keybindings_initialized();

    char *config_directory = get_settings_directory_with_allocator(temporary_allocator);

    if (config_directory == NULL || config_directory[0] == '\0') {
        return;
    }

    int directory_length   = (int)strlen(config_directory);
    char *keybindings_path = memory_allocate_uninitialized(temporary_allocator, (s64)directory_length + 13);

    snprintf(keybindings_path, (size_t)directory_length + 13, "%s/keybindings", config_directory);

    String content = { 0 };

    if (!platform_read_entire_file(keybindings_path, temporary_allocator, &content)) {
        return;
    }

    int line_start = 0;

    while (line_start < content.count) {
        int line_end = line_start;

        while (line_end < content.count && content.data[line_end] != '\n') {
            line_end += 1;
        }

        String line = string_trim_ascii_whitespace(slice(content, line_start, line_end - line_start));
        line_start  = (line_end < content.count) ? (line_end + 1) : content.count;

        if (line.count == 0 || line.data[0] == '#') continue;

        parse_keybindings_settings_line(line);
    }
}

static u32 resolve_keybinding_modifiers(u32 modifiers) {
    u32 resolved = modifiers & ~KEYBINDING_MODIFIER_MOD;

    if ((modifiers & KEYBINDING_MODIFIER_MOD) != 0) {
        resolved |= settings.use_alt_modifier ? KEYBINDING_MODIFIER_ALT : KEYBINDING_MODIFIER_SUPER;
    }

    return resolved;
}

static bool action_is_available(Action_Id action_id) {
    if (action_id <= ACTION_NONE || action_id >= ACTION_COUNT) return false;

    if (action_id >= ACTION_SWITCH_WORKSPACE_1 && action_id <= ACTION_SWITCH_WORKSPACE_10) {
        return actions[action_id].argument < settings.workspace_count;
    }

    if (action_id >= ACTION_MOVE_TO_WORKSPACE_1 && action_id <= ACTION_MOVE_TO_WORKSPACE_10) {
        return actions[action_id].argument < settings.workspace_count;
    }

    return true;
}

Action_Id find_action_for_key_event(u32 active_modifiers, u32 base_keysym) {
    const Keybinding *bindings = (actions_state->active_keybindings.count > 0) ? actions_state->active_keybindings.data : default_keybindings;
    int binding_count          = (actions_state->active_keybindings.count > 0) ? actions_state->active_keybindings.count : default_keybinding_count;

    for (int i = 0; i < binding_count; i++) {
        Action_Id action_id = bindings[i].action_id;

        if (!action_is_available(action_id)) continue;

        u32 resolved_modifiers = resolve_keybinding_modifiers(bindings[i].shortcut.modifiers);

        if (resolved_modifiers == active_modifiers && bindings[i].shortcut.keysym == base_keysym) {
            return action_id;
        }
    }

    return ACTION_NONE;
}

bool execute_keybinding_for_key_event(u32 active_modifiers, u32 base_keysym) {
    Action_Id action_id = find_action_for_key_event(active_modifiers, base_keysym);

    if (action_id <= ACTION_NONE || action_id >= ACTION_COUNT) return false;

    if (actions[action_id].procedure != NULL) {
        actions[action_id].procedure(actions[action_id].argument);
        return true;
    }

    return false;
}
