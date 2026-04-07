/*
 * mii_kindle_keyboard.c - Built-in virtual keyboard for Kindle e-ink
 *
 * Two layouts rendered directly to the framebuffer:
 *   GAMEPAD: arrow keys, Space, Enter, Y, N, 0-9, toggle, exit
 *   QWERTY:  full Apple IIe keyboard matching the HTML reference layout
 *
 * The rendering faithfully reproduces an Apple IIe computer at 758x1024:
 *   - Monitor with 3D bevels, recessed bezel, screen glass
 *   - Dual floppy drives with slot rails, latch flaps, LEDs
 *   - Keyboard with apple //e badge, rainbow logo, 5-row key layout
 */
#include "mii_kindle_keyboard.h"
#ifdef KEYBOARD_PREVIEW
/* Stubs provided by keyboard_preview.c */
#include <stdint.h>
void kindle_fb_rect(int x, int y, int w, int h, uint8_t color);
int kindle_fb_get_game_h(void);
void kindle_fb_set_game_area(int x, int y, int w, int h);
#else
#include "mii_kindle_fb.h"
#endif

#include <stdio.h>
#include <string.h>

/* Apple II keycodes */
#define KEY_UP    0x0B
#define KEY_DOWN  0x0A
#define KEY_RIGHT 0x15
#define KEY_LEFT  0x08
#define KEY_ENTER 0x0D
#define KEY_ESC   0x1B
#define KEY_SPACE 0x20
#define KEY_BS    0x08  /* same as LEFT on Apple II */
#define KEY_DEL   0x7F

/* A single button in a keyboard layout */
struct kb_button {
	int x, y, w, h;
	int keycode;       /* ASCII/Apple II code, or KBTOUCH_TOGGLE/KBTOUCH_EXIT */
	const char *label;
};

#define MAX_BUTTONS 80

static struct kb_button gamepad_buttons[MAX_BUTTONS];
static int              gamepad_count = 0;

static struct kb_button qwerty_buttons[MAX_BUTTONS];
static int              qwerty_count = 0;

static int current_layout = KEYBOARD_GAMEPAD;
static int kb_top_y = 0;
static int kb_dirty = 1;  /* 1 = needs redraw */

/* Pressed-key visual feedback */
static int pressed_index = -1;   /* button index in current layout, -1 = none */
static int pressed_layout = -1;  /* which layout the press belongs to */

/* Control buttons (EXIT, DISK) — always visible above keyboard well */
static struct kb_button ctrl_exit_btn;
static struct kb_button ctrl_disk_btn;

static int s_xres = 0;
static int s_yres = 0;

/* Monitor screen rect (where the game renders, set in init) */
static int monitor_screen_x, monitor_screen_y, monitor_screen_w, monitor_screen_h;

/* Tom Thumb 5x7 bitmap font — each glyph is 5 columns x 7 rows,
 * stored as 5 bytes (one per column, LSB=top) */
static const unsigned char tom_thumb_font[][5] = {
	/* 0x20 ' ' */ {0x00,0x00,0x00,0x00,0x00},
	/* 0x21 '!' */ {0x00,0x00,0x5F,0x00,0x00},
	/* 0x22 '"' */ {0x00,0x03,0x00,0x03,0x00},
	/* 0x23 '#' */ {0x14,0x7F,0x14,0x7F,0x14},
	/* 0x24 '$' */ {0x24,0x2A,0x7F,0x2A,0x12},
	/* 0x25 '%' */ {0x23,0x13,0x08,0x64,0x62},
	/* 0x26 '&' */ {0x36,0x49,0x56,0x20,0x50},
	/* 0x27 '\''*/ {0x00,0x00,0x03,0x00,0x00},
	/* 0x28 '(' */ {0x00,0x1C,0x22,0x41,0x00},
	/* 0x29 ')' */ {0x00,0x41,0x22,0x1C,0x00},
	/* 0x2A '*' */ {0x08,0x2A,0x1C,0x2A,0x08},
	/* 0x2B '+' */ {0x08,0x08,0x3E,0x08,0x08},
	/* 0x2C ',' */ {0x00,0x50,0x30,0x00,0x00},
	/* 0x2D '-' */ {0x08,0x08,0x08,0x08,0x08},
	/* 0x2E '.' */ {0x00,0x60,0x60,0x00,0x00},
	/* 0x2F '/' */ {0x20,0x10,0x08,0x04,0x02},
	/* 0x30 '0' */ {0x3E,0x51,0x49,0x45,0x3E},
	/* 0x31 '1' */ {0x00,0x42,0x7F,0x40,0x00},
	/* 0x32 '2' */ {0x62,0x51,0x49,0x49,0x46},
	/* 0x33 '3' */ {0x22,0x41,0x49,0x49,0x36},
	/* 0x34 '4' */ {0x18,0x14,0x12,0x7F,0x10},
	/* 0x35 '5' */ {0x27,0x45,0x45,0x45,0x39},
	/* 0x36 '6' */ {0x3C,0x4A,0x49,0x49,0x30},
	/* 0x37 '7' */ {0x01,0x71,0x09,0x05,0x03},
	/* 0x38 '8' */ {0x36,0x49,0x49,0x49,0x36},
	/* 0x39 '9' */ {0x06,0x49,0x49,0x29,0x1E},
	/* 0x3A ':' */ {0x00,0x36,0x36,0x00,0x00},
	/* 0x3B ';' */ {0x00,0x56,0x36,0x00,0x00},
	/* 0x3C '<' */ {0x00,0x08,0x14,0x22,0x41},
	/* 0x3D '=' */ {0x14,0x14,0x14,0x14,0x14},
	/* 0x3E '>' */ {0x41,0x22,0x14,0x08,0x00},
	/* 0x3F '?' */ {0x02,0x01,0x51,0x09,0x06},
	/* 0x40 '@' */ {0x3E,0x41,0x5D,0x55,0x1E},
	/* 0x41 'A' */ {0x7E,0x09,0x09,0x09,0x7E},
	/* 0x42 'B' */ {0x7F,0x49,0x49,0x49,0x36},
	/* 0x43 'C' */ {0x3E,0x41,0x41,0x41,0x22},
	/* 0x44 'D' */ {0x7F,0x41,0x41,0x22,0x1C},
	/* 0x45 'E' */ {0x7F,0x49,0x49,0x49,0x41},
	/* 0x46 'F' */ {0x7F,0x09,0x09,0x09,0x01},
	/* 0x47 'G' */ {0x3E,0x41,0x41,0x49,0x7A},
	/* 0x48 'H' */ {0x7F,0x08,0x08,0x08,0x7F},
	/* 0x49 'I' */ {0x00,0x41,0x7F,0x41,0x00},
	/* 0x4A 'J' */ {0x20,0x40,0x41,0x3F,0x01},
	/* 0x4B 'K' */ {0x7F,0x08,0x14,0x22,0x41},
	/* 0x4C 'L' */ {0x7F,0x40,0x40,0x40,0x40},
	/* 0x4D 'M' */ {0x7F,0x02,0x04,0x02,0x7F},
	/* 0x4E 'N' */ {0x7F,0x04,0x08,0x10,0x7F},
	/* 0x4F 'O' */ {0x3E,0x41,0x41,0x41,0x3E},
	/* 0x50 'P' */ {0x7F,0x09,0x09,0x09,0x06},
	/* 0x51 'Q' */ {0x3E,0x41,0x51,0x21,0x5E},
	/* 0x52 'R' */ {0x7F,0x09,0x19,0x29,0x46},
	/* 0x53 'S' */ {0x26,0x49,0x49,0x49,0x32},
	/* 0x54 'T' */ {0x01,0x01,0x7F,0x01,0x01},
	/* 0x55 'U' */ {0x3F,0x40,0x40,0x40,0x3F},
	/* 0x56 'V' */ {0x1F,0x20,0x40,0x20,0x1F},
	/* 0x57 'W' */ {0x7F,0x20,0x18,0x20,0x7F},
	/* 0x58 'X' */ {0x63,0x14,0x08,0x14,0x63},
	/* 0x59 'Y' */ {0x03,0x04,0x78,0x04,0x03},
	/* 0x5A 'Z' */ {0x61,0x51,0x49,0x45,0x43},
	/* 0x5B '[' */ {0x00,0x00,0x7F,0x41,0x41},
	/* 0x5C '\\'*/ {0x02,0x04,0x08,0x10,0x20},
	/* 0x5D ']' */ {0x41,0x41,0x7F,0x00,0x00},
	/* 0x5E '^' */ {0x04,0x02,0x01,0x02,0x04},
	/* 0x5F '_' */ {0x40,0x40,0x40,0x40,0x40},
};

