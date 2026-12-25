/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Licence plate reader for the STM32N6570-DK.
 *
 * This file reads from top to bottom in the order in which the program runs:
 *
 *   main()            start everything, then repeat for every camera frame:
 *     1. camera_get()      two images of the same moment: one for the NPU, one for the screen
 *     2. find_plates()     detector network on the NPU, boxes linked to plates of earlier frames
 *     3. read_plates()     cut each plate, reader network on the NPU, vote over several frames
 *     4. draw_plates()     boxes and text
 *     5. show()            hand the image to the display
 *     6. print_status()    speed on the console, every few seconds
 */
#include <stdio.h>
#include <zephyr/drivers/display.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/watchdog.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "app_config.h"
#include "camera.h"
#include "image.h"
#include "link.h"
#include "npu.h"
#include "track.h"

LOG_MODULE_REGISTER(main, LOG_LEVEL_INF);

/* Everything known about the camera frame being processed */
struct frame {
	uint32_t number;
	uint32_t time_ms;
	uint32_t npu_ms; /* time of the detector network */
	struct camera_pair img;
	struct image screen; /* img.screen as a drawable image */
	int plates;
	struct plate_box box[PLATE_MAX]; /* screen pixels */
	struct track *track[PLATE_MAX];  /* the same plate over time, NULL if the table is full */
};

static const struct device *const lcd = DEVICE_DT_GET(DT_CHOSEN(zephyr_display));
static const struct device *const wdt = DEVICE_DT_GET(DT_ALIAS(watchdog0));
static const struct gpio_dt_spec led_plate = GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios);
static const struct gpio_dt_spec led_error = GPIO_DT_SPEC_GET(DT_ALIAS(led1), gpios);
static struct tracker tracker;

static void start_everything(void);
static void find_plates(struct frame *f);
static void read_plates(struct frame *f);
static void draw_plates(struct frame *f);
static void show(struct frame *f);
static void print_status(const struct frame *f);
static void enter(const char *step);

int main(void)
{
	static struct frame f;

	start_everything();

	while (true) {
		enter("camera");
		int ret = camera_get(&f.img);

		gpio_pin_set_dt(&led_error, ret != 0);
		if (ret != 0) {
			LOG_WRN("no camera image (%d)", ret);
			continue; /* the watchdog restarts the board if this goes on */
		}
		f.time_ms = k_uptime_get_32();
		f.screen = (struct image){(uint16_t *)f.img.screen->buffer, SCREEN_W, SCREEN_H};

		find_plates(&f);
		read_plates(&f);
		draw_plates(&f);
		show(&f);
		print_status(&f);

		gpio_pin_set_dt(&led_plate, f.plates > 0);
		wdt_feed(wdt, 0);
		f.number++;
	}
}

/* ---- Start ------------------------------------------------------------------------------ */

static void stop_on_error(const char *what, int ret)
{
	if (ret < 0) {
		LOG_ERR("%s failed (%d)", what, ret);
		gpio_pin_set_dt(&led_error, 1);
		k_sleep(K_FOREVER);
	}
}

static int watchdog_start(void)
{
	const struct wdt_timeout_cfg cfg = {
		.window = {.max = WATCHDOG_MS}, .flags = WDT_FLAG_RESET_SOC,
	};
	int channel = wdt_install_timeout(wdt, &cfg);

	return channel < 0 ? channel : wdt_setup(wdt, WDT_OPT_PAUSE_HALTED_BY_DBG);
}

/* What the main loop is doing, and since when. A timer reports a step that takes too long. */
static const char *volatile step_name = "start";
static volatile uint32_t step_ms;

static void enter(const char *step)
{
	step_name = step;
	step_ms = k_uptime_get_32();
}

static void stuck_check(struct k_timer *timer)
{
	uint32_t ms = k_uptime_get_32() - step_ms;

	ARG_UNUSED(timer);
	if (ms > STUCK_MS) {
		printk("STUCK for %u ms in step: %s\n", ms, step_name);
	}
}

static K_TIMER_DEFINE(stuck_timer, stuck_check, NULL);

static void start_everything(void)
{
	gpio_pin_configure_dt(&led_plate, GPIO_OUTPUT_INACTIVE);
	gpio_pin_configure_dt(&led_error, GPIO_OUTPUT_INACTIVE);

	stop_on_error("display", display_set_pixel_format(lcd, PIXEL_FORMAT_RGB_565));
	stop_on_error("NPU", npu_start());
	stop_on_error("camera", camera_start());
	stop_on_error("watchdog", watchdog_start());

	enter("first frame");
	k_timer_start(&stuck_timer, K_SECONDS(1), K_SECONDS(1));
	LOG_INF("running");
}

/* ---- 2. Find plates ----------------------------------------------------------------------- */

static void find_plates(struct frame *f)
{
	const float scale = (float)SCREEN_W / NET_W;
	uint32_t start = k_uptime_get_32();

	enter("find plates");
	f->plates = npu_find_plates(f->img.net->buffer, f->box, PLATE_MAX);
	f->npu_ms = k_uptime_get_32() - start;
	camera_release_net(f->img.net);
	stop_on_error("detector network", f->plates);

	for (int i = 0; i < f->plates; i++) {
		struct plate_box *b = &f->box[i];

		b->x0 *= scale; /* network pixels -> screen pixels */
		b->y0 *= scale;
		b->x1 *= scale;
		b->y1 *= scale;
		f->track[i] = track_update(&tracker, b, f->time_ms);
	}
}

