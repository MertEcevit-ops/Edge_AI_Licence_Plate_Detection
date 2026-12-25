/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Camera: IMX335 -> CSI -> DCMIPP. The DCMIPP hardware crops the sensor image to the
 * 5:3 shape of the screen and scales it twice, so the CPU does no image conversion.
 */
#include "camera.h"

#include <errno.h>
#include <stdlib.h>
#include <zephyr/cache.h>
#include <zephyr/device.h>
#include <zephyr/logging/log.h>

#include "app_config.h"

LOG_MODULE_REGISTER(camera, LOG_LEVEL_INF);

#define BUFFERS 3 /* one filled by the camera, one waiting, one in use */

static const struct device *const screen_dev = DEVICE_DT_GET(DT_CHOSEN(zephyr_camera));
static const struct device *const net_dev = DEVICE_DT_GET(DT_CHOSEN(zephyr_camera_aux));

static int pipe_setup(const struct device *dev, uint32_t sensor_w, uint32_t sensor_h,
		      uint32_t w, uint32_t h, uint32_t format, int buffers)
{
	/* Largest centred w:h rectangle of the sensor */
	uint32_t cw = MIN(sensor_w, sensor_h * w / h) & ~1U;
	uint32_t ch = MIN(sensor_h, sensor_w * h / w) & ~1U;
	struct video_selection sel = {
		.type = VIDEO_BUF_TYPE_OUTPUT,
		.target = VIDEO_SEL_TGT_CROP,
		.rect = {.left = ((sensor_w - cw) / 2) & ~1U, .top = ((sensor_h - ch) / 2) & ~1U,
			 .width = cw, .height = ch},
	};
	struct video_format fmt = {
		.type = VIDEO_BUF_TYPE_OUTPUT, .pixelformat = format, .width = w, .height = h,
	};
	int ret = video_set_selection(dev, &sel);

	if (ret == 0) {
		sel.target = VIDEO_SEL_TGT_COMPOSE;
		sel.rect = (struct video_rect){.width = w, .height = h};
		ret = video_set_selection(dev, &sel);
	}
	if (ret == 0) {
		ret = video_set_format(dev, &fmt);
	}
	if (ret != 0) {
		LOG_ERR("%s: format refused (%d)", dev->name, ret);
		return ret;
	}
	for (int i = 0; i < buffers; i++) {
		struct video_buffer *b = video_buffer_aligned_alloc(fmt.size, 32, K_NO_WAIT);

		if (b == NULL) {
			LOG_ERR("%s: no memory for %u bytes", dev->name, fmt.size);
			return -ENOMEM;
		}
		b->type = VIDEO_BUF_TYPE_OUTPUT;
		sys_cache_data_invd_range(b->buffer, b->size);
		ret = video_enqueue(dev, b);
		if (ret != 0) {
			return ret;
		}
	}
	return 0;
}

int camera_start(void)
{
	struct video_format sensor = {.type = VIDEO_BUF_TYPE_OUTPUT};
	int ret;

	if (!device_is_ready(screen_dev) || !device_is_ready(net_dev)) {
		LOG_ERR("camera not ready: is the MB1854 module plugged in?");
		return -ENODEV;
	}
	ret = video_get_format(screen_dev, &sensor);
	if (ret != 0) {
		return ret;
	}
	LOG_INF("sensor %ux%u", sensor.width, sensor.height);
	/* One more screen buffer: the LCD keeps showing the last one. */
	ret = pipe_setup(screen_dev, sensor.width, sensor.height, SCREEN_W, SCREEN_H,
			 VIDEO_PIX_FMT_RGB565, BUFFERS + 1);
	if (ret == 0) {
		ret = pipe_setup(net_dev, sensor.width, sensor.height, NET_W, NET_H,
				 VIDEO_PIX_FMT_RGB24, BUFFERS);
	}
	if (ret == 0) {
		ret = video_stream_start(screen_dev, VIDEO_BUF_TYPE_OUTPUT);
	}
	if (ret == 0) {
		ret = video_stream_start(net_dev, VIDEO_BUF_TYPE_OUTPUT);
	}
	return ret;
}

/* Newest finished image of a pipe; older ones go straight back to the camera. */
static int newest(const struct device *dev, struct video_buffer **b)
{
	struct video_buffer *next;
	int ret = video_dequeue(dev, b, K_MSEC(CAMERA_TIMEOUT_MS));

	while (ret == 0 && video_dequeue(dev, &next, K_NO_WAIT) == 0) {
		video_enqueue(dev, *b);
		*b = next;
	}
	return ret;
}

int camera_get(struct camera_pair *p)
{
	int ret = newest(screen_dev, &p->screen);

	if (ret != 0) {
		return ret;
	}
	ret = newest(net_dev, &p->net);
	if (ret != 0) {
		video_enqueue(screen_dev, p->screen);
		return ret;
	}
	/* Both images of one sensor frame finish within a few ms; otherwise replace the older. */
	for (int tries = 0; tries < 4; tries++) {
		int32_t dt = (int32_t)(p->screen->timestamp - p->net->timestamp);

		if (abs(dt) <= CAMERA_PAIR_MS) {
			break;
		}
		const struct device *dev = dt < 0 ? screen_dev : net_dev;
		struct video_buffer **old = dt < 0 ? &p->screen : &p->net;

		video_enqueue(dev, *old);
		ret = video_dequeue(dev, old, K_MSEC(CAMERA_TIMEOUT_MS));
		if (ret != 0) {
			/* *old was given back; return the other one too */
			video_enqueue(dt < 0 ? net_dev : screen_dev, dt < 0 ? p->net : p->screen);
			return ret;
		}
	}
	/* The camera wrote to memory behind the CPU's back: forget cached old pixels. */
	sys_cache_data_invd_range(p->screen->buffer, p->screen->size);
	return 0;
}

void camera_release_screen(struct video_buffer *b)
{
	/* No dirty line may be left that could later overwrite a new camera image. */
	sys_cache_data_invd_range(b->buffer, b->size);
	video_enqueue(screen_dev, b);
}

void camera_release_net(struct video_buffer *b)
{
	video_enqueue(net_dev, b);
}
