/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Licence plate reader for the STM32N6570-DK.
 *
 *   camera -> find plates (NPU) -> cut each plate -> read it (NPU) -> vote over frames
 *          -> draw on the screen -> report once (console + encrypted packet to the PC)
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

#define GREEN  RGB565(0, 230, 60)
#define YELLOW RGB565(255, 210, 0)
#define BLACK  RGB565(0, 0, 0)
#define WHITE  RGB565(255, 255, 255)

static const struct device *const lcd = DEVICE_DT_GET(DT_CHOSEN(zephyr_display));
static const struct device *const wdt = DEVICE_DT_GET(DT_ALIAS(watchdog0));
static const struct gpio_dt_spec led_ok = GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios);
static const struct gpio_dt_spec led_error = GPIO_DT_SPEC_GET(DT_ALIAS(led1), gpios);
static struct tracker tracker;

/* ---- 1. start ---------------------------------------------------------------------- */

static int watchdog_start(void)
{
	const struct wdt_timeout_cfg cfg = {
		.window = {.max = WATCHDOG_MS}, .flags = WDT_FLAG_RESET_SOC,
	};
	int ch = wdt_install_timeout(wdt, &cfg);

	return ch < 0 ? ch : wdt_setup(wdt, WDT_OPT_PAUSE_HALTED_BY_DBG);
}

static void stop(const char *what, int err)
{
	LOG_ERR("%s failed (%d)", what, err);
	gpio_pin_set_dt(&led_error, 1);
	k_sleep(K_FOREVER);
}

/* ---- 2. read one plate -------------------------------------------------------------- */

static struct plate_box to_screen(const struct plate_box *b)
{
	const float s = (float)SCREEN_W / NET_W;

	return (struct plate_box){b->x0 * s, b->y0 * s, b->x1 * s, b->y1 * s, b->score};
}

static void report(const struct track *t, const struct image *im, const struct plate_box *b,
		   uint32_t frame)
{
	static struct plate_event e;
	const char *text = track_text(t, &e.conf);
	char pretty[PLATE_TEXT_MAX + 2];

	plate_text_pretty(text, pretty);
	printk("PLATE %s  confidence %d%%  frame %u\n", pretty, (int)(e.conf * 100.0f), frame);
	e.frame = frame;
	e.time_ms = k_uptime_get_32();
	snprintf(e.text, sizeof(e.text), "%s", text);
	e.x = (int)b->x0;
	e.y = (int)b->y0;
	e.w = (int)(b->x1 - b->x0);
	e.h = (int)(b->y1 - b->y0);
	image_crop_grey(im, b->x0, b->y0, b->x1, b->y1, e.image, PACKET_IMAGE_W, PACKET_IMAGE_H);
	link_send(&e);
}

static void read_plate(struct track *t, const struct image *im, const struct plate_box *b,
		       uint32_t frame)
{
	float mx = (b->x1 - b->x0) * READ_MARGIN_X, my = (b->y1 - b->y0) * READ_MARGIN_Y;
	char text[PLATE_TEXT_MAX];
	float conf;

	image_crop_grey(im, b->x0 - mx, b->y0 - my, b->x1 + mx, b->y1 + my, npu_read_input(),
			READ_W, READ_H);
	if (npu_read_plate(text, &conf) == 0 && conf >= READ_MIN_CONF && plate_text_valid(text) &&
	    track_vote(t, text, conf)) {
		report(t, im, b, frame);
	}
}

/* ---- 3. draw ------------------------------------------------------------------------- */

static void label(const struct image *im, int x, int y, const char *s, uint16_t color)
{
	image_fill(im, x, y, x + image_text_width(s) + 8, y + image_text_height() + 2, BLACK);
	image_text(im, x + 4, y + 1, s, color);
}

static void draw_plate(const struct image *im, const struct plate_box *b, const struct track *t)
{
	const char *text = t != NULL ? track_text(t, NULL) : "";
	uint16_t color = t != NULL && t->reported ? GREEN : YELLOW;
	int y = (int)b->y0 - image_text_height() - 8;

	image_frame(im, (int)b->x0, (int)b->y0, (int)b->x1, (int)b->y1, 3, color);
	if (text[0] != '\0') {
		char pretty[PLATE_TEXT_MAX + 2];

		plate_text_pretty(text, pretty);
		label(im, (int)b->x0, y < 0 ? (int)b->y1 + 6 : y, pretty, color);
	}
}

/* ---- 4. main loop --------------------------------------------------------------------- */

int main(void)
{
	const struct display_buffer_descriptor full = {
		.buf_size = SCREEN_W * SCREEN_H * 2, .width = SCREEN_W, .height = SCREEN_H,
		.pitch = SCREEN_W,
	};
	struct video_buffer *shown = NULL;
	uint32_t frame = 0, last = 0;
	int ret;

	gpio_pin_configure_dt(&led_ok, GPIO_OUTPUT_INACTIVE);
	gpio_pin_configure_dt(&led_error, GPIO_OUTPUT_INACTIVE);

	ret = display_set_pixel_format(lcd, PIXEL_FORMAT_RGB_565);
	if (ret != 0) {
		stop("display", ret);
	}
	ret = npu_start();
	if (ret != 0) {
		stop("NPU", ret);
	}
	ret = camera_start();
	if (ret != 0) {
		stop("camera", ret);
	}
	ret = watchdog_start();
	if (ret != 0) {
		stop("watchdog", ret);
	}
	LOG_INF("running");

	while (true) {
		struct plate_box found[PLATE_MAX];
		struct camera_pair img;
		char line[48];
		int reads = 0;

		ret = camera_get(&img);
		if (ret != 0) {
			LOG_WRN("no camera image (%d)", ret);
			gpio_pin_set_dt(&led_error, 1);
			continue; /* the watchdog restarts the board if this goes on */
		}
		gpio_pin_set_dt(&led_error, 0);

		uint32_t now = k_uptime_get_32();
		int n = npu_find_plates(img.net->buffer, found, PLATE_MAX);
		uint32_t npu_ms = k_uptime_get_32() - now;

		camera_release_net(img.net);
		if (n < 0) {
			stop("inference", n);
		}

		const struct image im = {(uint16_t *)img.screen->buffer, SCREEN_W, SCREEN_H};
		struct track *track[PLATE_MAX];

		/* Read all plates before drawing: the drawing would cover neighbours. */
		for (int i = 0; i < n; i++) {
			found[i] = to_screen(&found[i]);
			track[i] = track_update(&tracker, &found[i], now);
			if (track[i] != NULL && !track[i]->reported && reads < READ_PER_FRAME &&
			    found[i].x1 - found[i].x0 >= READ_MIN_WIDTH) {
				reads++;
				read_plate(track[i], &im, &found[i], frame);
			}
		}
		for (int i = 0; i < n; i++) {
			draw_plate(&im, &found[i], track[i]);
		}
		snprintf(line, sizeof(line), "%u fps  NPU %u ms", 1000U / MAX(now - last, 1U), npu_ms);
		label(&im, 4, 4, line, WHITE);
		last = now;

		/* The LCD shows the camera buffer itself; the previous one is free after the swap. */
		ret = display_write(lcd, 0, 0, &full, img.screen->buffer);
		if (ret != 0) {
			stop("display", ret);
		}
		if (shown == NULL) {
			display_blanking_off(lcd);
		} else {
			camera_release_screen(shown);
		}
		shown = img.screen;

		gpio_pin_set_dt(&led_ok, n > 0);
		wdt_feed(wdt, 0);
		frame++;
	}
}
