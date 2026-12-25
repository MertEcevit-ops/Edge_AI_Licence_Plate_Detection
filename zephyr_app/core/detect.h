/* SPDX-License-Identifier: Apache-2.0 */
/* Turns the six raw int8 maps of the plate detector into boxes. No Zephyr or ST code here. */
#ifndef DETECT_H
#define DETECT_H

#include <stdint.h>

#define DETECT_SCALES 3   /* strides 8, 16, 32 */
#define DETECT_BINS   16  /* each box side is a 16-bin distribution, YOLOv8 style */

/* One output tensor: value = (q - zero) * scale */
struct qmap {
	const int8_t *q;
	float scale;
	int zero;
};

/* Maps are stored row by row, channels last. */
struct detect_level {
	struct qmap box;   /* h x w x 64: left, top, right, bottom */
	struct qmap score; /* h x w x 1: logit */
	int w, h, stride;
};

/* Pixel coordinates in the network input image. */
struct plate_box {
	float x0, y0, x1, y1;
	float score;
};

/* Returns the number of boxes written to out, best score first. */
int detect_decode(const struct detect_level lv[DETECT_SCALES], float min_score, float max_iou,
		  struct plate_box *out, int max_out);

#endif