static void
draw_char(int x, int y, char c, int font_scale)
{
	int idx = c - 0x20;
	if (idx < 0 || idx >= (int)(sizeof(tom_thumb_font) / sizeof(tom_thumb_font[0])))
		return;

	const unsigned char *glyph = tom_thumb_font[idx];
	for (int col = 0; col < 5; col++) {
		unsigned char bits = glyph[col];
		for (int row = 0; row < 7; row++) {
			if (bits & (1 << row)) {
				int px = x + col * font_scale;
				int py = y + row * font_scale;
				kindle_fb_rect(px, py, font_scale, font_scale, 0x00);
			}
		}
	}
}

static void
draw_text(int x, int y, const char *text, int font_scale)
{
	int char_w = 6 * font_scale; /* 5 pixel glyph + 1 pixel gap */
	for (int i = 0; text[i]; i++) {
		draw_char(x + i * char_w, y, text[i], font_scale);
	}
}

static void
draw_text_color(int x, int y, const char *text, int font_scale, uint8_t color)
{
	int char_w = 6 * font_scale;
	for (int i = 0; text[i]; i++) {
		int idx = text[i] - 0x20;
		if (idx < 0 || idx >= (int)(sizeof(tom_thumb_font) / sizeof(tom_thumb_font[0])))
			continue;
		const unsigned char *glyph = tom_thumb_font[idx];
		for (int col = 0; col < 5; col++) {
			unsigned char bits = glyph[col];
			for (int row = 0; row < 7; row++) {
				if (bits & (1 << row)) {
					int px = x + i * char_w + col * font_scale;
					int py = y + row * font_scale;
					kindle_fb_rect(px, py, font_scale, font_scale, color);
				}
			}
		}
	}
}

static int
text_pixel_width(const char *text, int font_scale)
{
	int len = 0;
	while (text[len]) len++;
	if (len == 0) return 0;
	return len * 6 * font_scale - font_scale; /* no trailing gap */
}

/*
 * Draw a clean arrow glyph (triangle head + rectangular shaft).
 * cx,cy = center of bounding box. size = bounding box side.
 * dir: 0=up, 1=down, 2=left, 3=right
 */
static void
draw_arrow(int cx, int cy, int size, int dir, uint8_t color)
{
	int half = size / 2;
	int head_len = half;
	int shaft_len = size - head_len - 2;
	int shaft_w = size / 4;
	if (shaft_w < 3) shaft_w = 3;
	int base_w = size * 3 / 4;

	switch (dir) {
	case 0: /* UP */
		for (int row = 0; row < head_len; row++) {
			int w = base_w * (row + 1) / head_len;
			kindle_fb_rect(cx - w / 2, cy - half + row, w, 1, color);
		}
		kindle_fb_rect(cx - shaft_w / 2, cy - half + head_len,
		               shaft_w, shaft_len, color);
		break;
	case 1: /* DOWN */
		kindle_fb_rect(cx - shaft_w / 2, cy + half - head_len - shaft_len,
		               shaft_w, shaft_len, color);
		for (int row = 0; row < head_len; row++) {
			int w = base_w * (head_len - row) / head_len;
			kindle_fb_rect(cx - w / 2, cy + half - head_len + row,
			               w, 1, color);
		}
		break;
	case 2: /* LEFT */
		for (int col = 0; col < head_len; col++) {
			int h = base_w * (col + 1) / head_len;
			kindle_fb_rect(cx - half + col, cy - h / 2, 1, h, color);
		}
		kindle_fb_rect(cx - half + head_len, cy - shaft_w / 2,
		               shaft_len, shaft_w, color);
		break;
	case 3: /* RIGHT */
		kindle_fb_rect(cx + half - head_len - shaft_len, cy - shaft_w / 2,
		               shaft_len, shaft_w, color);
		for (int col = 0; col < head_len; col++) {
			int h = base_w * (head_len - col) / head_len;
			kindle_fb_rect(cx + half - head_len + col, cy - h / 2,
			               1, h, color);
		}
		break;
	}
}

/* Check if a button is an arrow key and return direction (0-3), or -1 */
static int
get_arrow_dir(const struct kb_button *btn)
{
	if (btn->keycode == KEY_UP)    return 0;
	if (btn->keycode == KEY_DOWN)  return 1;
	if (btn->keycode == KEY_LEFT)  return 2;
	if (btn->keycode == KEY_RIGHT) return 3;
	return -1;
}

/* Color constants matching the HTML reference */
#define COL_TEXT     0x00

static int is_spacebar(const struct kb_button *btn)
{
	/* In QWERTY layout the spacebar is very wide; in gamepad mode SPACE
	 * is a normal action button and shouldn't look different. */
	return btn->keycode == KEY_SPACE && current_layout == KEYBOARD_QWERTY
	       && btn->w > btn->h * 3;
}

/*
 * Draw pixel-art arrow glyphs matching the HTML reference.
 * kx,ky = key top-left. dir: 0=up, 1=down, 2=left, 3=right.
 */
static void
draw_arrow_glyph(int kx, int ky, int dir, uint8_t color)
{
	int ax, ay;
	switch (dir) {
	case 0: /* UP */
		ax = kx + 16; ay = ky + 12;
		kindle_fb_rect(ax + 3, ay + 4, 4, 16, color);
		kindle_fb_rect(ax + 2, ay + 3, 1, 1, color);
		kindle_fb_rect(ax + 1, ay + 3, 6, 1, color);
		kindle_fb_rect(ax + 2, ay + 2, 4, 1, color);
		kindle_fb_rect(ax + 3, ay + 1, 2, 1, color);
		break;
	case 1: /* DOWN */
		ax = kx + 16; ay = ky + 12;
		kindle_fb_rect(ax + 3, ay, 4, 16, color);
		kindle_fb_rect(ax + 2, ay + 16, 1, 1, color);
		kindle_fb_rect(ax + 1, ay + 16, 6, 1, color);
		kindle_fb_rect(ax + 2, ay + 17, 4, 1, color);
		kindle_fb_rect(ax + 3, ay + 18, 2, 1, color);
		break;
	case 2: /* LEFT */
		ax = kx + 14; ay = ky + 15;
		kindle_fb_rect(ax + 4, ay + 3, 16, 4, color);
		kindle_fb_rect(ax + 3, ay + 2, 1, 6, color);
		kindle_fb_rect(ax + 2, ay + 3, 1, 4, color);
		kindle_fb_rect(ax + 1, ay + 4, 1, 2, color);
		break;
	case 3: /* RIGHT */
		ax = kx + 12; ay = ky + 15;
		kindle_fb_rect(ax, ay + 3, 16, 4, color);
		kindle_fb_rect(ax + 16, ay + 2, 1, 6, color);
		kindle_fb_rect(ax + 17, ay + 3, 1, 4, color);
		kindle_fb_rect(ax + 18, ay + 4, 1, 2, color);
		break;
	}
}

