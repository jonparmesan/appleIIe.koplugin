/*
 * mii_kindle_touch.h - Touchscreen input for Kindle (exit button + prompts)
 */
#pragma once

/* Touch poll results */
#define TOUCH_NONE     0
#define TOUCH_EXIT_BTN 1
#define TOUCH_YES      2
#define TOUCH_NO       3
#define TOUCH_KEYBOARD 4  /* keyboard button tapped, get key via kindle_touch_get_last_key() */
#define TOUCH_MENU     5  /* menu button tapped */
#define TOUCH_DISK     6  /* disk change button tapped */

/* Initialize touch input — auto-detect touchscreen device.
 * fb_xres, fb_yres: screen resolution for coordinate mapping.
 * Returns 0 on success, -1 if no touch device found. */
int  kindle_touch_init(int fb_xres, int fb_yres);

/* Non-blocking poll for touch taps. Returns TOUCH_* constant. */
int  kindle_touch_poll(void);

/* Close touch device */
void kindle_touch_close(void);

/* Register hit regions (screen coordinates) */
void kindle_touch_set_exit_btn(int x, int y, int w, int h);
void kindle_touch_set_prompt_btns(int yes_x, int yes_y, int yes_w, int yes_h,
                                  int no_x, int no_y, int no_w, int no_h);
void kindle_touch_clear_prompt_btns(void);

/* Get the last screen coordinates from a touch event */
void kindle_touch_get_last_xy(int *x, int *y);

/* Get the keycode from the last TOUCH_KEYBOARD event */
int kindle_touch_get_last_key(void);
