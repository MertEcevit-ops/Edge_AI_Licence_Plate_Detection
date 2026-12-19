/* SPDX-License-Identifier: Apache-2.0 */
#include "detect.h"

#include <math.h>
#include <stdbool.h>

static float iou(const struct plate_box *a, const struct plate_box *b)
{
	float w = fminf(a->x1, b->x1) - fmaxf(a->x0, b->x0);
	float h = fminf(a->y1, b->y1) - fmaxf(a->y0, b->y0);

	if (w <= 0.0f || h <= 0.0f) {
		return 0.0f;
	}
	float inter = w * h;
	float area = (a->x1 - a->x0) * (a->y1 - a->y0) + (b->x1 - b->x0) * (b->y1 - b->y0);

	return inter / (area - inter);
}

/* Expected value of one 16-bin distribution, in cells. The zero point cancels in the softmax. */
static float side(const int8_t *q, float scale)
{
	int top = q[0];
	float sum = 0.0f, mean = 0.0f;

	for (int i = 1; i < DETECT_BINS; i++) {
		top = q[i] > top ? q[i] : top;
	}
	for (int i = 0; i < DETECT_BINS; i++) {
		float p = expf((float)(q[i] - top) * scale);

		sum += p;
		mean += p * (float)i;
	}
	return mean / sum;
}

/*
 * Greedy non-maximum suppression done while inserting: out[] stays sorted and
 * free of overlaps, so no buffer for thousands of raw candidates is needed.
 */
static int insert(struct plate_box *out, int n, int max_out, const struct plate_box *b, float max_iou)
{
	int keep = 0;

	for (int i = 0; i < n; i++) {
		if (out[i].score >= b->score && iou(&out[i], b) > max_iou) {
			return n;
		}
	}
	for (int i = 0; i < n; i++) {
		if (out[i].score >= b->score || iou(&out[i], b) <= max_iou) {
			out[keep++] = out[i];
		}
	}
	n = keep;
	if (n == max_out) {
		if (out[n - 1].score >= b->score) {
			return n;
		}
		n--;
	}
	int at = n;

	while (at > 0 && out[at - 1].score < b->score) {
		out[at] = out[at - 1];
		at--;
	}
	out[at] = *b;
	return n + 1;
}

int detect_decode(const struct detect_level lv[DETECT_SCALES], float min_score, float max_iou,
		  struct plate_box *out, int max_out)
{
	const float min_logit = logf(min_score / (1.0f - min_score));
	int n = 0;

	for (int s = 0; s < DETECT_SCALES; s++) {
		const struct detect_level *l = &lv[s];
		/* Compare in the integer domain: almost every cell is rejected here. */
		const float limit = min_logit / l->score.scale + (float)l->score.zero;

		for (int y = 0; y < l->h; y++) {
			for (int x = 0; x < l->w; x++) {
				int cell = y * l->w + x;
				int q = l->score.q[cell];

				if ((float)q < limit) {
					continue;
				}
				const int8_t *d = &l->box.q[cell * 4 * DETECT_BINS];
				float cx = (float)x + 0.5f, cy = (float)y + 0.5f;
				float st = (float)l->stride;
				float logit = (float)(q - l->score.zero) * l->score.scale;
				struct plate_box b = {
					.x0 = (cx - side(d, l->box.scale)) * st,
					.y0 = (cy - side(d + DETECT_BINS, l->box.scale)) * st,
					.x1 = (cx + side(d + 2 * DETECT_BINS, l->box.scale)) * st,
					.y1 = (cy + side(d + 3 * DETECT_BINS, l->box.scale)) * st,
					.score = 1.0f / (1.0f + expf(-logit)),
				};

				n = insert(out, n, max_out, &b, max_iou);
			}
		}
	}
	return n;
}