static void
draw_button(const struct kb_button *btn, int font_scale)
{
	int kx = btn->x;
	int ky = btn->y;
	int kw = btn->w;
	int kh = btn->h;

	/* Black outline border */
	kindle_fb_rect(kx - 1, ky - 1, kw + 2, kh + 2, 0x00);
	/* Key cap base */
	kindle_fb_rect(kx, ky, kw, kh, 185);
	/* Top highlight */
	kindle_fb_rect(kx, ky, kw, 3, 218);
	/* Left highlight */
	kindle_fb_rect(kx, ky, 3, kh, 212);
	/* Bottom shadow */
	kindle_fb_rect(kx, ky + kh - 3, kw, 3, 140);
	/* Right shadow */
	kindle_fb_rect(kx + kw - 3, ky, 3, kh, 145);
	/* Inner face */
	kindle_fb_rect(kx + 4, ky + 4, kw - 8, kh - 8, 200);
	/* Top inner detail line */
	kindle_fb_rect(kx + 5, ky + 5, kw - 10, 2, 215);

	/* Label: pixel-art arrows for arrow keys, text for everything else */
	int arrow_dir = get_arrow_dir(btn);
	if (arrow_dir >= 0) {
		draw_arrow_glyph(kx, ky, arrow_dir, COL_TEXT);
	} else if (btn->label && btn->label[0]) {
		int tw = text_pixel_width(btn->label, font_scale);
		int th = 7 * font_scale;
		int tx = kx + (kw - tw) / 2;
		int ty = ky + (kh - th) / 2;
		draw_text_color(tx, ty, btn->label, font_scale, COL_TEXT);
	}
}

/*
 * Draw a key in "pressed" state — flat dark background, white text.
 * Visually reads as "depressed" on e-ink: no 3D bevel, inverted colors.
 */
static void
draw_button_pressed(const struct kb_button *btn, int font_scale)
{
	int kx = btn->x;
	int ky = btn->y;
	int kw = btn->w;
	int kh = btn->h;

	/* Black outline + flat dark fill (no bevel = pressed in) */
	kindle_fb_rect(kx - 1, ky - 1, kw + 2, kh + 2, 0x00);
	kindle_fb_rect(kx, ky, kw, kh, 80);

	/* Label in white */
	int arrow_dir = get_arrow_dir(btn);
	if (arrow_dir >= 0) {
		draw_arrow_glyph(kx, ky, arrow_dir, 0xFF);
	} else if (btn->label && btn->label[0]) {
		int tw = text_pixel_width(btn->label, font_scale);
		int th = 7 * font_scale;
		int tx = kx + (kw - tw) / 2;
		int ty = ky + (kh - th) / 2;
		draw_text_color(tx, ty, btn->label, font_scale, 0xFF);
	}
}

/* ── Apple //e badge with gold borders and rainbow apple logo ──
 *
 * Matches HTML lines 372-418: two dark plates with gold/brown borders,
 * a rainbow apple with bite/stem/leaf, "APPLE" text, and "//E" text.
 */
static void
draw_badge(int bdY, int FL)
{
	int bdH = 44;

	/* Left plate: rainbow apple + "APPLE" text */
	int lp_X = FL + 42;
	int lp_W = 194;

	/* Gold/brown border edge */
	kindle_fb_rect(lp_X - 2, bdY - 2, lp_W + 4, bdH + 4, 105);
	kindle_fb_rect(lp_X - 1, bdY - 1, lp_W + 2, bdH + 2, 80);
	/* Dark plate */
	kindle_fb_rect(lp_X, bdY, lp_W, bdH, 0x00);
	kindle_fb_rect(lp_X + 1, bdY + 1, lp_W - 2, bdH - 2, 25);

	/* Rainbow apple logo with bite shape */
	int raX = lp_X + 12, raY = bdY + 8;
	int raW = 18;
	/* 6 rainbow stripes as the apple body */
	kindle_fb_rect(raX, raY,      raW, 5, 45);   /* red */
	kindle_fb_rect(raX, raY + 5,  raW, 4, 90);   /* orange */
	kindle_fb_rect(raX, raY + 9,  raW, 5, 160);  /* yellow */
	kindle_fb_rect(raX, raY + 14, raW, 4, 70);   /* green */
	kindle_fb_rect(raX, raY + 18, raW, 4, 110);  /* blue */
	kindle_fb_rect(raX, raY + 22, raW, 5, 180);  /* violet */
	/* Bite — cut into upper-right of apple body */
	kindle_fb_rect(raX + raW - 5, raY + 3, 6, 10, 0x00);
	kindle_fb_rect(raX + raW - 5, raY + 3, 5, 9, 25);
	/* Stem */
	kindle_fb_rect(raX + 8, raY - 4, 3, 5, 120);
	/* Leaf */
	kindle_fb_rect(raX + 11, raY - 3, 5, 3, 130);
	kindle_fb_rect(raX + 12, raY - 4, 3, 2, 120);

	/* "APPLE" text at scale 3 */
	draw_text_color(lp_X + 42, bdY + 11, "APPLE", 3, 0xFF);

	/* Right plate: "//E" */
	int rp_X = lp_X + lp_W + 8;
	int rp_W = 80;
	/* Gold/brown border edge */
	kindle_fb_rect(rp_X - 2, bdY - 2, rp_W + 4, bdH + 4, 105);
	kindle_fb_rect(rp_X - 1, bdY - 1, rp_W + 2, bdH + 2, 80);
	/* Dark plate */
	kindle_fb_rect(rp_X, bdY, rp_W, bdH, 0x00);
	kindle_fb_rect(rp_X + 1, bdY + 1, rp_W - 2, bdH - 2, 25);
	/* "//E" text at scale 3 */
	draw_text_color(rp_X + 10, bdY + 11, "//E", 3, 0xFF);
}

/* ── Side badge (rainbow stripes on side strip) ── */
static void
draw_side_badge(int bx, int by)
{
	/* Badge plate */
	kindle_fb_rect(bx, by, 30, 34, 215);
	kindle_fb_rect(bx, by, 30, 1, 0x00);
	kindle_fb_rect(bx, by + 33, 30, 1, 0x00);
	kindle_fb_rect(bx, by, 1, 34, 0x00);
	kindle_fb_rect(bx + 29, by, 1, 34, 0x00);
	kindle_fb_rect(bx + 1, by + 1, 28, 32, 210);
	/* Stripes */
	kindle_fb_rect(bx + 3, by + 4,  24, 4, 45);
	kindle_fb_rect(bx + 3, by + 8,  24, 4, 90);
	kindle_fb_rect(bx + 3, by + 12, 24, 5, 160);
	kindle_fb_rect(bx + 3, by + 17, 24, 4, 70);
	kindle_fb_rect(bx + 3, by + 21, 24, 4, 110);
	kindle_fb_rect(bx + 3, by + 25, 24, 4, 180);
	/* Stem */
	kindle_fb_rect(bx + 14, by + 1, 3, 4, 100);
}

static struct kb_button *
add_button(struct kb_button *buttons, int *count,
           int x, int y, int w, int h, int keycode, const char *label)
{
	if (*count >= MAX_BUTTONS) return NULL;
	struct kb_button *b = &buttons[*count];
	b->x = x;
	b->y = y;
	b->w = w;
	b->h = h;
	b->keycode = keycode;
	b->label = label;
	(*count)++;
	return b;
}

