/* SPDX-License-Identifier: Apache-2.0 */
#include "image.h"

#include <string.h>

#include "font.h"

static int clampi(int v, int lo, int hi)
{
	return v < lo ? lo : v > hi ? hi : v;
}

void image_fill(const struct image *im, int x0, int y0, int x1, int y1, uint16_t color)
{
	x0 = clampi(x0, 0, im->w);
	x1 = clampi(x1, 0, im->w);
	y0 = clampi(y0, 0, im->h);
	y1 = clampi(y1, 0, im->h);
	for (int y = y0; y < y1; y++) {
		for (int x = x0; x < x1; x++) {
			im->px[y * im->w + x] = color;
		}
	}
}

void image_frame(const struct image *im, int x0, int y0, int x1, int y1, int t, uint16_t color)
{
	image_fill(im, x0 - t, y0 - t, x1 + t, y0, color);
	image_fill(im, x0 - t, y1, x1 + t, y1 + t, color);
	image_fill(im, x0 - t, y0, x0, y1, color);
	image_fill(im, x1, y0, x1 + t, y1, color);
}

int image_text(const struct image *im, int x, int y, const char *s, uint16_t color)
{
	for (; *s != '\0'; s++, x += FONT_W) {
		int c = (*s >= 32 && *s < 127) ? *s : '?';
		const uint16_t *g = font_rows[c - 32];

		for (int r = 0; r < FONT_H; r++) {
			for (int b = 0; b < FONT_W; b++) {
				int px = x + b, py = y + r;

				if ((g[r] >> (FONT_W - 1 - b)) & 1 && px >= 0 && py >= 0 &&
				    px < im->w && py < im->h) {
					im->px[py * im->w + px] = color;
				}
			}
		}
	}
	return x;
}

int image_text_width(const char *s)
{
	return (int)strlen(s) * FONT_W;
}

int image_text_height(void)
{
	return FONT_H;
}

/* ITU-R BT.601 grey, 0..255 */
static float grey(const struct image *im, int x, int y)
{
	uint16_t p = im->px[clampi(y, 0, im->h - 1) * im->w + clampi(x, 0, im->w - 1)];
	int r = (p >> 11) & 31, g = (p >> 5) & 63, b = p & 31;

	return 0.299f * (float)(r * 255) / 31.0f + 0.587f * (float)(g * 255) / 63.0f +
	       0.114f * (float)(b * 255) / 31.0f;
}

void image_crop_grey(const struct image *im, float x0, float y0, float x1, float y1,
		     uint8_t *out, int out_w, int out_h)
{
	float sx = (x1 - x0) / (float)out_w, sy = (y1 - y0) / (float)out_h;

	for (int v = 0; v < out_h; v++) {
		float fy = y0 + ((float)v + 0.5f) * sy - 0.5f;
		int iy = (int)(fy + 4096.0f) - 4096; /* floor, also below zero */
		float ay = fy - (float)iy;

		for (int u = 0; u < out_w; u++) {
			float fx = x0 + ((float)u + 0.5f) * sx - 0.5f;
			int ix = (int)(fx + 4096.0f) - 4096;
			float ax = fx - (float)ix;
			float top = grey(im, ix, iy) * (1 - ax) + grey(im, ix + 1, iy) * ax;
			float bot = grey(im, ix, iy + 1) * (1 - ax) + grey(im, ix + 1, iy + 1) * ax;

			out[v * out_w + u] = (uint8_t)(top * (1 - ay) + bot * ay + 0.5f);
		}
	}
}