/* ---- 3. Read plates ------------------------------------------------------------------------ */

/* Runs once per confirmed plate: console line and message to the PC. */
static void report(const struct frame *f, const struct plate_box *b, const char *text, float conf)
{
	static struct plate_event e;
	char pretty[PLATE_TEXT_MAX + 2];

	plate_text_pretty(text, pretty);
	printk("PLATE %s  confidence %d%%  frame %u\n", pretty, (int)(conf * 100.0f), f->number);

	e.frame = f->number;
	e.time_ms = f->time_ms;
	e.conf = conf;
	snprintf(e.text, sizeof(e.text), "%s", text);
	e.x = (int)b->x0;
	e.y = (int)b->y0;
	e.w = (int)(b->x1 - b->x0);
	e.h = (int)(b->y1 - b->y0);
	image_crop_grey(&f->screen, b->x0, b->y0, b->x1, b->y1, e.image, PACKET_IMAGE_W,
			PACKET_IMAGE_H);
	link_send(&e);
}

static void read_plate(const struct frame *f, const struct plate_box *b, struct track *t)
{
	float mx = (b->x1 - b->x0) * READ_MARGIN_X, my = (b->y1 - b->y0) * READ_MARGIN_Y;
	char text[PLATE_TEXT_MAX];
	float conf;

	image_crop_grey(&f->screen, b->x0 - mx, b->y0 - my, b->x1 + mx, b->y1 + my,
			npu_read_input(), READ_W, READ_H);
	if (npu_read_plate(text, &conf) != 0 || conf < READ_MIN_CONF || !plate_text_valid(text)) {
		return;
	}
	if (track_vote(t, text, conf)) { /* true once, when enough readings agree */
		const char *winner = track_text(t, &conf);

		if (track_is_new(&tracker, winner, f->time_ms)) {
			report(f, b, winner, conf);
		}
	}
}

static void read_plates(struct frame *f)
{
	int reads = 0;

	enter("read plates");
	for (int i = 0; i < f->plates && reads < READ_PER_FRAME; i++) {
		const struct plate_box *b = &f->box[i];
		struct track *t = f->track[i];

		if (t != NULL && !t->reported && b->x1 - b->x0 >= READ_MIN_WIDTH) {
			read_plate(f, b, t);
			reads++;
		}
	}
}

/* ---- 4. Draw ---------------------------------------------------------------------------------- */

#define GREEN  RGB565(0, 230, 60)  /* confirmed plate */
#define YELLOW RGB565(255, 210, 0) /* found, still being read */
#define BLACK  RGB565(0, 0, 0)
#define WHITE  RGB565(255, 255, 255)

static void label(const struct image *im, int x, int y, const char *s, uint16_t color)
{
	image_fill(im, x, y, x + image_text_width(s) + 8, y + image_text_height() + 2, BLACK);
	image_text(im, x + 4, y + 1, s, color);
}

static void draw_plate(const struct image *im, const struct plate_box *b, const struct track *t)
{
	const char *text = t != NULL ? track_text(t, NULL) : "";
	uint16_t color = t != NULL && t->reported ? GREEN : YELLOW;
	int above = (int)b->y0 - image_text_height() - 8;

	image_frame(im, (int)b->x0, (int)b->y0, (int)b->x1, (int)b->y1, 3, color);
	if (text[0] != '\0') {
		char pretty[PLATE_TEXT_MAX + 2];

		plate_text_pretty(text, pretty);
		label(im, (int)b->x0, above < 0 ? (int)b->y1 + 6 : above, pretty, color);
	}
}

static void draw_plates(struct frame *f)
{
	static uint32_t last_ms;
	char line[48];

	enter("draw");
	for (int i = 0; i < f->plates; i++) {
		draw_plate(&f->screen, &f->box[i], f->track[i]);
	}
	snprintf(line, sizeof(line), "%u fps  NPU %u ms", 1000U / MAX(f->time_ms - last_ms, 1U),
		 f->npu_ms);
	label(&f->screen, 4, 4, line, WHITE);
	last_ms = f->time_ms;
}

/* ---- 5. Show ------------------------------------------------------------------------------------ */

/* The display scans the camera buffer itself, nothing is copied. A buffer goes back to the
 * camera only after the display has switched to the next one.
 */
static void show(struct frame *f)
{
	static struct video_buffer *on_screen;
	const struct display_buffer_descriptor full = {
		.buf_size = SCREEN_W * SCREEN_H * 2, .width = SCREEN_W, .height = SCREEN_H,
		.pitch = SCREEN_W,
	};

	enter("display");
	stop_on_error("display", display_write(lcd, 0, 0, &full, f->img.screen->buffer));
	if (on_screen == NULL) {
		display_blanking_off(lcd); /* first image: switch the backlight on */
	} else {
		camera_release_screen(on_screen);
	}
	on_screen = f->img.screen;
}

/* ---- 6. Status ------------------------------------------------------------------------------------ */

static void print_status(const struct frame *f)
{
	static uint32_t since_ms, since_frame;
	uint32_t ms = f->time_ms - since_ms;

	if (ms >= STATUS_MS) {
		uint32_t fps10 = (f->number - since_frame) * 10000U / ms;

		LOG_INF("frame %u, %u.%u fps, NPU %u ms, %d plates in view", f->number, fps10 / 10U,
			fps10 % 10U, f->npu_ms, f->plates);
		since_ms = f->time_ms;
		since_frame = f->number;
	}
}
