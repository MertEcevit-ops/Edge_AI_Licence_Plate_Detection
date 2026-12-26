/* SPDX-License-Identifier: Apache-2.0 */
#include "track.h"

#include <math.h>
#include <string.h>

/* Distance between centres in units of plate width: works for thin boxes where IoU drops to 0. */
static float distance(const struct plate_box *a, const struct plate_box *b)
{
	float dx = (a->x0 + a->x1 - b->x0 - b->x1) * 0.5f;
	float dy = (a->y0 + a->y1 - b->y0 - b->y1) * 0.5f;
	float w = fmaxf(a->x1 - a->x0, b->x1 - b->x0);

	return sqrtf(dx * dx + dy * dy) / fmaxf(w, 1.0f);
}

struct track *track_update(struct tracker *k, const struct plate_box *box, uint32_t now_ms)
{
	struct track *best = NULL, *slot = NULL;
	float best_d = 0.6f;

	for (int i = 0; i < TRACK_MAX; i++) {
		struct track *t = &k->t[i];

		if (t->used && now_ms - t->seen_ms > TRACK_LOST_MS) {
			t->used = false;
		}
		if (!t->used) {
			slot = slot ? slot : t;
			continue;
		}
		/* A track already matched in this frame belongs to another plate. */
		float d = distance(&t->box, box);

		if (t->seen_ms != now_ms && d < best_d) {
			best_d = d;
			best = t;
		}
	}
	if (best == NULL) {
		if (slot == NULL) {
			return NULL;
		}
		best = slot;
		memset(best, 0, sizeof(*best));
		best->used = true;
		best->id = ++k->next_id;
	}
	best->box = *box;
	best->seen_ms = now_ms;
	return best;
}

bool track_vote(struct track *t, const char *text, float conf)
{
	int at = 0;

	for (int i = 0; i < TRACK_TEXTS; i++) {
		if (strcmp(t->read[i].text, text) == 0) {
			at = i;
			break;
		}
		if (t->read[i].votes < t->read[at].votes) {
			at = i; /* least voted reading is replaced when the text is new */
		}
	}
	if (strcmp(t->read[at].text, text) != 0) {
		strncpy(t->read[at].text, text, PLATE_TEXT_MAX - 1);
		t->read[at].text[PLATE_TEXT_MAX - 1] = '\0';
		t->read[at].votes = 0;
		t->read[at].conf = 0.0f;
	}
	t->read[at].votes++;
	t->read[at].conf = fmaxf(t->read[at].conf, conf);

	if (!t->reported && t->read[at].votes >= TRACK_VOTES) {
		t->reported = true;
		return true;
	}
	return false;
}

bool track_is_new(struct tracker *k, const char *text, uint32_t now_ms)
{
	int at = 0;

	for (int i = 0; i < TRACK_RECENT; i++) {
		if (strcmp(k->recent[i].text, text) == 0) {
			bool again = now_ms - k->recent[i].seen_ms > TRACK_AGAIN_MS;

			k->recent[i].seen_ms = now_ms;
			return again;
		}
		if (k->recent[i].text[0] == '\0' ||
		    (k->recent[at].text[0] != '\0' &&
		     now_ms - k->recent[i].seen_ms > now_ms - k->recent[at].seen_ms)) {
			at = i; /* an empty place, or else the oldest entry */
		}
	}
	strncpy(k->recent[at].text, text, PLATE_TEXT_MAX - 1);
	k->recent[at].text[PLATE_TEXT_MAX - 1] = '\0';
	k->recent[at].seen_ms = now_ms;
	return true;
}

const char *track_text(const struct track *t, float *conf)
{
	int at = 0;

	for (int i = 1; i < TRACK_TEXTS; i++) {
		at = t->read[i].votes > t->read[at].votes ? i : at;
	}
	if (conf != NULL) {
		*conf = t->read[at].conf;
	}
	return t->read[at].text;
}
