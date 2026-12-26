/* SPDX-License-Identifier: Apache-2.0 */
#include <math.h>
#include <string.h>
#include <zephyr/ztest.h>

#include "detect.h"
#include "image.h"
#include "packet.h"
#include "plate_text.h"
#include "track.h"

/* ---- detect: hand-made network outputs with a known answer ---- */

static int8_t box[3][36 * 60 * 64], score[3][36 * 60];
static struct detect_level lv[3];

static void maps_clear(void)
{
	for (int i = 0, s = 8; i < 3; i++, s *= 2) {
		memset(box[i], -100, sizeof(box[i]));
		memset(score[i], -120, sizeof(score[i]));
		lv[i] = (struct detect_level){{box[i], 0.1f, -10}, {score[i], 0.1f, 20}, 480 / s, 288 / s, s};
	}
}

/* Cell (x,y) says: sides l,t,r,b cells away, logit = (q - 20) * 0.1 */
static void put(int i, int x, int y, const int side[4], int8_t q)
{
	int c = y * lv[i].w + x;

	score[i][c] = q;
	for (int k = 0; k < 4; k++) {
		box[i][c * 64 + k * 16 + side[k]] = 120;
	}
}

ZTEST(detect, test_one_box)
{
	struct plate_box b[4];

	maps_clear();
	put(1, 10, 5, (int[]){3, 1, 4, 2}, 50); /* stride 16 */
	zassert_equal(detect_decode(lv, 0.5f, 0.45f, b, 4), 1);
	zassert_within(b[0].x0, (10.5f - 3) * 16, 0.1f);
	zassert_within(b[0].y0, (5.5f - 1) * 16, 0.1f);
	zassert_within(b[0].x1, (10.5f + 4) * 16, 0.1f);
	zassert_within(b[0].y1, (5.5f + 2) * 16, 0.1f);
	zassert_within(b[0].score, 1 / (1 + expf(-3.0f)), 1e-4f);
}

ZTEST(detect, test_threshold)
{
	struct plate_box b[4];

	maps_clear();
	put(0, 1, 1, (int[]){1, 1, 1, 1}, 19); /* logit -0.1 -> just below 0.5 */
	zassert_equal(detect_decode(lv, 0.5f, 0.45f, b, 4), 0);
	put(0, 1, 1, (int[]){1, 1, 1, 1}, 21);
	zassert_equal(detect_decode(lv, 0.5f, 0.45f, b, 4), 1);
}

ZTEST(detect, test_overlap_keeps_best_and_sorts)
{
	struct plate_box b[4];

	maps_clear();
	put(0, 10, 10, (int[]){4, 1, 4, 1}, 40);
	put(0, 11, 10, (int[]){5, 1, 3, 1}, 60); /* same plate, better score */
	put(0, 40, 20, (int[]){4, 1, 4, 1}, 50); /* another plate */
	zassert_equal(detect_decode(lv, 0.5f, 0.45f, b, 4), 2);
	zassert_within(b[0].score, 1 / (1 + expf(-4.0f)), 1e-4f);
	zassert_true(b[0].score > b[1].score);
	zassert_within(b[1].x0, (40.5f - 4) * 8, 0.1f);
}

ZTEST(detect, test_full_list_keeps_best)
{
	struct plate_box b[2];

	maps_clear();
	for (int i = 0; i < 5; i++) {
		put(0, 5 + 10 * i, 5, (int[]){2, 1, 2, 1}, 30 + 5 * i);
	}
	zassert_equal(detect_decode(lv, 0.5f, 0.45f, b, 2), 2);
	zassert_within(b[0].x0, (45.5f - 2) * 8, 0.1f);
	zassert_within(b[1].x0, (35.5f - 2) * 8, 0.1f);
}

/* ---- text ---- */

