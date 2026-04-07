/*
 * mii_kindle_keyboard.h - Built-in virtual keyboard for Kindle e-ink
 *
 * Two layouts: GAMEPAD (arrows + common keys) and QWERTY (full Apple IIe keyboard).
 * Renders directly to the framebuffer; no external keyboard needed.
 */
#pragma once

#ifndef KEYBOARD_PREVIEW
#include "mii.h"
#endif

/* Keyboard layouts */
#define KEYBOARD_GAMEPAD 0
#define KEYBOARD_QWERTY  1

/* Special return codes from kindle_keyboard_touch() */
#define KBTOUCH_NONE    0
#define KBTOUCH_TOGGLE -1
#define KBTOUCH_EXIT   -2
#define KBTOUCH_MENU   -3
#define KBTOUCH_DISK   -4

/* Initialize keyboard. Call after kindle_fb_init().
 * fb_xres, fb_yres: screen dimensions for layout computation. */
void kindle_keyboard_init(int fb_xres, int fb_yres);

/* Draw the current keyboard layout to the framebuffer.
 * Call after rendering the game frame, before kindle_fb_update(). */
void kindle_keyboard_draw(void);

/* Check if (x,y) touch hits a keyboard button.
 * Returns the keycode (ASCII) to send to the emulator, or:
 *   KBTOUCH_NONE (0)  - no hit
 *   KBTOUCH_TOGGLE (-1) - layout toggled internally
 *   KBTOUCH_EXIT (-2)   - exit requested, caller handles quit
 */
int kindle_keyboard_touch(int x, int y);

/* Switch between GAMEPAD and QWERTY layouts */
void kindle_keyboard_toggle(void);

/* Get current layout */
int kindle_keyboard_get_layout(void);

/* Get the Y coordinate where the keyboard area starts */
int kindle_keyboard_get_top_y(void);

/* Get the monitor screen rect (where the game should render).
 * Call after kindle_keyboard_draw() has been called at least once. */
void kindle_keyboard_get_screen_rect(int *x, int *y, int *w, int *h);

/* Clear the pressed-key highlight and mark keyboard dirty */
void kindle_keyboard_clear_pressed(void);

/* Returns 1 if keyboard needs redrawing */
int kindle_keyboard_is_dirty(void);

/* Returns 1 if a key is currently shown as pressed */
int kindle_keyboard_has_pressed(void);