/* ── Drive drawing (matches HTML drawDrive) ── */
static void
draw_drive(int dx, int dy, int DW)
{
	int DDH = 108;
	int ctr = dx + DW / 2;
	int slotCY = dy + 46;

	/* Slot rail geometry */
	int railH = 5;
	int gapH = 5;
	int railTopY = slotCY - gapH / 2 - railH;
	int gapTopY  = slotCY - gapH / 2;
	int railBotY = gapTopY + gapH;

	/* Latch area */
	int latchW = 78;
	int latchX = ctr - latchW / 2;
	int slotStart = dx + 18;
	int slotEnd = dx + DW - 18;

	/* Helper: draw rails at (sx, sw) */
	/* Left rails */
	{
		int sx = slotStart;
		int sw = latchX - 6 - slotStart;
		/* Top rail */
		kindle_fb_rect(sx, railTopY, sw, railH, 185);
		kindle_fb_rect(sx, railTopY, sw, 2, 210);
		kindle_fb_rect(sx, railTopY + railH - 1, sw, 1, 0x00);
		/* Slot gap */
		kindle_fb_rect(sx, gapTopY, sw, gapH, 0x00);
		kindle_fb_rect(sx + 1, gapTopY + 1, sw - 2, gapH - 2, 60);
		/* Bottom rail */
		kindle_fb_rect(sx, railBotY, sw, railH, 185);
		kindle_fb_rect(sx, railBotY, sw, 1, 0x00);
		kindle_fb_rect(sx, railBotY + railH - 2, sw, 2, 210);
	}
	/* Right rails */
	{
		int sx = latchX + latchW + 6;
		int sw = slotEnd - sx;
		/* Top rail */
		kindle_fb_rect(sx, railTopY, sw, railH, 185);
		kindle_fb_rect(sx, railTopY, sw, 2, 210);
		kindle_fb_rect(sx, railTopY + railH - 1, sw, 1, 0x00);
		/* Slot gap */
		kindle_fb_rect(sx, gapTopY, sw, gapH, 0x00);
		kindle_fb_rect(sx + 1, gapTopY + 1, sw - 2, gapH - 2, 60);
		/* Bottom rail */
		kindle_fb_rect(sx, railBotY, sw, railH, 185);
		kindle_fb_rect(sx, railBotY, sw, 1, 0x00);
		kindle_fb_rect(sx, railBotY + railH - 2, sw, 2, 210);
	}

	/* ── LATCH — upper metallic flap (above slot) ── */
	int flapW = latchW - 6;
	int flapH = 32;
	int flapX = latchX + 3;
	int flapY = railTopY - flapH + 4;

	/* Flap shadow/border */
	kindle_fb_rect(flapX - 2, flapY - 2, flapW + 4, flapH + 6, 0x00);
	/* Flap body — metallic surface */
	kindle_fb_rect(flapX, flapY, flapW, flapH, 158);
	/* Top/left metallic highlight */
	kindle_fb_rect(flapX, flapY, flapW, 3, 200);
	kindle_fb_rect(flapX, flapY, 3, flapH, 192);
	/* Bottom/right metallic shadow */
	kindle_fb_rect(flapX, flapY + flapH - 3, flapW, 3, 110);
	kindle_fb_rect(flapX + flapW - 3, flapY, 3, flapH, 115);
	/* Inner metallic face */
	kindle_fb_rect(flapX + 4, flapY + 4, flapW - 8, 10, 185);
	kindle_fb_rect(flapX + 4, flapY + 14, flapW - 8, flapH - 18, 165);
	/* Subtle horizontal grain lines */
	for (int i = 0; i < 3; i++) {
		kindle_fb_rect(flapX + 6, flapY + 8 + i * 6, flapW - 12, 1, 175);
	}

	/* ── Slot gap through latch area ── */
	kindle_fb_rect(latchX - 2, gapTopY - 1, latchW + 4, gapH + 2, 0x00);
	kindle_fb_rect(latchX, gapTopY, latchW, gapH, 50);

	/* ── LATCH — lower recess (below slot) ── */
	int recessH = 36;
	int recessY = railBotY + railH + 2;

	/* Recess border */
	kindle_fb_rect(latchX - 3, recessY - 3, latchW + 6, recessH + 6, 0x00);
	/* Recess interior (dark cavity) */
	kindle_fb_rect(latchX, recessY, latchW, recessH, 75);
	/* Inner shadow edges */
	kindle_fb_rect(latchX, recessY, latchW, 4, 50);
	kindle_fb_rect(latchX, recessY, 4, recessH, 55);
	/* Inner highlight edges (bottom/right catch light) */
	kindle_fb_rect(latchX, recessY + recessH - 3, latchW, 3, 105);
	kindle_fb_rect(latchX + latchW - 3, recessY, 3, recessH, 100);

	/* Lever base platform inside recess */
	int baseW = latchW - 16;
	int baseH = 16;
	int baseX = latchX + 8;
	int baseY = recessY + recessH - baseH - 4;
	kindle_fb_rect(baseX, baseY, baseW, baseH, 195);
	kindle_fb_rect(baseX, baseY, baseW, 2, 218);
	kindle_fb_rect(baseX, baseY, 2, baseH, 212);
	kindle_fb_rect(baseX, baseY + baseH - 2, baseW, 2, 155);
	kindle_fb_rect(baseX + baseW - 2, baseY, 2, baseH, 162);
	/* Platform top face */
	kindle_fb_rect(baseX + 3, baseY + 3, baseW - 6, baseH - 6, 200);

	/* ── LED indicator (top-right) ── */
	int ledX = dx + DW - 42, ledY = dy + 8;
	kindle_fb_rect(ledX - 1, ledY - 1, 26, 12, 0x00);
	kindle_fb_rect(ledX, ledY, 24, 10, 190);
	kindle_fb_rect(ledX + 1, ledY + 1, 22, 8, 195);
	/* LED dot */
	kindle_fb_rect(ledX + 14, ledY + 2, 7, 6, 100);
	kindle_fb_rect(ledX + 15, ledY + 3, 5, 4, 75);
}

