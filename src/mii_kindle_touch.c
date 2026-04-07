/*
 * mii_kindle_touch.c - Touchscreen input for on-screen exit button
 *
 * Auto-detects the Kindle touchscreen via /dev/input/eventN,
 * reads multitouch Protocol B events, maps coordinates to screen
 * pixels, and hit-tests against registered button regions.
 */
#include "mii_kindle_touch.h"
#include "mii_kindle_keyboard.h"

#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/time.h>
#include <unistd.h>

#define BITS_PER_LONG (sizeof(unsigned long) * 8)
#define NLONGS(x) (((x) + BITS_PER_LONG - 1) / BITS_PER_LONG)
#define TEST_BIT(bit, array) \
	((array)[(bit) / BITS_PER_LONG] & (1UL << ((bit) % BITS_PER_LONG)))

/* Touch device state */
static int touch_fd = -1;
static int scr_xres = 0;
static int scr_yres = 0;
static int touch_min_x = 0, touch_max_x = 1;
static int touch_min_y = 0, touch_max_y = 1;
static int swap_axes = 0;

/* MT Protocol B tracking */
static int cur_slot = 0;
static int pending_x = -1;
static int pending_y = -1;
static int finger_down = 0;

/* Debounce: ignore taps for 500ms after a hit */
static long last_hit_ms = 0;
#define DEBOUNCE_MS 500

/* Last touch screen coordinates and keyboard key result */
static int last_sx = -1, last_sy = -1;
static int last_key = 0;

/* Hit region */
struct hit_rect {
	int x, y, w, h;
	int active;
};

static struct hit_rect exit_btn  = { 0, 0, 0, 0, 0 };
static struct hit_rect yes_btn   = { 0, 0, 0, 0, 0 };
static struct hit_rect no_btn    = { 0, 0, 0, 0, 0 };

static long
now_ms(void)
{
	struct timeval tv;
	gettimeofday(&tv, NULL);
	return tv.tv_sec * 1000L + tv.tv_usec / 1000;
}

static int
map_x(int raw)
{
	int min = swap_axes ? touch_min_y : touch_min_x;
	int max = swap_axes ? touch_max_y : touch_max_x;
	if (max == min) return 0;
	return (raw - min) * scr_xres / (max - min);
}

static int
map_y(int raw)
{
	int min = swap_axes ? touch_min_x : touch_min_y;
	int max = swap_axes ? touch_max_x : touch_max_y;
	if (max == min) return 0;
	return (raw - min) * scr_yres / (max - min);
}

static int
hit_test(int sx, int sy, const struct hit_rect *r)
{
	if (!r->active) return 0;
	return sx >= r->x && sx < r->x + r->w &&
	       sy >= r->y && sy < r->y + r->h;
}

int
kindle_touch_init(int fb_xres, int fb_yres)
{
	scr_xres = fb_xres;
	scr_yres = fb_yres;

	char path[64];
	for (int i = 0; i < 10; i++) {
		snprintf(path, sizeof(path), "/dev/input/event%d", i);
		int fd = open(path, O_RDONLY | O_NONBLOCK);
		if (fd < 0) continue;

		/* Check for EV_ABS capability */
		unsigned long evbits[NLONGS(EV_MAX)] = {0};
		if (ioctl(fd, EVIOCGBIT(0, sizeof(evbits)), evbits) < 0) {
			close(fd);
			continue;
		}
		if (!TEST_BIT(EV_ABS, evbits)) {
			close(fd);
			continue;
		}

		/* Check for multitouch position axes */
		unsigned long absbits[NLONGS(ABS_MAX)] = {0};
		if (ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(absbits)), absbits) < 0) {
			close(fd);
			continue;
		}
		if (!TEST_BIT(ABS_MT_POSITION_X, absbits) ||
		    !TEST_BIT(ABS_MT_POSITION_Y, absbits)) {
			close(fd);
			continue;
		}

		/* Found a multitouch device — read axis ranges */
		struct input_absinfo abs_x, abs_y;
		ioctl(fd, EVIOCGABS(ABS_MT_POSITION_X), &abs_x);
		ioctl(fd, EVIOCGABS(ABS_MT_POSITION_Y), &abs_y);

		touch_min_x = abs_x.minimum;
		touch_max_x = abs_x.maximum;
		touch_min_y = abs_y.minimum;
		touch_max_y = abs_y.maximum;

		/* Detect rotation: if touch X range matches screen Y (portrait
		 * touch on landscape display or vice versa), swap axes */
		int touch_w = touch_max_x - touch_min_x;
		int touch_h = touch_max_y - touch_min_y;
		if (touch_w > 0 && touch_h > 0 && scr_xres > 0 && scr_yres > 0) {
			float touch_ratio = (float)touch_w / touch_h;
			float screen_ratio = (float)scr_xres / scr_yres;
			/* If ratios are inverted (e.g. touch is landscape,
			 * screen is portrait), swap axes */
			if ((touch_ratio > 1.0f) != (screen_ratio > 1.0f))
				swap_axes = 1;
		}

		touch_fd = fd;
		fprintf(stderr, "kindle_touch: %s (x=%d..%d, y=%d..%d, swap=%d)\n",
			path, touch_min_x, touch_max_x,
			touch_min_y, touch_max_y, swap_axes);
		return 0;
	}

	fprintf(stderr, "kindle_touch: no touchscreen found\n");
	return -1;
}

