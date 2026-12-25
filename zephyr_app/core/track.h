/* SPDX-License-Identifier: Apache-2.0 */
/* Follows plates over frames; a plate is reported once, after several equal readings. */
#ifndef TRACK_H
#define TRACK_H

#include "detect.h"
#include "plate_text.h"

#define TRACK_MAX    8
#define TRACK_VOTES  3    /* equal readings needed before a plate is reported */
#define TRACK_TEXTS  4    /* different readings remembered per plate */
#define TRACK_RECENT 8     /* reported plates remembered, so one car is reported once */
#define TRACK_AGAIN_MS 10000 /* the same text is reported again only after this pause */
#define TRACK_LOST_MS 700 /* a plate not seen for this long is forgotten */

struct track {
	struct plate_box box;
	struct {
		char text[PLATE_TEXT_MAX];
		int votes;
		float conf;
	} read[TRACK_TEXTS];
	uint32_t id, seen_ms;
	bool used, reported;
};

struct tracker {
	struct track t[TRACK_MAX];
	uint32_t next_id;
	struct {
		char text[PLATE_TEXT_MAX];
		uint32_t seen_ms;
	} recent[TRACK_RECENT];
};

/* Links a detection to its track (or starts one). NULL when the table is full. */
struct track *track_update(struct tracker *k, const struct plate_box *box, uint32_t now_ms);

/* Adds one reading. True exactly once per track: when the plate is confirmed. */
bool track_vote(struct track *t, const char *text, float conf);

/* False when this text was already reported and has been in view during the last TRACK_AGAIN_MS. */
bool track_is_new(struct tracker *k, const char *text, uint32_t now_ms);

/* Most voted reading so far, "" when there is none. */
const char *track_text(const struct track *t, float *conf);

#endif