static void
build_gamepad_layout(int xres, int top_y, int bot_y)
{
	gamepad_count = 0;

	int pad = 4;

	/* --- Number strip (top, compact) --- */
	int num_h = 36;
	static char num_labels[10][2];
	{
		int ncols = 10;
		int key_w = (xres - pad * (ncols + 1)) / ncols;
		int y = top_y + pad;
		for (int i = 0; i < 10; i++) {
			int x = pad + i * (key_w + pad);
			num_labels[i][0] = '0' + i;
			num_labels[i][1] = '\0';
			add_button(gamepad_buttons, &gamepad_count,
			           x, y, key_w, num_h, '0' + i, num_labels[i]);
		}
	}

	/* Zone starts below number strip */
	int zone_top = top_y + pad + num_h + pad * 2;

	/* --- Bottom bar: ABC + MENU --- */
	int sys_h = 36;
	int sys_y = bot_y - sys_h - pad;
	{
		int sys_w = xres / 3;
		add_button(gamepad_buttons, &gamepad_count,
		           pad, sys_y, sys_w, sys_h,
		           KBTOUCH_TOGGLE, "ABC");
		add_button(gamepad_buttons, &gamepad_count,
		           xres - pad - sys_w, sys_y, sys_w, sys_h,
		           KBTOUCH_MENU, "MENU");
	}

	/* Main zone: between number strip and bottom bar */
	int zone_bot = sys_y - pad;
	int zone_h = zone_bot - zone_top;

	/* --- D-pad (right 38%) --- */
	{
		int dpad_zone_w = xres * 38 / 100;
		int dpad_zone_x = xres - dpad_zone_w;

		int dpad_h = (zone_h - 6) / 3;
		if (dpad_h > 76) dpad_h = 76;
		int dpad_w = dpad_h;
		int dpad_gap = 2;

		int cross_w = dpad_w * 3 + dpad_gap * 2;
		int cross_h = dpad_h * 3 + dpad_gap * 2;

		int cx = dpad_zone_x + dpad_zone_w / 2 - 8;
		int cy = zone_top + zone_h / 2;

		int gx = cx - cross_w / 2;
		if (gx + cross_w > xres - pad - 4)
			gx = xres - pad - 4 - cross_w;
		int gy = cy - cross_h / 2;

		/* D-pad background plate with beveled edges */
		int plate_margin = 8;
		int px = gx - plate_margin;
		int py = gy - plate_margin;
		int pw = cross_w + plate_margin * 2;
		int ph = cross_h + plate_margin * 2;

		kindle_fb_rect(px, py, pw, ph, 0x38);
		kindle_fb_rect(px, py, pw, 3, 0x48);
		kindle_fb_rect(px, py, 3, ph, 0x44);
		kindle_fb_rect(px, py + ph - 3, pw, 3, 0x28);
		kindle_fb_rect(px + pw - 3, py, 3, ph, 0x2C);

		/* Center hub */
		kindle_fb_rect(gx + dpad_w + dpad_gap, gy + dpad_h + dpad_gap,
		               dpad_w, dpad_h, 0x60);

		add_button(gamepad_buttons, &gamepad_count,
		           gx + dpad_w + dpad_gap, gy,
		           dpad_w, dpad_h, KEY_UP, "");
		add_button(gamepad_buttons, &gamepad_count,
		           gx + dpad_w + dpad_gap, gy + (dpad_h + dpad_gap) * 2,
		           dpad_w, dpad_h, KEY_DOWN, "");
		add_button(gamepad_buttons, &gamepad_count,
		           gx, gy + dpad_h + dpad_gap,
		           dpad_w, dpad_h, KEY_LEFT, "");
		add_button(gamepad_buttons, &gamepad_count,
		           gx + (dpad_w + dpad_gap) * 2, gy + dpad_h + dpad_gap,
		           dpad_w, dpad_h, KEY_RIGHT, "");
	}

	/* --- Action buttons (left 55%) --- */
	{
		int act_w = xres * 55 / 100 - pad * 2;
		int act_x = pad;
		int btn_gap = pad;
		int half_w = (act_w - btn_gap) / 2;

		int unit_h = (zone_h - btn_gap * 2) / 4;
		if (unit_h > 52) unit_h = 52;
		int big_h = unit_h + unit_h / 2;
		int small_h = unit_h;

		int total_h = big_h + small_h * 2 + btn_gap * 2;
		int ry = zone_top + (zone_h - total_h) / 2;

		add_button(gamepad_buttons, &gamepad_count,
		           act_x, ry, act_w, big_h, KEY_SPACE, "SPACE");

		ry += big_h + btn_gap;
		add_button(gamepad_buttons, &gamepad_count,
		           act_x, ry, half_w, small_h, KEY_ENTER, "RETURN");
		add_button(gamepad_buttons, &gamepad_count,
		           act_x + half_w + btn_gap, ry, half_w, small_h, KEY_ESC, "ESC");

		ry += small_h + btn_gap;
		int qtr_w = (act_w - btn_gap * 3) / 4;
		add_button(gamepad_buttons, &gamepad_count,
		           act_x, ry, qtr_w, small_h, 'Y', "Y");
		add_button(gamepad_buttons, &gamepad_count,
		           act_x + qtr_w + btn_gap, ry, qtr_w, small_h, 'N', "N");
		add_button(gamepad_buttons, &gamepad_count,
		           act_x + (qtr_w + btn_gap) * 2, ry, qtr_w, small_h, 'A', "A");
		add_button(gamepad_buttons, &gamepad_count,
		           act_x + (qtr_w + btn_gap) * 3, ry, qtr_w, small_h, 'B', "B");
	}
}

/*
 * Draw a control button (EXIT, DISK) — 3D embossed style matching HTML drawSimpleBtn.
 */
static void
draw_ctrl_button(const struct kb_button *btn)
{
	int x = btn->x, y = btn->y, w = btn->w, h = btn->h;

	/* Black outline */
	kindle_fb_rect(x - 2, y - 2, w + 4, h + 4, 0x00);
	/* Recess border */
	kindle_fb_rect(x - 1, y - 1, w + 2, h + 2, 105);
	/* Button body */
	kindle_fb_rect(x, y, w, h, 185);
	kindle_fb_rect(x, y, w, 3, 218);
	kindle_fb_rect(x, y, 3, h, 212);
	kindle_fb_rect(x, y + h - 3, w, 3, 140);
	kindle_fb_rect(x + w - 3, y, 3, h, 145);
	kindle_fb_rect(x + 4, y + 4, w - 8, h - 8, 200);
	kindle_fb_rect(x + 5, y + 5, w - 10, 2, 215);

	/* Label */
	if (btn->label && btn->label[0]) {
		int tw = text_pixel_width(btn->label, 2);
		int tx = x + (w - tw) / 2 + 2;
		int ty = y + (h - 14) / 2;
		draw_text_color(tx, ty, btn->label, 2, COL_TEXT);
	}
}

static void
build_qwerty_layout(int kwL, int kwR, int kwT, int kwB)
{
	qwerty_count = 0;

	int kwPad = 12;
	int keyW = 42, keyH = 42, keyG = 4;

	static char qw_labels[70][2];
	int li = 0;

	#define CHARKEY(bx, by, bw, ch) do { \
		qw_labels[li][0] = (ch); qw_labels[li][1] = '\0'; \
		add_button(qwerty_buttons, &qwerty_count, (bx), (by), (bw), keyH, (ch), qw_labels[li]); \
		li++; \
	} while(0)

	int kx0 = kwL + kwPad;
	int ky0 = kwT + kwPad;

	/* ── Row 0: ESC 1 2 3 4 5 6 7 8 9 0 - = DEL ── */
	int kx = kx0, ky = ky0;
	add_button(qwerty_buttons, &qwerty_count,
	           kx, ky, keyW, keyH, KEY_ESC, "ESC");
	kx += keyW + keyG;

	{
		const char *keys = "1234567890";
		for (int i = 0; keys[i]; i++) {
			CHARKEY(kx, ky, keyW, keys[i]);
			kx += keyW + keyG;
		}
	}
	CHARKEY(kx, ky, keyW, '-'); kx += keyW + keyG;
	CHARKEY(kx, ky, keyW, '='); kx += keyW + keyG;
	{
		int delW = kwR - kwPad - kx;
		add_button(qwerty_buttons, &qwerty_count,
		           kx, ky, delW, keyH, KEY_DEL, "DEL");
		/* rowEnd is the right edge of the last key in row 0 */
	}
	int rowEnd = kwR - kwPad;

	/* ── Row 1: TAB Q W E R T Y U I O P [ ] \ ── */
	ky += keyH + keyG; kx = kx0;
	add_button(qwerty_buttons, &qwerty_count,
	           kx, ky, keyW + 14, keyH, 0x09, "TAB");
	kx += keyW + 14 + keyG;
	{
		const char *keys = "QWERTYUIOP";
		for (int i = 0; keys[i]; i++) {
			CHARKEY(kx, ky, keyW, keys[i]);
			kx += keyW + keyG;
		}
	}
	CHARKEY(kx, ky, keyW, '['); kx += keyW + keyG;
	CHARKEY(kx, ky, keyW, ']'); kx += keyW + keyG;
	{
		int bslW = rowEnd - kx;
		CHARKEY(kx, ky, bslW, '\\');
	}

	/* ── Row 2: CTRL A S D F G H J K L ; ' RETURN ── */
	ky += keyH + keyG; kx = kx0;
	add_button(qwerty_buttons, &qwerty_count,
	           kx, ky, keyW + 22, keyH, 0x01, "CTRL");
	kx += keyW + 22 + keyG;
	{
		const char *keys = "ASDFGHJKL";
		for (int i = 0; keys[i]; i++) {
			CHARKEY(kx, ky, keyW, keys[i]);
			kx += keyW + keyG;
		}
	}
	CHARKEY(kx, ky, keyW, ';'); kx += keyW + keyG;
	CHARKEY(kx, ky, keyW, '\''); kx += keyW + keyG;
	{
		int retW = rowEnd - kx;
		add_button(qwerty_buttons, &qwerty_count,
		           kx, ky, retW, keyH, KEY_ENTER, "RETURN");
	}

	/* ── Row 3: SHIFT Z X C V B N M , . / SHIFT ── */
	ky += keyH + keyG; kx = kx0;
	add_button(qwerty_buttons, &qwerty_count,
	           kx, ky, keyW + 34, keyH, 0, "SHIFT");
	kx += keyW + 34 + keyG;
	{
		const char *keys = "ZXCVBNM";
		for (int i = 0; keys[i]; i++) {
			CHARKEY(kx, ky, keyW, keys[i]);
			kx += keyW + keyG;
		}
	}
	CHARKEY(kx, ky, keyW, ','); kx += keyW + keyG;
	CHARKEY(kx, ky, keyW, '.'); kx += keyW + keyG;
	CHARKEY(kx, ky, keyW, '/'); kx += keyW + keyG;
	{
		int rshW = rowEnd - kx;
		add_button(qwerty_buttons, &qwerty_count,
		           kx, ky, rshW, keyH, 0, "SHIFT");
	}

	/* ── Row 4: CAPS ~ OA SPACE CA <- -> DOWN UP ── */
	ky += keyH + keyG; kx = kx0;
	add_button(qwerty_buttons, &qwerty_count,
	           kx, ky, keyW + 14, keyH, 0, "CAPS");
	kx += keyW + 14 + keyG;
	CHARKEY(kx, ky, keyW, '~'); kx += keyW + keyG;

	/* Open Apple key (blank, with indicator drawn later) */
	add_button(qwerty_buttons, &qwerty_count,
	           kx, ky, keyW, keyH, 0x01, "");  /* open-apple = ctrl */
	kx += keyW + keyG;

	/* Spacebar: compute width so arrow keys fit at the end */
	int arrowKeys = 4;
	int spaceEnd = rowEnd - (keyW * arrowKeys + keyG * arrowKeys + keyW + keyG);
	int spaceW = spaceEnd - kx;
	add_button(qwerty_buttons, &qwerty_count,
	           kx, ky, spaceW, keyH, KEY_SPACE, "");
	kx += spaceW + keyG;

	/* Closed Apple key (blank, with indicator drawn later) */
	add_button(qwerty_buttons, &qwerty_count,
	           kx, ky, keyW, keyH, 0x01, "");  /* closed-apple = ctrl */
	kx += keyW + keyG;

	/* Arrow keys: LEFT RIGHT DOWN UP */
	add_button(qwerty_buttons, &qwerty_count,
	           kx, ky, keyW, keyH, KEY_LEFT, "");
	kx += keyW + keyG;
	add_button(qwerty_buttons, &qwerty_count,
	           kx, ky, keyW, keyH, KEY_RIGHT, "");
	kx += keyW + keyG;
	add_button(qwerty_buttons, &qwerty_count,
	           kx, ky, keyW, keyH, KEY_DOWN, "");
	kx += keyW + keyG;
	{
		int upW = rowEnd - kx;
		add_button(qwerty_buttons, &qwerty_count,
		           kx, ky, upW, keyH, KEY_UP, "");
	}

	#undef CHARKEY
}

