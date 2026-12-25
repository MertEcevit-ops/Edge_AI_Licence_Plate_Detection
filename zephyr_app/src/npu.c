/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Runs the two int8 networks on the Neural-ART NPU.
 *   plaka: finds plates   480x288x3 -> 6 maps
 *   oku:   reads a plate  160x32x1  -> 40 steps x 34 characters
 * They share the NPU memory, so they run one after the other from one thread and the
 * results of one must be used before the other starts.
 */
#include "npu.h"

#include <errno.h>
#include <math.h>
#include <zephyr/cache.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "app_config.h"
#include "ll_aton_rt_user_api.h"
#include "npu_cache.h"
#include "stai.h"
#include "stai_oku.h"
#include "stai_plaka.h"

LOG_MODULE_REGISTER(npu, LOG_LEVEL_INF);

BUILD_ASSERT(STAI_PLAKA_IN_1_WIDTH == NET_W && STAI_PLAKA_IN_1_HEIGHT == NET_H);
BUILD_ASSERT(STAI_PLAKA_IN_1_FORMAT == STAI_FORMAT_U8 && STAI_OKU_IN_1_FORMAT == STAI_FORMAT_U8);
BUILD_ASSERT(STAI_PLAKA_OUT_NUM == 2 * DETECT_SCALES && STAI_OKU_OUT_NUM == 1);
BUILD_ASSERT(STAI_OKU_IN_1_SIZE_BYTES == READ_W * READ_H);
BUILD_ASSERT(STAI_OKU_OUT_1_SIZE_BYTES == READ_STEPS * PLATE_CLASSES);

static uint8_t plaka_ctx[STAI_PLAKA_CONTEXT_SIZE] __aligned(32);
static uint8_t oku_ctx[STAI_OKU_CONTEXT_SIZE] __aligned(32);
static uint8_t read_input[READ_W * READ_H] __aligned(32);

static struct detect_level levels[DETECT_SCALES];
static struct qmap read_map;
static stai_ptr plaka_out[STAI_PLAKA_OUT_NUM], oku_out[STAI_OKU_OUT_NUM];
static const stai_size plaka_size[STAI_PLAKA_OUT_NUM] = STAI_PLAKA_OUT_SIZES_BYTES;

#define QMAP(net, n, ptr) \
	{.q = (const int8_t *)(ptr), \
	 .scale = ((const float[])STAI_##net##_OUT_##n##_SCALES)[0], \
	 .zero = ((const int[])STAI_##net##_OUT_##n##_OFFSETS)[0]}

/* The generated code gives every network its own functions; the steps are the same. */
#define RUN(net) ({ \
	stai_return_code rc_; \
	do { \
		rc_ = stai_##net##_run(net##_ctx, STAI_MODE_ASYNC); \
		if (rc_ == STAI_RUNNING_WFE) { \
			LL_ATON_OSAL_WFE(); /* sleeps on a semaphore, other threads run */ \
		} \
	} while (rc_ == STAI_RUNNING_WFE || rc_ == STAI_RUNNING_NO_WFE); \
	stai_ext_##net##_new_inference(net##_ctx); \
	rc_ == STAI_SUCCESS || rc_ == STAI_DONE ? 0 : -EIO; })

/* The camera and the cropper deliver raw pixels: a network must take pixel/255. */
#define RAW_PIXELS(net) \
	(fabsf(((const float[])STAI_##net##_IN_1_SCALES)[0] * 255.0f - 1.0f) < 1e-3f && \
	 ((const int[])STAI_##net##_IN_1_OFFSETS)[0] == 0)

int npu_start(void)
{
	stai_size n;

	if (!RAW_PIXELS(PLAKA) || !RAW_PIXELS(OKU)) {
		LOG_ERR("wrong input scale: quantize again with training/quantize_*.py");
		return -EINVAL;
	}

	npu_cache_enable();
	if (stai_runtime_init() != STAI_SUCCESS || stai_plaka_init(plaka_ctx) != STAI_SUCCESS ||
	    stai_oku_init(oku_ctx) != STAI_SUCCESS) {
		LOG_ERR("NPU start failed: are the weights in the flash? (west flash-weights)");
		return -EIO;
	}
	if (stai_plaka_get_outputs(plaka_ctx, plaka_out, &n) != STAI_SUCCESS ||
	    stai_oku_get_outputs(oku_ctx, oku_out, &n) != STAI_SUCCESS) {
		return -EIO;
	}
	const struct detect_level lv[DETECT_SCALES] = {
		{QMAP(PLAKA, 1, plaka_out[0]), QMAP(PLAKA, 2, plaka_out[1]), NET_W / 8, NET_H / 8, 8},
		{QMAP(PLAKA, 3, plaka_out[2]), QMAP(PLAKA, 4, plaka_out[3]), NET_W / 16, NET_H / 16, 16},
		{QMAP(PLAKA, 5, plaka_out[4]), QMAP(PLAKA, 6, plaka_out[5]), NET_W / 32, NET_H / 32, 32},
	};

	for (int i = 0; i < DETECT_SCALES; i++) {
		levels[i] = lv[i];
		/* Same order as in training/kuantala.py: box, score, box, score, ... */
		if (plaka_size[2 * i] != (stai_size)(lv[i].w * lv[i].h * 4 * DETECT_BINS) ||
		    plaka_size[2 * i + 1] != (stai_size)(lv[i].w * lv[i].h)) {
			LOG_ERR("unexpected order of the network outputs");
			return -EINVAL;
		}
	}
	read_map = (struct qmap)QMAP(OKU, 1, oku_out[0]);
	return 0;
}

int npu_find_plates(const uint8_t *rgb, struct plate_box *out, int max_out)
{
	stai_ptr in[] = {(stai_ptr)rgb};

	if (stai_plaka_set_inputs(plaka_ctx, in, 1) != STAI_SUCCESS || RUN(plaka) != 0) {
		return -EIO;
	}
	for (int i = 0; i < STAI_PLAKA_OUT_NUM; i++) {
		sys_cache_data_flush_and_invd_range(plaka_out[i], plaka_size[i]);
	}
	return detect_decode(levels, PLATE_MIN_SCORE, PLATE_MAX_IOU, out, max_out);
}

uint8_t *npu_read_input(void)
{
	return read_input;
}

int npu_read_plate(char text[PLATE_TEXT_MAX], float *conf)
{
	stai_ptr in[] = {(stai_ptr)read_input};

	sys_cache_data_flush_range(read_input, sizeof(read_input));
	if (stai_oku_set_inputs(oku_ctx, in, 1) != STAI_SUCCESS || RUN(oku) != 0) {
		return -EIO;
	}
	sys_cache_data_flush_and_invd_range(oku_out[0], STAI_OKU_OUT_1_SIZE_BYTES);
	*conf = plate_text_decode(&read_map, READ_STEPS, text);
	return 0;
}
