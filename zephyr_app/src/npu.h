/* SPDX-License-Identifier: Apache-2.0 */
#ifndef NPU_H
#define NPU_H

#include <stdint.h>
#include "detect.h"
#include "plate_text.h"

int npu_start(void);
/* rgb: NET_W x NET_H x 3, 32-byte aligned, already in memory (not in the CPU cache). */
int npu_find_plates(const uint8_t *rgb, struct plate_box *out, int max_out);
/* Input buffer of the reader, READ_W x READ_H grey pixels. Fill it, then call npu_read_plate(). */
uint8_t *npu_read_input(void);
int npu_read_plate(char text[PLATE_TEXT_MAX], float *conf);

#endif