void
kindle_keyboard_init(int fb_xres, int fb_yres)
{
	s_xres = fb_xres;
	s_yres = fb_yres;

	/*
	 * Layout is driven by the HTML reference (apple2e-2.html) at 758x1024:
	 *   Monitor:  y=4..540   (front face FL=4..FR=710, side strip 710..754)
	 *   Drives:   y=544..690
	 *   Controls: EXIT + DISK buttons at y=706
	 *   Keyboard: y=756..1006 (well, no badge)
	 */
	int FL = 4, FR = 710, FT = 4, FB = 540;
	int SL = 710, SR = 754;

	int BF_L = FL + 30, BF_R = FR - 30, BF_T = FT + 26, BF_B = FB - 30;
	int DB_L = BF_L + 42, DB_R = BF_R - 42, DB_T = BF_T + 38, DB_B = BF_B - 38;
	(void)SL; (void)SR; (void)BF_L; (void)BF_R; (void)BF_T; (void)BF_B;

	/* Set game area to the screen glass area */
	kindle_fb_set_game_area(DB_L, DB_T, DB_R - DB_L, DB_B - DB_T);

	monitor_screen_x = DB_L;
	monitor_screen_y = DB_T;
	monitor_screen_w = DB_R - DB_L;
	monitor_screen_h = DB_B - DB_T;

	/* Keyboard section constants */
	int DRV_B = FB + 4 + 146;  /* 690 */
	int KB_B = 1020;
	int kwBorder = 14;
	int keyW = 42, keyH = 42, keyG = 4, kwPad = 12;
	int kwL = FL + kwBorder;            /* 18 */
	int kwR = 754 - kwBorder;           /* 740 */
	int kwB = KB_B - kwBorder;          /* 1006 */
	int kwContentH = 5 * keyH + 4 * keyG + 2 * kwPad;  /* 250 */
	int kwT = kwB - kwContentH;         /* 756 */
	int kwW = kwR - kwL;

	/* Control buttons (EXIT, DISK) — centered between drives and keyboard well */
	int btnY = kwT - 50;  /* 706 */
	int ctrX = kwL + kwW / 2;
	int pwrBW = 80, pwrBH = 36;
	int dskBW = 80, dskBH = 36;

	ctrl_exit_btn.x = ctrX - 90;
	ctrl_exit_btn.y = btnY;
	ctrl_exit_btn.w = pwrBW;
	ctrl_exit_btn.h = pwrBH;
	ctrl_exit_btn.keycode = KBTOUCH_EXIT;
	ctrl_exit_btn.label = "EXIT";

	ctrl_disk_btn.x = ctrX + 28;
	ctrl_disk_btn.y = btnY;
	ctrl_disk_btn.w = dskBW;
	ctrl_disk_btn.h = dskBH;
	ctrl_disk_btn.keycode = KBTOUCH_DISK;
	ctrl_disk_btn.label = "DISK";

	/* Keyboard touch zone starts at control buttons */
	kb_top_y = btnY - 4;

	build_qwerty_layout(kwL, kwR, kwT, kwB);

	/* Build gamepad layout in same well area */
	int well_xres = kwW;
	build_gamepad_layout(well_xres, kwT, kwB);

	/* Offset gamepad buttons by well left edge (they were relative to x=0) */
	for (int i = 0; i < gamepad_count; i++)
		gamepad_buttons[i].x += kwL;

	current_layout = KEYBOARD_GAMEPAD;
	kb_dirty = 1;

	fprintf(stderr, "kindle_keyboard: init xres=%d yres=%d top_y=%d gamepad=%d qwerty=%d\n",
		fb_xres, fb_yres, kb_top_y, gamepad_count, qwerty_count);
}

/*
 * Draw the full Apple IIe computer surround: monitor + drives + keyboard case.
 * Faithfully matches the HTML reference layout.
 */
static int surround_drawn = 0;

