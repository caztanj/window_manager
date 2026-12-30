#if defined(__has_include)
#if __has_include(<linux/input-event-codes.h>)
#include <linux/input-event-codes.h>
#elif __has_include(<dev/evdev/input-event-codes.h>)
#include <dev/evdev/input-event-codes.h>
#endif
#endif

/* Fallback definitions for standard evdev/Wayland input codes on non-Linux platforms. */
#ifndef KEY_1
#define KEY_1 2
#endif
#ifndef KEY_2
#define KEY_2 3
#endif
#ifndef KEY_3
#define KEY_3 4
#endif
#ifndef KEY_4
#define KEY_4 5
#endif
#ifndef KEY_5
#define KEY_5 6
#endif
#ifndef KEY_6
#define KEY_6 7
#endif
#ifndef KEY_7
#define KEY_7 8
#endif
#ifndef KEY_8
#define KEY_8 9
#endif
#ifndef KEY_9
#define KEY_9 10
#endif
#ifndef KEY_0
#define KEY_0 11
#endif
#ifndef KEY_Q
#define KEY_Q 16
#endif
#ifndef KEY_E
#define KEY_E 18
#endif
#ifndef KEY_ENTER
#define KEY_ENTER 28
#endif
#ifndef KEY_F
#define KEY_F 33
#endif
#ifndef KEY_H
#define KEY_H 35
#endif
#ifndef KEY_J
#define KEY_J 36
#endif
#ifndef KEY_K
#define KEY_K 37
#endif
#ifndef KEY_L
#define KEY_L 38
#endif
#ifndef KEY_SPACE
#define KEY_SPACE 57
#endif
#ifndef KEY_UP
#define KEY_UP 103
#endif
#ifndef KEY_DOWN
#define KEY_DOWN 108
#endif
#ifndef BTN_LEFT
#define BTN_LEFT 0x110
#endif
#ifndef BTN_RIGHT
#define BTN_RIGHT 0x111
#endif
#ifndef BTN_MIDDLE
#define BTN_MIDDLE 0x112
#endif
#ifndef BTN_STYLUS
#define BTN_STYLUS 0x14b
#endif
#ifndef BTN_STYLUS2
#define BTN_STYLUS2 0x14c
#endif
