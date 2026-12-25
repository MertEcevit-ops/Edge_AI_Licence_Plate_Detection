/* SPDX-License-Identifier: Apache-2.0 */
#ifndef CAMERA_H
#define CAMERA_H

#include <zephyr/drivers/video.h>

/* The camera interface produces two images of every sensor frame. */
struct camera_pair {
	struct video_buffer *screen; /* 800x480 RGB565, for the display and for reading plates */
	struct video_buffer *net;    /* 480x288 RGB888, network input, never touched by the CPU */
};

int camera_start(void);
/* Waits for two images of the same sensor frame. */
int camera_get(struct camera_pair *p);
void camera_release_screen(struct video_buffer *b);
void camera_release_net(struct video_buffer *b);

#endif