static void
draw_monitor_surround(void)
{
	if (surround_drawn) return;

	int W = 758, H = 1024;

	/* ── Constants from HTML ── */
	int FL = 4, FR = 710, FT = 4, FB = 540;
	int FW = FR - FL, FH = FB - FT;
	int SL = 710, SR = 754, ST = 4, SB = 540;
	int SW = SR - SL;

	/* Background */
	kindle_fb_rect(0, 0, W, H, 230);

	/* ════════════════════════════════════════
	 *  MONITOR — component 1
	 * ════════════════════════════════════════ */

	/* ── OUTER CASE (front face) ── */
	kindle_fb_rect(FL, FT, FW, FH, 195);
	/* Case edge bevels */
	kindle_fb_rect(FL, FT, FW, 5, 210);       /* top highlight */
	kindle_fb_rect(FL, FT, 5, FH, 205);       /* left highlight */
	kindle_fb_rect(FL, FB - 5, FW, 5, 165);   /* bottom shadow */
	kindle_fb_rect(FR - 3, FT, 3, FH, 172);   /* right edge */

	/* ── SIDE STRIP ── */
	kindle_fb_rect(SL, ST, SW, SB - ST, 185);
	kindle_fb_rect(SL, ST, 2, SB - ST, 168);  /* left edge (shadow) */
	kindle_fb_rect(SR - 3, ST, 3, SB - ST, 175); /* right edge */

	/* ── RECESSED BEZEL FRAME ── */
	int BF_L = FL + 30, BF_R = FR - 30, BF_T = FT + 26, BF_B = FB - 30;
	int BFW = BF_R - BF_L, BFH = BF_B - BF_T;

	/* Recess shadow (dark line where case steps down to bezel) */
	kindle_fb_rect(BF_L - 2, BF_T - 2, BFW + 4, BFH + 4, 0x00);
	kindle_fb_rect(BF_L - 2, BF_T - 2, BFW + 4, 3, 100); /* top shadow */
	kindle_fb_rect(BF_L - 2, BF_T - 2, 3, BFH + 4, 105); /* left shadow */

	/* Bezel frame face (medium tan) */
	kindle_fb_rect(BF_L, BF_T, BFW, BFH, 165);

	/* Bezel frame bevels (sloped surface toward screen) */
	kindle_fb_rect(BF_L + 3, BF_T + 3, BFW - 6, 34, 178);  /* top lighter */
	kindle_fb_rect(BF_L + 3, BF_T + 3, 38, BFH - 6, 175);  /* left lighter */
	kindle_fb_rect(BF_L + 3, BF_B - 37, BFW - 6, 34, 148); /* bottom darker */
	kindle_fb_rect(BF_R - 41, BF_T + 3, 38, BFH - 6, 152); /* right darker */

	/* ── DARK INNER BORDER ── */
	int DB_L = BF_L + 42, DB_R = BF_R - 42, DB_T = BF_T + 38, DB_B = BF_B - 38;
	int DBW = DB_R - DB_L, DBH = DB_B - DB_T;

	/* Dark shadow ring around screen */
	kindle_fb_rect(DB_L - 6, DB_T - 6, DBW + 12, DBH + 12, 70);
	/* Slightly lighter inner ring */
	kindle_fb_rect(DB_L - 3, DB_T - 3, DBW + 6, DBH + 6, 85);

	/* ── SCREEN GLASS ── */
	kindle_fb_rect(DB_L, DB_T, DBW, DBH, 0x00);

	/* Slight screen edge glow/reflection */
	kindle_fb_rect(DB_L + 2, DB_T + 2, DBW - 4, 4, 40);

	/* ── CASE DETAILS ── */

	/* Top center — small embossed indent (mold detail) */
	{
		int tcX = FL + FW / 2 - 10;
		kindle_fb_rect(tcX, FT + 10, 20, 10, 180);
		kindle_fb_rect(tcX, FT + 10, 20, 1, 0x00);
		kindle_fb_rect(tcX, FT + 19, 20, 1, 0x00);
		kindle_fb_rect(tcX, FT + 10, 1, 10, 0x00);
		kindle_fb_rect(tcX + 19, FT + 10, 1, 10, 0x00);
		kindle_fb_rect(tcX + 4, FT + 13, 5, 4, 170);
		kindle_fb_rect(tcX + 11, FT + 13, 5, 4, 170);
	}

	/* Bottom center — small embossed indent */
	{
		int bcX = FL + FW / 2 - 8;
		kindle_fb_rect(bcX, FB - 18, 16, 8, 180);
		kindle_fb_rect(bcX, FB - 18, 16, 1, 0x00);
		kindle_fb_rect(bcX, FB - 11, 16, 1, 0x00);
		kindle_fb_rect(bcX, FB - 18, 1, 8, 0x00);
		kindle_fb_rect(bcX + 15, FB - 18, 1, 8, 0x00);
		kindle_fb_rect(bcX + 4, FB - 16, 8, 4, 172);
	}

	/* ── SIDE STRIP DETAILS ── */

	/* Button 1 (upper) */
	{
		int b1Y = ST + 30;
		kindle_fb_rect(SL + 10, b1Y, 24, 20, 178);
		kindle_fb_rect(SL + 10, b1Y, 24, 2, 0x00);
		kindle_fb_rect(SL + 10, b1Y + 18, 24, 2, 0x00);
		kindle_fb_rect(SL + 10, b1Y, 2, 20, 0x00);
		kindle_fb_rect(SL + 32, b1Y, 2, 20, 0x00);
		kindle_fb_rect(SL + 13, b1Y + 3, 18, 14, 185);
	}

	/* Button 2 (lower) */
	{
		int b2Y = ST + 60;
		kindle_fb_rect(SL + 10, b2Y, 24, 20, 178);
		kindle_fb_rect(SL + 10, b2Y, 24, 2, 0x00);
		kindle_fb_rect(SL + 10, b2Y + 18, 24, 2, 0x00);
		kindle_fb_rect(SL + 10, b2Y, 2, 20, 0x00);
		kindle_fb_rect(SL + 32, b2Y, 2, 20, 0x00);
		kindle_fb_rect(SL + 13, b2Y + 3, 18, 14, 185);
	}

	/* ════════════════════════════════════════
	 *  DISK DRIVE SECTION — component 2
	 * ════════════════════════════════════════ */

	/* Dark separator line */
	kindle_fb_rect(FL, FB, FW + SW, 4, 0x00);

	int DRV_T = FB + 4;
	int DRV_B = DRV_T + 146;
	int DRV_H = DRV_B - DRV_T;

	/* Case body */
	kindle_fb_rect(FL, DRV_T, FW, DRV_H, 195);
	/* Side strip continues */
	kindle_fb_rect(SL, DRV_T, SW, DRV_H, 185);
	kindle_fb_rect(SL, DRV_T, 2, DRV_H, 168);

	/* Case bevels */
	kindle_fb_rect(FL, DRV_T, FW, 3, 208);
	kindle_fb_rect(FL, DRV_T, 4, DRV_H, 205);
	kindle_fb_rect(FL, DRV_B - 4, FW, 4, 162);
	kindle_fb_rect(FR - 3, DRV_T, 3, DRV_H, 172);

	/* Bottom dark line */
	kindle_fb_rect(FL, DRV_B - 2, FW + SW, 2, 0x00);

	/* Drive dimensions */
	int DW = 295, DDH = 108;
	int DGAP = 30;
	int dtotal = DW * 2 + DGAP;
	int dOffX = FL + (FW - dtotal) / 2;
	int dOffY = DRV_T + (DRV_H - DDH) / 2;
	int D1X = dOffX;
	int D2X = dOffX + DW + DGAP;

	draw_drive(D1X, dOffY, DW);
	draw_drive(D2X, dOffY, DW);

	/* Apple rainbow badges on side strip */
	draw_side_badge(SL + 6, DRV_B - 46);
	draw_side_badge(SL + 6, FB - 50);

	/* ════════════════════════════════════════
	 *  KEYBOARD SECTION — component 3
	 * ════════════════════════════════════════ */

	int KB_T = DRV_B;
	int KB_B = 1020;
	int KB_H = KB_B - KB_T;

	/* Case body */
	kindle_fb_rect(FL, KB_T, FW, KB_H, 195);
	/* Side strip continues */
	kindle_fb_rect(SL, KB_T, SW, KB_H, 185);
	kindle_fb_rect(SL, KB_T, 2, KB_H, 168);
	/* Case edge highlights */
	kindle_fb_rect(FL, KB_T, FW, 3, 208);
	kindle_fb_rect(FL, KB_T, 4, KB_H, 205);
	kindle_fb_rect(FL, KB_B - 4, FW + SW, 4, 162);
	kindle_fb_rect(FR - 3, KB_T, 3, KB_H, 172);

	/* ── CONTROL BUTTONS (EXIT, DISK) ── */
	draw_ctrl_button(&ctrl_exit_btn);
	draw_ctrl_button(&ctrl_disk_btn);

	/* ── KEYBOARD WELL ── */
	int kwBorder = 14;
	int kwPad_s = 12;
	int keyH_s = 42, keyG_s = 4;
	int kwL = FL + kwBorder, kwR = 754 - kwBorder;
	int kwB = KB_B - kwBorder;
	int kwContentH = 5 * keyH_s + 4 * keyG_s + 2 * kwPad_s;
	int kwT = kwB - kwContentH;
	int kwW = kwR - kwL, kwH = kwB - kwT;

	/* Well recess (dark base visible between keys) */
	kindle_fb_rect(kwL, kwT, kwW, kwH, 105);
	/* Well border */
	kindle_fb_rect(kwL - 1, kwT - 1, kwW + 2, 1, 0x00);
	kindle_fb_rect(kwL - 1, kwB, kwW + 2, 1, 0x00);
	kindle_fb_rect(kwL - 1, kwT - 1, 1, kwH + 2, 0x00);
	kindle_fb_rect(kwR, kwT - 1, 1, kwH + 2, 0x00);
	/* Inner shadow edges */
	kindle_fb_rect(kwL, kwT, kwW, 2, 80);
	kindle_fb_rect(kwL, kwT, 2, kwH, 85);
	/* Inner highlight edges */
	kindle_fb_rect(kwL, kwB - 2, kwW, 2, 135);
	kindle_fb_rect(kwR - 2, kwT, 2, kwH, 130);

	surround_drawn = 1;
}

