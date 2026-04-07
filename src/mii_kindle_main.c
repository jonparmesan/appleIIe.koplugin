/*
 * mii_kindle_main.c - Apple IIe emulator for Kindle e-ink
 *
 * Main loop: boots Apple IIe, loads disk image, renders HIRES to
 * e-ink framebuffer, maps touchscreen to keyboard input.
 *
 * Usage: apple2 <disk_image.do> [disk_image_side_b.do]
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/time.h>

#include "mii.h"
#include "mii_video.h"
#include "mii_sw.h"
#include "mii_slot.h"
#include "mii_kindle_fb.h"
#include "mii_kindle_input.h"
#include "mii_kindle_touch.h"
#include "mii_kindle_keyboard.h"

static volatile int running = 1;
static int g_frame_count = 0;

static void
sighandler(int sig)
{
	fprintf(stderr, "kindle-apple2: signal %d, frame %d\n", sig, g_frame_count);
	fflush(stderr);
	running = 0;
}

static void
crashhandler(int sig)
{
	fprintf(stderr, "kindle-apple2: CRASH signal %d, frame %d\n", sig, g_frame_count);
	fflush(stderr);
	_exit(1);
}

/* Disk image scanning for the DISK button */
#define MAX_DISKS 64
static char *disk_paths[MAX_DISKS];
static int disk_count = 0;
static int current_disk_idx = 0;

static int
has_disk_ext(const char *name)
{
	const char *dot = strrchr(name, '.');
	if (!dot) return 0;
	dot++;
	return strcasecmp(dot, "dsk") == 0 ||
	       strcasecmp(dot, "do") == 0 ||
	       strcasecmp(dot, "po") == 0 ||
	       strcasecmp(dot, "nib") == 0 ||
	       strcasecmp(dot, "woz") == 0;
}

static void
scan_disks(const char *dir)
{
	DIR *d = opendir(dir);
	if (!d) return;
	struct dirent *ent;
	while ((ent = readdir(d)) != NULL && disk_count < MAX_DISKS) {
		if (ent->d_name[0] == '.') continue;
		if (!has_disk_ext(ent->d_name)) continue;
		char path[512];
		snprintf(path, sizeof(path), "%s/%s", dir, ent->d_name);
		disk_paths[disk_count++] = strdup(path);
	}
	closedir(d);
	/* Sort alphabetically */
	for (int i = 0; i < disk_count - 1; i++)
		for (int j = i + 1; j < disk_count; j++)
			if (strcmp(disk_paths[i], disk_paths[j]) > 0) {
				char *tmp = disk_paths[i];
				disk_paths[i] = disk_paths[j];
				disk_paths[j] = tmp;
			}
}

static int
getmsec(void)
{
	static int ts = 0;
	struct timeval tv;
	gettimeofday(&tv, NULL);
	int tc = tv.tv_usec / 1000 + 1000 * (0xFFFFF & tv.tv_sec);
	if (ts == 0) ts = tc;
	return tc - ts;
}

