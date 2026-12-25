/* SPDX-License-Identifier: Apache-2.0 */
#include "packet.h"

#include <errno.h>
#include <psa/crypto.h>
#include <stdio.h>
#include <string.h>
#include <zephyr/sys/base64.h>
#include <zephyr/sys/byteorder.h>

#define MAGIC   0x52504C41 /* "ALPR" */
#define VERSION 1

static psa_key_id_t aes_key, mac_key;

static int import(const char *key, psa_key_type_t type, psa_algorithm_t alg, psa_key_usage_t use,
		  psa_key_id_t *id)
{
	psa_key_attributes_t a = PSA_KEY_ATTRIBUTES_INIT;

	psa_set_key_type(&a, type);
	psa_set_key_algorithm(&a, alg);
	psa_set_key_usage_flags(&a, use);
	return psa_import_key(&a, (const uint8_t *)key, PACKET_KEY_LEN, id) == PSA_SUCCESS ? 0 : -EIO;
}

int packet_init(const char *key)
{
	if (strlen(key) != PACKET_KEY_LEN) {
		return -EINVAL;
	}
	if (psa_crypto_init() != PSA_SUCCESS) {
		return -EIO;
	}
	int ret = import(key, PSA_KEY_TYPE_AES, PSA_ALG_CBC_PKCS7, PSA_KEY_USAGE_ENCRYPT, &aes_key);

	return ret != 0 ? ret
			: import(key, PSA_KEY_TYPE_HMAC, PSA_ALG_HMAC(PSA_ALG_SHA_256),
				 PSA_KEY_USAGE_SIGN_MESSAGE, &mac_key);
}

static int json(const struct plate_event *e, char *out, size_t size)
{
	static uint8_t pgm[16 + sizeof(e->image)];
	int head = snprintf((char *)pgm, 16, "P5 %d %d 255\n", PACKET_IMAGE_W, PACKET_IMAGE_H);
	int n = snprintf(out, size,
			 "{\"frame_id\":%u,\"timestamp_ms\":%u,\"plate\":\"%s\","
			 "\"edge_ocr_status\":\"ok\",\"ocr_confidence_milli\":%d,"
			 "\"bbox\":{\"x\":%d,\"y\":%d,\"w\":%d,\"h\":%d},"
			 "\"plate_image_format\":\"pgm\",\"plate_image_width\":%d,"
			 "\"plate_image_height\":%d,\"plate_image_b64\":\"",
			 e->frame, e->time_ms, e->text, (int)(e->conf * 1000.0f), e->x, e->y, e->w,
			 e->h, PACKET_IMAGE_W, PACKET_IMAGE_H);
	size_t used;

	if (n < 0 || (size_t)n >= size) {
		return -ENOMEM;
	}
	memcpy(pgm + head, e->image, sizeof(e->image));
	if (base64_encode((uint8_t *)out + n, size - n, &used, pgm, head + sizeof(e->image)) != 0 ||
	    n + used + 3 > size) {
		return -ENOMEM;
	}
	memcpy(out + n + used, "\"}", 3);
	return n + (int)used + 2;
}

int packet_build(const struct plate_event *e, uint8_t *out, size_t out_size)
{
	static char plain[PACKET_JSON_MAX];
	/* PSA writes the IV and the ciphertext together; the header stores the IV first. */
	static uint8_t cipher[16 + PACKET_JSON_MAX + 16];
	size_t clen, mlen;
	int plen = json(e, plain, sizeof(plain));

	if (plen < 0) {
		return plen;
	}
	if (psa_cipher_encrypt(aes_key, PSA_ALG_CBC_PKCS7, (uint8_t *)plain, plen, cipher,
			       sizeof(cipher), &clen) != PSA_SUCCESS) {
		return -EIO;
	}
	clen -= 16;
	if (PACKET_HEADER_LEN + clen > out_size) {
		return -ENOMEM;
	}
	sys_put_le32(MAGIC, out);
	sys_put_le16(VERSION, out + 4);
	sys_put_le16(PACKET_HEADER_LEN, out + 6);
	sys_put_le32(e->frame, out + 8);
	sys_put_le32(e->time_ms, out + 12);
	sys_put_le32(plen, out + 16);
	sys_put_le16(clen, out + 20);
	sys_put_le16(0, out + 22);
	memcpy(out + 24, cipher, 16);
	memcpy(out + PACKET_HEADER_LEN, cipher + 16, clen);
	if (psa_mac_compute(mac_key, PSA_ALG_HMAC(PSA_ALG_SHA_256), cipher + 16, clen, out + 40, 32,
			    &mlen) != PSA_SUCCESS) {
		return -EIO;
	}
	return PACKET_HEADER_LEN + (int)clen;
}