/* Draw the Open Apple and Closed Apple key decorations after the keys
 * have been drawn by draw_button(). These are special icons on row 4. */
static void
draw_apple_key_icons(void)
{
	int FL = 4;
	int KB_B = 1020;
	int kwBorder = 14;
	int kwPad = 12;
	int keyW = 42, keyH = 42, keyG = 4;
	int kwL = FL + kwBorder;
	int kwR = 754 - kwBorder;
	int kwB = KB_B - kwBorder;
	int kwContentH = 5 * keyH + 4 * keyG + 2 * kwPad;
	int kwT = kwB - kwContentH;

	int kx0 = kwL + kwPad;
	int ky = kwT + kwPad + 4 * (keyH + keyG);  /* row 4 Y */

	/* OA position: after CAPS(keyW+14+keyG) + ~(keyW+keyG) */
	int oaKx = kx0 + (keyW + 14 + keyG) + (keyW + keyG);

	/* Open Apple key: outlined square */
	kindle_fb_rect(oaKx + 16, ky + 14, 10, 10, 120);
	kindle_fb_rect(oaKx + 16, ky + 14, 10, 1, 0x00);
	kindle_fb_rect(oaKx + 16, ky + 23, 10, 1, 0x00);
	kindle_fb_rect(oaKx + 16, ky + 14, 1, 10, 0x00);
	kindle_fb_rect(oaKx + 25, ky + 14, 1, 10, 0x00);

	/* CA position: after OA(keyW+keyG) + SPACE + keyG */
	int rowEnd = kwR - kwPad;
	int arrowKeys = 4;
	int spaceEnd = rowEnd - (keyW * arrowKeys + keyG * arrowKeys + keyW + keyG);
	int caKx = spaceEnd + keyG;

	/* Closed Apple key: solid apple shape */
	kindle_fb_rect(caKx + 15, ky + 12, 14, 16, 0x00);
	kindle_fb_rect(caKx + 20, ky + 8, 4, 5, 0x00);
}

void
kindle_keyboard_draw(void)
{
	/* Draw the monitor surround (only once) */
	draw_monitor_surround();

	if (!kb_dirty)
		return;

	struct kb_button *buttons;
	int count;

	if (current_layout == KEYBOARD_GAMEPAD) {
		buttons = gamepad_buttons;
		count = gamepad_count;
	} else {
		buttons = qwerty_buttons;
		count = qwerty_count;
	}

	/* Redraw the keyboard well background (keys sit on top) */
	{
		int FL = 4;
		int KB_B = 1020;
		int kwBorder = 14;
		int kwPad_l = 12;
		int keyH_l = 42, keyG_l = 4;
		int kwL = FL + kwBorder, kwR = 754 - kwBorder;
		int kwB = KB_B - kwBorder;
		int kwContentH = 5 * keyH_l + 4 * keyG_l + 2 * kwPad_l;
		int kwT = kwB - kwContentH;
		int kwW = kwR - kwL, kwH = kwB - kwT;

		kindle_fb_rect(kwL, kwT, kwW, kwH, 105);
		kindle_fb_rect(kwL - 1, kwT - 1, kwW + 2, 1, 0x00);
		kindle_fb_rect(kwL - 1, kwB, kwW + 2, 1, 0x00);
		kindle_fb_rect(kwL - 1, kwT - 1, 1, kwH + 2, 0x00);
		kindle_fb_rect(kwR, kwT - 1, 1, kwH + 2, 0x00);
		kindle_fb_rect(kwL, kwT, kwW, 2, 80);
		kindle_fb_rect(kwL, kwT, 2, kwH, 85);
		kindle_fb_rect(kwL, kwB - 2, kwW, 2, 135);
		kindle_fb_rect(kwR - 2, kwT, 2, kwH, 130);
	}

	/* Determine font scale: 1 for small key labels to match HTML ls=1 for
	 * modifier keys, 2 for regular keys (matching HTML default ls=2). */
	int font_scale = 2;

	for (int i = 0; i < count; i++) {
		if (i == pressed_index && current_layout == pressed_layout)
			draw_button_pressed(&buttons[i], font_scale);
		else
			draw_button(&buttons[i], font_scale);
	}

	/* Draw special key decorations for QWERTY layout */
	if (current_layout == KEYBOARD_QWERTY) {
		draw_apple_key_icons();
	}

	kb_dirty = 0;
}

int
kindle_keyboard_touch(int x, int y)
{
	/* Ignore touches above keyboard area */
	if (y < kb_top_y)
		return KBTOUCH_NONE;

	/* Check control buttons first (EXIT, DISK) */
	if (x >= ctrl_exit_btn.x && x < ctrl_exit_btn.x + ctrl_exit_btn.w &&
	    y >= ctrl_exit_btn.y && y < ctrl_exit_btn.y + ctrl_exit_btn.h)
		return KBTOUCH_EXIT;
	if (x >= ctrl_disk_btn.x && x < ctrl_disk_btn.x + ctrl_disk_btn.w &&
	    y >= ctrl_disk_btn.y && y < ctrl_disk_btn.y + ctrl_disk_btn.h)
		return KBTOUCH_DISK;

	struct kb_button *buttons;
	int count;

	if (current_layout == KEYBOARD_GAMEPAD) {
		buttons = gamepad_buttons;
		count = gamepad_count;
	} else {
		buttons = qwerty_buttons;
		count = qwerty_count;
	}

	for (int i = 0; i < count; i++) {
		struct kb_button *b = &buttons[i];
		if (x >= b->x && x < b->x + b->w &&
		    y >= b->y && y < b->y + b->h) {
			if (b->keycode == KBTOUCH_TOGGLE) {
				kindle_keyboard_toggle();
				return KBTOUCH_TOGGLE;
			}
			/* Mark this key as pressed for visual feedback */
			pressed_index = i;
			pressed_layout = current_layout;
			kb_dirty = 1;
			return b->keycode;
		}
	}

	return KBTOUCH_NONE;
}

void
kindle_keyboard_toggle(void)
{
	if (current_layout == KEYBOARD_GAMEPAD)
		current_layout = KEYBOARD_QWERTY;
	else
		current_layout = KEYBOARD_GAMEPAD;
	kb_dirty = 1;
}

int
kindle_keyboard_get_layout(void)
{
	return current_layout;
}

int
kindle_keyboard_get_top_y(void)
{
	return kb_top_y;
}

void
kindle_keyboard_get_screen_rect(int *x, int *y, int *w, int *h)
{
	if (x) *x = monitor_screen_x;
	if (y) *y = monitor_screen_y;
	if (w) *w = monitor_screen_w;
	if (h) *h = monitor_screen_h;
}

void
kindle_keyboard_clear_pressed(void)
{
	if (pressed_index >= 0) {
		pressed_index = -1;
		pressed_layout = -1;
		kb_dirty = 1;
	}
}

int
kindle_keyboard_is_dirty(void)
{
	return kb_dirty;
}

int
kindle_keyboard_has_pressed(void)
{
	return pressed_index >= 0;
}