int
main(int argc, const char *argv[])
{
	const char *disk1_path = NULL;
	const char *disk2_path = NULL;
	int force_mono = 0;

	/* Parse arguments: optional --mono flag, then disk paths */
	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--mono") == 0) {
			force_mono = 1;
		} else if (!disk1_path) {
			disk1_path = argv[i];
		} else if (!disk2_path) {
			disk2_path = argv[i];
		}
	}
	if (!disk1_path) {
		fprintf(stderr,
			"kindle-apple2 - Apple IIe emulator for Kindle\n"
			"Usage: %s [--mono] <disk1.do> [disk2.do]\n"
			"\n"
			"  --mono    Force monochrome rendering (no grayscale dithering)\n",
			argv[0]);
		return 1;
	}

	signal(SIGINT, sighandler);
	signal(SIGTERM, sighandler);
	signal(SIGSEGV, crashhandler);
	signal(SIGBUS, crashhandler);
	signal(SIGABRT, crashhandler);
	signal(SIGFPE, crashhandler);

	/* Open log file — APPEND so script-level logs aren't overwritten */
	FILE *logf = fopen("/mnt/us/extensions/Apple2/apple2.log", "a");
	if (logf) {
		dup2(fileno(logf), STDERR_FILENO);
		fclose(logf);
	}
	/* Make stderr line-buffered so logs appear even on crash */
	setvbuf(stderr, NULL, _IOLBF, 0);

	fprintf(stderr, "kindle-apple2: starting (pid %d)\n", getpid());
	fprintf(stderr, "  Disk 1: %s\n", disk1_path);
	if (disk2_path)
		fprintf(stderr, "  Disk 2: %s\n", disk2_path);

	/* --- Initialize emulator --- */
	mii_t mii = {};
	uint32_t flags = MII_INIT_SILENT | MII_INIT_NSC;

	mii_init(&mii);

	/* Install Disk II in slot 6 */
	if (mii_slot_drv_register(&mii, 6, "disk2") < 0) {
		fprintf(stderr, "Failed to register disk2 driver\n");
		return 1;
	}

	mii_prepare(&mii, flags);

	/* Load disk images */
	if (mii_slot_command(&mii, 6, MII_SLOT_DRIVE_LOAD + 0, (void*)disk1_path) < 0) {
		fprintf(stderr, "Failed to load disk 1: %s\n", disk1_path);
		return 1;
	}
	if (disk2_path) {
		if (mii_slot_command(&mii, 6, MII_SLOT_DRIVE_LOAD + 1, (void*)disk2_path) < 0) {
			fprintf(stderr, "Failed to load disk 2: %s\n", disk2_path);
			/* non-fatal, continue with just disk 1 */
		}
	}

	mii_reset(&mii, true);
	mii.state = MII_RUNNING;

	/* Force monochrome only if --mono flag is set.
	 * Otherwise, use color rendering with grayscale dithering. */
	if (force_mono)
		mii.video.monochrome = 1;

	/* --- Initialize Kindle framebuffer --- */
	if (kindle_fb_init() < 0) {
		fprintf(stderr, "Failed to init framebuffer\n");
		mii_dispose(&mii);
		return 1;
	}

	fprintf(stderr, "kindle-apple2: framebuffer ok (game_h=%d)\n",
		kindle_fb_get_game_h());

	/* Initialize keyboard input (stdin from kterm, if available) */
	kindle_input_init();

	/* Initialize touchscreen input */
	if (kindle_touch_init(kindle_fb_get_xres(), kindle_fb_get_yres()) < 0)
		fprintf(stderr, "kindle-apple2: no touch device, keyboard-only mode\n");

	/* Initialize virtual keyboard (game pad + QWERTY) */
	kindle_keyboard_init(kindle_fb_get_xres(), kindle_fb_get_yres());

	/* Scan disks directory for disk switching */
	{
		/* Derive disks dir from the disk1 path's parent */
		char disks_dir[512];
		strncpy(disks_dir, disk1_path, sizeof(disks_dir) - 1);
		disks_dir[sizeof(disks_dir) - 1] = '\0';
		char *slash = strrchr(disks_dir, '/');
		if (slash) *slash = '\0';
		else strcpy(disks_dir, "/mnt/us/extensions/Apple2/disks");
		scan_disks(disks_dir);

		/* Find current disk in the list */
		for (int i = 0; i < disk_count; i++) {
			if (strcmp(disk_paths[i], disk1_path) == 0) {
				current_disk_idx = i;
				break;
			}
		}
		fprintf(stderr, "kindle-apple2: %d disks found, current=%d\n",
			disk_count, current_disk_idx);
	}

	fprintf(stderr, "kindle-apple2: running (mode=%s)\n",
		force_mono ? "mono" : "dithered");

	/* --- Main loop --- */
	int last_update_ms = 0;
	int update_interval_ms = 150; /* ~6-7 fps for e-ink */
	uint32_t last_frame_seed = 0; /* track video changes */
	int unpress_countdown = 0;    /* frames until pressed key clears */

	while (running && mii.state == MII_RUNNING) {
		/* Check for touch input (keyboard buttons, exit) */
		int touch = kindle_touch_poll();
		if (touch == TOUCH_EXIT_BTN) {
			running = 0;
			break;
		}
		if (touch == TOUCH_DISK && disk_count > 1) {
			/* Cycle to next disk image */
			current_disk_idx = (current_disk_idx + 1) % disk_count;
			const char *new_disk = disk_paths[current_disk_idx];
			fprintf(stderr, "kindle-apple2: switching to disk %d: %s\n",
				current_disk_idx, new_disk);
			mii_slot_command(&mii, 6,
				MII_SLOT_DRIVE_LOAD + 0, (void *)new_disk);
			mii_reset(&mii, true);
		}
		if (touch == TOUCH_KEYBOARD) {
			int key = kindle_touch_get_last_key();
			if (key > 0) {
				mii_keypress(&mii, key);
				/* Key was pressed — schedule visual unpress after 2 frames */
				unpress_countdown = 2;
			}
		}

		/* Check for stdin keyboard input (kterm, if available) */
		if (kindle_input_poll(&mii))
			break; /* quit requested */

		/* If exit prompt is showing, pause emulation and rendering */
		if (kindle_input_is_paused()) {
			usleep(50000); /* 50ms */
			continue;
		}

		/* Run a batch of Apple II instructions (~100ms of emulated time) */
		mii_run(&mii);

		/* Render to e-ink at limited framerate */
		int now = getmsec();
		if (now - last_update_ms >= update_interval_ms) {
			int frame_changed = (mii.video.frame_seed != last_frame_seed);
			int kb_dirty = kindle_keyboard_is_dirty();

			/* Render if game frame changed OR keyboard needs redraw */
			if (!frame_changed && !kb_dirty) {
				usleep(1000);
				continue;
			}

			last_update_ms = now;

			/* Render game frame only if it actually changed */
			if (frame_changed) {
				last_frame_seed = mii.video.frame_seed;

				if (force_mono) {
					uint16_t base = mii.video.base_addr;
					if (base != 0x2000 && base != 0x4000)
						base = 0x2000;
					const uint8_t *vram = mii.bank[0].mem;
					kindle_fb_render_hires(vram, base);
				} else {
					kindle_fb_render_pixels(mii.video.pixels);
				}
			}

			/* Draw virtual keyboard below game area */
			kindle_keyboard_draw();

			/* Trigger e-ink update */
			kindle_fb_update();

			/* Count down to clear pressed-key highlight */
			if (unpress_countdown > 0) {
				unpress_countdown--;
				if (unpress_countdown == 0)
					kindle_keyboard_clear_pressed();
			}

			g_frame_count++;

			/* Log status every 50 frames (~7.5 sec) */
			if (g_frame_count % 50 == 0) {
				fprintf(stderr, "kindle-apple2: frame %d, PC=$%04X, base=$%04X, state=%d, mode=%s\n",
					g_frame_count, mii.cpu.PC, mii.video.base_addr,
					mii.state, force_mono ? "mono" : "dithered");
			}
		}

		/* Small sleep to prevent burning CPU when not rendering */
		usleep(1000); /* 1ms */
	}

	fprintf(stderr, "kindle-apple2: shutting down (%d frames, PC=$%04X, state=%d)\n",
		g_frame_count, mii.cpu.PC, mii.state);

	/* --- Cleanup --- */
	kindle_touch_close();
	kindle_input_close();
	kindle_fb_close();
	mii_dispose(&mii);

	return 0;
}
