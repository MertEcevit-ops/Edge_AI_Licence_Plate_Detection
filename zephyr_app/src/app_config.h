/* SPDX-License-Identifier: Apache-2.0 */
/* All tunable numbers of the application, in the order in which they are used. */
#ifndef APP_CONFIG_H
#define APP_CONFIG_H

#include <zephyr/devicetree.h>

/* Images */
#define SCREEN_W DT_PROP(DT_CHOSEN(zephyr_display), width)
#define SCREEN_H DT_PROP(DT_CHOSEN(zephyr_display), height)
#define NET_W 480 /* same 5:3 shape as the screen, so plates are not squeezed */
#define NET_H 288
#define CAMERA_TIMEOUT_MS 2000
#define CAMERA_PAIR_MS    12 /* the sensor gives a frame every 33 ms */

/* Finding plates */
#define PLATE_MIN_SCORE 0.45f
#define PLATE_MAX_IOU   0.45f
#define PLATE_MAX       6

/* Reading plates */
#define READ_W 160
#define READ_H 32
#define READ_STEPS 40
#define READ_MARGIN_X 0.03f    /* extra border around the box, as in training */
#define READ_MARGIN_Y 0.08f
#define READ_MIN_WIDTH 56      /* screen pixels; smaller plates cannot be read */
#define READ_MIN_CONF 0.80f
#define READ_PER_FRAME 3

/* Safety */
#define WATCHDOG_MS 8000
#define STUCK_MS    3000 /* the console names the step in which the loop is stuck */
#define STATUS_MS   5000 /* one status line on the console */

#endif
