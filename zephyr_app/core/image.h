/* SPDX-License-Identifier: Apache-2.0 */
/* Drawing on, and cropping from, an RGB565 screen image. */
#ifndef IMAGE_H
#define IMAGE_H

#include <stdint.h>

struct image {
	uint16_t *px;
	int w, h;
};

#define RGB565(r, g, b) ((uint16_t)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3)))

void image_frame(const struct image *im, int x0, int y0, int x1, int y1, int thick, uint16_t color);
void image_fill(const struct image *im, int x0, int y0, int x1, int y1, uint16_t color);
/* Returns the x position after the text. Characters outside ASCII 32..126 are drawn as '?'. */
int image_text(const struct image *im, int x, int y, const char *s, uint16_t color);
int image_text_width(const char *s);
int image_text_height(void);

/* Bilinear crop of a rectangle (float pixels) to an 8-bit grey image; outside pixels repeat the edge. */
void image_crop_grey(const struct image *im, float x0, float y0, float x1, float y1,
		     uint8_t *out, int out_w, int out_h);

#endif