static float read_steps(const char *steps, char *out)
{
	static const char set[] = "_0123456789ABCDEFGHIJKLMNOPRSTUVYZ";
	static int8_t q[40 * PLATE_CLASSES];
	struct qmap m = {q, 0.2f, 0};
	int n = strlen(steps);

	memset(q, -60, sizeof(q));
	for (int t = 0; t < n; t++) {
		q[t * PLATE_CLASSES + (strchr(set, steps[t]) - set)] = 60;
	}
	return plate_text_decode(&m, n, out);
}

ZTEST(text, test_decode)
{
	char s[PLATE_TEXT_MAX];

	zassert_true(read_steps("__33_44__AA_BB_C__11_22__3_", s) > 0.99f);
	zassert_str_equal(s, "34ABC123");
	read_steps("6_66_A_AA_7_7", s); /* a blank separates equal characters */
	zassert_str_equal(s, "66AA77");
	zassert_equal(read_steps("______", s), 0.0f);
	zassert_str_equal(s, "");
	read_steps("1_2_3_4_5_6_7_8_9_1_2_3_4_5", s); /* too long: cut, no overflow */
	zassert_equal(strlen(s), PLATE_TEXT_MAX - 1);
}

ZTEST(text, test_valid)
{
	const char *good[] = {"34ABC123", "06A1234", "81ZZ999", "35TNF99", "01V0365", "34TR3434", "06A12345"};
	const char *bad[] = {"", "34", "00ABC123", "82ABC123", "34ABCD12", "34123", "34ABC1234", "34AB12",
			     "A4ABC123", "34ABC12A", "06A123", "34abc123"};

	ARRAY_FOR_EACH(good, i) {
		zassert_true(plate_text_valid(good[i]), "%s", good[i]);
	}
	ARRAY_FOR_EACH(bad, i) {
		zassert_false(plate_text_valid(bad[i]), "%s", bad[i]);
	}
}

ZTEST(text, test_pretty)
{
	char s[PLATE_TEXT_MAX + 2];

	plate_text_pretty("34ABC123", s);
	zassert_str_equal(s, "34 ABC 123");
}

/* ---- tracking ---- */

static struct plate_box at(float x, float y)
{
	return (struct plate_box){x, y, x + 100, y + 20, 0.9f};
}

ZTEST(track, test_reported_once_after_votes)
{
	static struct tracker k;
	int reports = 0;

	for (int f = 0; f < 10; f++) {
		struct plate_box b = at(100 + 15 * f, 50);
		struct track *t = track_update(&k, &b, 100 * f);

		reports += track_vote(t, f == 1 ? "34ABC128" : "34ABC123", 0.9f);
		if (f < 3) {
			zassert_equal(reports, 0); /* 2 right + 1 wrong reading are not enough */
		}
	}
	zassert_equal(reports, 1);
	zassert_equal(k.next_id, 1);
	zassert_str_equal(track_text(&k.t[0], NULL), "34ABC123");
}

ZTEST(track, test_two_plates_and_return)
{
	static struct tracker k;
	struct plate_box a = at(100, 50), b = at(105, 60);
	struct track *ta = track_update(&k, &a, 100), *tb = track_update(&k, &b, 100);

	zassert_not_equal(ta, tb); /* close to each other, but in the same frame */
	zassert_equal(track_update(&k, &a, 200), ta);
	/* gone for longer than TRACK_LOST_MS: counts as a new visit */
	zassert_equal(track_update(&k, &a, 200 + TRACK_LOST_MS + 1)->id, 3);
}

ZTEST(track, test_same_plate_reported_once)
{
	static struct tracker k;
	char s[] = "34ABC100";

	zassert_true(track_is_new(&k, "34ABC123", 1000));
	zassert_false(track_is_new(&k, "34ABC123", 9000));
	zassert_false(track_is_new(&k, "34ABC123", 18000)); /* 9 s after the last sight */
	zassert_true(track_is_new(&k, "34ABC123", 18001 + TRACK_AGAIN_MS));
	for (int i = 0; i < TRACK_RECENT; i++) { /* fills the list, the oldest is dropped */
		s[7] = '0' + i;
		zassert_true(track_is_new(&k, s, 40000 + i));
	}
	zassert_true(track_is_new(&k, "34ABC123", 40100));
	zassert_false(track_is_new(&k, "34ABC107", 40100));
}

