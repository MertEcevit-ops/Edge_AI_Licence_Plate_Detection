/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Encrypted message to host_app/secure_alpr_receiver.py:
 *   header | AES-256-CBC(JSON), with HMAC-SHA256(ciphertext) in the header
 */
#ifndef PACKET_H
#define PACKET_H

#include <stddef.h>
#include <stdint.h>

#define PACKET_KEY_LEN    32
#define PACKET_HEADER_LEN 72
#define PACKET_IMAGE_W    96
#define PACKET_IMAGE_H    32
#define PACKET_JSON_MAX   5120 /* limit of the receiver */
#define PACKET_MAX        (PACKET_HEADER_LEN + PACKET_JSON_MAX + 16)

struct plate_event {
	uint32_t frame, time_ms;
	char text[12];
	float conf;
	int x, y, w, h; /* screen pixels */
	uint8_t image[PACKET_IMAGE_W * PACKET_IMAGE_H];
};

int packet_init(const char *key); /* exactly PACKET_KEY_LEN characters */
/* Returns the packet length, or a negative errno value. Not reentrant. */
int packet_build(const struct plate_event *e, uint8_t *out, size_t out_size);

#endif