int
kindle_touch_poll(void)
{
	if (touch_fd < 0)
		return TOUCH_NONE;

	struct input_event ev;
	int result = TOUCH_NONE;

	while (read(touch_fd, &ev, sizeof(ev)) == (int)sizeof(ev)) {
		if (ev.type == EV_ABS) {
			switch (ev.code) {
			case ABS_MT_SLOT:
				cur_slot = ev.value;
				break;
			case ABS_MT_TRACKING_ID:
				if (cur_slot == 0) {
					if (ev.value >= 0) {
						finger_down = 1;
					} else {
						/* Finger lifted — process tap */
						finger_down = 0;
					}
				}
				break;
			case ABS_MT_POSITION_X:
				if (cur_slot == 0)
					pending_x = ev.value;
				break;
			case ABS_MT_POSITION_Y:
				if (cur_slot == 0)
					pending_y = ev.value;
				break;
			}
		} else if (ev.type == EV_SYN && ev.code == SYN_REPORT) {
			/* On finger lift with valid coordinates, do hit test */
			if (!finger_down && pending_x >= 0 && pending_y >= 0) {
				long now = now_ms();
				int sx = map_x(pending_x);
				int sy = map_y(pending_y);
				int kb_top = kindle_keyboard_get_top_y();
				fprintf(stderr, "touch: tap raw=(%d,%d) screen=(%d,%d) kb_top=%d debounce=%ld\n",
					pending_x, pending_y, sx, sy, kb_top, now - last_hit_ms);
				if (now - last_hit_ms >= DEBOUNCE_MS) {

					last_sx = sx;
					last_sy = sy;

					if (hit_test(sx, sy, &yes_btn)) {
						result = TOUCH_YES;
						last_hit_ms = now;
					} else if (hit_test(sx, sy, &no_btn)) {
						result = TOUCH_NO;
						last_hit_ms = now;
					} else if (hit_test(sx, sy, &exit_btn)) {
						result = TOUCH_EXIT_BTN;
						last_hit_ms = now;
					} else {
						/* Check virtual keyboard */
						int key = kindle_keyboard_touch(sx, sy);
						fprintf(stderr, "touch: keyboard check at (%d,%d) -> key=%d\n", sx, sy, key);
						if (key == KBTOUCH_EXIT) {
							result = TOUCH_EXIT_BTN;
							last_hit_ms = now;
						} else if (key == KBTOUCH_DISK) {
							result = TOUCH_DISK;
							last_hit_ms = now;
						} else if (key == KBTOUCH_MENU) {
							result = TOUCH_MENU;
							last_hit_ms = now;
						} else if (key == KBTOUCH_TOGGLE) {
							/* Keyboard toggled internally, trigger redraw */
							result = TOUCH_KEYBOARD;
							last_key = 0;
							last_hit_ms = now;
						} else if (key > 0) {
							result = TOUCH_KEYBOARD;
							last_key = key;
							last_hit_ms = now;
						}
					}
				}
				pending_x = -1;
				pending_y = -1;
			}
		}
	}

	return result;
}

void
kindle_touch_close(void)
{
	if (touch_fd >= 0) {
		close(touch_fd);
		touch_fd = -1;
	}
}

void
kindle_touch_set_exit_btn(int x, int y, int w, int h)
{
	exit_btn = (struct hit_rect){ x, y, w, h, 1 };
}

void
kindle_touch_set_prompt_btns(int yes_x, int yes_y, int yes_w, int yes_h,
                             int no_x, int no_y, int no_w, int no_h)
{
	yes_btn = (struct hit_rect){ yes_x, yes_y, yes_w, yes_h, 1 };
	no_btn  = (struct hit_rect){ no_x,  no_y,  no_w,  no_h,  1 };
}

void
kindle_touch_clear_prompt_btns(void)
{
	yes_btn.active = 0;
	no_btn.active = 0;
}

void
kindle_touch_get_last_xy(int *x, int *y)
{
	if (x) *x = last_sx;
	if (y) *y = last_sy;
}

int
kindle_touch_get_last_key(void)
{
	return last_key;
}