ZTEST(track, test_table_full)
{
	static struct tracker k;

	for (int i = 0; i < TRACK_MAX; i++) {
		struct plate_box b = at(0, 100 * i);

		zassert_not_null(track_update(&k, &b, 5));
	}
	struct plate_box b = at(700, 0);

	zassert_is_null(track_update(&k, &b, 5));
}

ZTEST(track, test_many_different_readings)
{
	struct track t = {0};
	char s[] = "34ABC100";

	for (int i = 0; i < 9; i++) {
		s[7] = '0' + i;
		zassert_false(track_vote(&t, s, 0.9f));
	}
}

/* ---- image ---- */

#define IW 64
#define IH 40
static uint16_t px[IW * IH + 2];

ZTEST(image, test_drawing_stays_inside)
{
	struct image im = {px + 1, IW, IH};

	px[0] = px[IW * IH + 1] = 0xBEEF;
	image_frame(&im, -20, -20, 200, 200, 3, 0xFFFF);
	image_frame(&im, 5, 5, 60, 38, 6, 0xFFFF);
	image_text(&im, -5, -9, "34 ABC 123\x01\xff", 0xFFFF);
	image_text(&im, 50, 30, "Wg", 0xFFFF);
	zassert_equal(px[0], 0xBEEF);
	zassert_equal(px[IW * IH + 1], 0xBEEF);
}

ZTEST(image, test_crop)
{
	struct image im = {px + 1, IW, IH};
	uint8_t g[16 * 4];

	for (int y = 0; y < IH; y++) {
		for (int x = 0; x < IW; x++) {
			im.px[y * IW + x] = x < 32 ? 0 : 0xFFFF;
		}
	}
	image_crop_grey(&im, 24, 10, 40, 14, g, 16, 4); /* 1:1 */
	zassert_equal(g[7], 0);
	zassert_equal(g[8], 255);
	image_crop_grey(&im, -30, -10, 100, 80, g, 16, 4); /* larger than the image */
	zassert_equal(g[0], 0);
	zassert_equal(g[15], 255);
}

/* ---- packet: tests/check_receiver.py decodes this with the real PC program ---- */

ZTEST(packet, test_build)
{
	static struct plate_event e = {.frame = 7, .time_ms = 1234, .text = "34ABC123", .conf = 0.97f,
				       .x = 10, .y = 20, .w = 200, .h = 44};
	static uint8_t out[PACKET_MAX];

	zassert_equal(packet_init("short"), -EINVAL);
	zassert_ok(packet_init("ALPR-ELE529-SECURE-AES256-KEY!01"));
	for (size_t i = 0; i < sizeof(e.image); i++) {
		e.image[i] = i;
	}
	int n = packet_build(&e, out, sizeof(out));

	zassert_true(n > PACKET_HEADER_LEN);
	zassert_equal(packet_build(&e, out, 100), -ENOMEM);
	n = packet_build(&e, out, sizeof(out));
	printk("PACKET ");
	for (int i = 0; i < n; i++) {
		printk("%02x", out[i]);
	}
	printk("\n");
}

ZTEST_SUITE(detect, NULL, NULL, NULL, NULL, NULL);
ZTEST_SUITE(text, NULL, NULL, NULL, NULL, NULL);
ZTEST_SUITE(track, NULL, NULL, NULL, NULL, NULL);
ZTEST_SUITE(image, NULL, NULL, NULL, NULL, NULL);
ZTEST_SUITE(packet, NULL, NULL, NULL, NULL, NULL);
