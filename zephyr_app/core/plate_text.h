/* SPDX-License-Identifier: Apache-2.0 */
/* Reads the character network's output and checks it against the Turkish plate format. */
#ifndef PLATE_TEXT_H
#define PLATE_TEXT_H

#include <stdbool.h>
#include "detect.h"

#define PLATE_TEXT_MAX 12
#define PLATE_CLASSES  34 /* blank, 0-9, then the 23 plate letters (no Q W X, no Turkish letters) */

/* map: steps x PLATE_CLASSES logits. Returns the mean confidence (0..1) of the characters. */
float plate_text_decode(const struct qmap *map, int steps, char out[PLATE_TEXT_MAX]);

/* 01-81, 1-3 letters, 2-5 digits, in the length combinations that are really issued. */
bool plate_text_valid(const char *text);

/* "34ABC123" -> "34 ABC 123" (out needs PLATE_TEXT_MAX + 2 bytes). */
void plate_text_pretty(const char *text, char *out);

#endif
