/* SPDX-License-Identifier: Apache-2.0 */
#include "plate_text.h"

#include <math.h>
#include <string.h>

/* Index 0 is the "blank" of CTC decoding: no character at this step. */
static const char charset[PLATE_CLASSES + 1] = "_0123456789ABCDEFGHIJKLMNOPRSTUVYZ";

static bool digit(char c)
{
	return c >= '0' && c <= '9';
}

static bool letter(char c)
{
	return c >= 'A' && c <= 'Z';
}

float plate_text_decode(const struct qmap *map, int steps, char out[PLATE_TEXT_MAX])
{
	int last = 0, n = 0;
	float conf = 0.0f, best = 0.0f;

	for (int t = 0; t < steps; t++) {
		const int8_t *q = &map->q[t * PLATE_CLASSES];
		int top = 0;
		float sum = 0.0f;

		for (int c = 1; c < PLATE_CLASSES; c++) {
			top = q[c] > q[top] ? c : top;
		}
		for (int c = 0; c < PLATE_CLASSES; c++) {
			sum += expf((float)(q[c] - q[top]) * map->scale);
		}
		float p = 1.0f / sum;

		if (top != 0 && top != last) {
			if (n == PLATE_TEXT_MAX - 1) {
				break;
			}
			conf += best; /* the previous character is complete */
			best = 0.0f;
			out[n++] = charset[top];
		}
		if (top != 0) {
			best = fmaxf(best, p);
		}
		last = top;
	}
	out[n] = '\0';
	return n > 0 ? (conf + best) / (float)n : 0.0f;
}

bool plate_text_valid(const char *t)
{
	size_t len = strlen(t);
	size_t letters = 0, digits = 0, i = 2;

	if (len < 6 || !digit(t[0]) || !digit(t[1])) {
		return false;
	}
	int city = (t[0] - '0') * 10 + (t[1] - '0');

	while (letter(t[i])) {
		letters++;
		i++;
	}
	while (digit(t[i])) {
		digits++;
		i++;
	}
	if (city < 1 || city > 81 || i != len) {
		return false;
	}
	switch (letters) {
	case 1:
		return digits == 4 || digits == 5;
	case 2:
		return digits == 3 || digits == 4;
	case 3:
		return digits == 2 || digits == 3;
	default:
		return false;
	}
}

void plate_text_pretty(const char *t, char *out)
{
	for (size_t i = 0; t[i] != '\0'; i++) {
		if (i > 0 && digit(t[i]) != digit(t[i - 1])) {
			*out++ = ' ';
		}
		*out++ = t[i];
	}
	*out = '\0';
}
