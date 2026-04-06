/*
 * keyboard_preview.c - Render keyboard layouts to PGM for visual iteration
 *
 * Stubs the Kindle framebuffer functions so mii_kindle_keyboard.c
 * can render to an in-memory buffer. Outputs PGM image files.
 *
 * Build:  cc -o keyboard_preview tools/keyboard_preview.c src/mii_kindle_keyboard.c -Isrc -DKEYBOARD_PREVIEW
 * Run:    ./keyboard_preview && open /tmp/kb_qwerty.pgm /tmp/kb_gamepad.pgm
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Simulated Kindle Paperwhite screen */
#define FB_W 758
#define FB_H 1024
#define GAME_H 519  /* game area height (top portion) */

static uint8_t fb[FB_H][FB_W];

/*
 * Bayer 4x4 ordered dither matrix (same as the HTML reference).
 * Threshold values 0-15, scaled to compare against 0-255 input.
 * Simulates the Kindle's 1-bit e-ink display.
 */
static const uint8_t bayer4x4[4][4] = {
	{  0,  8,  2, 10 },
	{ 12,  4, 14,  6 },
	{  3, 11,  1,  9 },
	{ 15,  7, 13,  5 },
};

/* --- Stub implementations of kindle_fb functions --- */

void kindle_fb_rect(int x, int y, int w, int h, uint8_t color)
{
	for (int dy = 0; dy < h; dy++) {
		int py = y + dy;
		if (py < 0 || py >= FB_H) continue;
		for (int dx = 0; dx < w; dx++) {
			int px = x + dx;
			if (px < 0 || px >= FB_W) continue;
			/* Ordered dither to 16 gray levels (matches Kindle e-ink).
			 * Add Bayer offset, then quantize to 4-bit. */
			int dithered = color + (int)(bayer4x4[py & 3][px & 3]) * 17 / 15 - 8;
			if (dithered < 0) dithered = 0;
			if (dithered > 255) dithered = 255;
			fb[py][px] = (uint8_t)(dithered & 0xF0);
		}
	}
}

static int preview_game_x = 0, preview_game_y = 0;
static int preview_game_w = FB_W, preview_game_h = GAME_H;

int kindle_fb_get_game_h(void) { return preview_game_h; }
int kindle_fb_get_xres(void) { return FB_W; }
int kindle_fb_get_yres(void) { return FB_H; }

void kindle_fb_set_game_area(int x, int y, int w, int h)
{
	preview_game_x = x;
	preview_game_y = y;
	preview_game_w = w;
	preview_game_h = h;
}

/* --- PGM output --- */

static void write_pgm(const char *path, int y_start, int y_end)
{
	FILE *f = fopen(path, "wb");
	if (!f) { perror(path); return; }

	int h = y_end - y_start;
	fprintf(f, "P5\n%d %d\n255\n", FB_W, h);
	for (int y = y_start; y < y_end; y++)
		fwrite(fb[y], 1, FB_W, f);
	fclose(f);
	printf("Wrote %s (%dx%d)\n", path, FB_W, h);
}

/* --- Main --- */

#include "mii_kindle_keyboard.h"

int main(void)
{
	/* Render QWERTY layout */
	memset(fb, 0xFF, sizeof(fb));

	kindle_keyboard_init(FB_W, FB_H);

	/* Start with QWERTY */
	while (kindle_keyboard_get_layout() != KEYBOARD_QWERTY)
		kindle_keyboard_toggle();
	kindle_keyboard_draw();

	/* Draw simulated game content inside the monitor screen area */
	{
		int sx, sy, sw, sh;
		kindle_keyboard_get_screen_rect(&sx, &sy, &sw, &sh);
		/* Dark screen with subtle scanline effect (like CRT) */
		for (int y = sy; y < sy + sh; y++)
			for (int x = sx; x < sx + sw; x++)
				fb[y][x] = 0x10 + ((y - sy) % 3 == 0 ? 6 : 0);
	}

	write_pgm("/tmp/kb_qwerty.pgm", 0, FB_H);

	/* Switch to gamepad */
	kindle_keyboard_toggle();
	/* Clear keyboard area for redraw */
	kindle_keyboard_draw();
	write_pgm("/tmp/kb_gamepad.pgm", 0, FB_H);

	/* Also write just the keyboard area for quick review */
	write_pgm("/tmp/kb_qwerty_only.pgm", GAME_H, FB_H);

	printf("\nDone. Open with:\n");
	printf("  open /tmp/kb_qwerty.pgm /tmp/kb_gamepad.pgm\n");
	return 0;
}
