/* SPDX-License-Identifier: Apache-2.0 */
/* Sends confirmed plates, encrypted, over Ethernet. Runs in its own thread: a slow network
 * or an absent PC never delays the camera.
 */
#include "link.h"

#include <errno.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/net/net_if.h>
#include <zephyr/net/dhcpv4.h>
#include <zephyr/net/socket.h>

LOG_MODULE_REGISTER(link, LOG_LEVEL_INF);

#define TRIES 5

K_MSGQ_DEFINE(events, sizeof(struct plate_event), 4, 4);

void link_send(const struct plate_event *e)
{
	if (k_msgq_put(&events, e, K_NO_WAIT) != 0) {
		LOG_WRN("PC too slow or absent: %s not sent", e->text);
	}
}

static int send_packet(const uint8_t *data, int len)
{
	struct sockaddr_in to = {.sin_family = AF_INET, .sin_port = htons(CONFIG_PLATE_LINK_PORT)};
	struct timeval limit = {.tv_sec = 3};
	int ret = 0;

	if (zsock_inet_pton(AF_INET, CONFIG_PLATE_LINK_HOST, &to.sin_addr) != 1) {
		return -EINVAL;
	}
	int s = zsock_socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);

	if (s < 0) {
		return -errno;
	}
	zsock_setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof(limit));
	if (zsock_connect(s, (struct sockaddr *)&to, sizeof(to)) != 0) {
		ret = -errno;
	}
	while (ret == 0 && len > 0) {
		int n = zsock_send(s, data, len, 0);

		if (n <= 0) {
			ret = n < 0 ? -errno : -EPIPE;
			break;
		}
		data += n;
		len -= n;
	}
	zsock_close(s);
	return ret;
}

static void link_thread(void *a, void *b, void *c)
{
	static struct plate_event e;
	static uint8_t packet[PACKET_MAX];

	if (packet_init(CONFIG_PLATE_LINK_KEY) != 0) {
		LOG_ERR("CONFIG_PLATE_LINK_KEY must have exactly %d characters", PACKET_KEY_LEN);
		return;
	}
	net_dhcpv4_start(net_if_get_default());
	while (true) {
		k_msgq_get(&events, &e, K_FOREVER);
		int len = packet_build(&e, packet, sizeof(packet));
		int ret = len;

		for (int i = 0; len > 0 && i < TRIES; i++) {
			ret = send_packet(packet, len);
			if (ret == 0) {
				LOG_INF("%s sent to " CONFIG_PLATE_LINK_HOST, e.text);
				break;
			}
			k_sleep(K_SECONDS(2));
		}
		if (ret < 0) {
			LOG_WRN("%s not sent (%d)", e.text, ret);
		}
	}
}

K_THREAD_DEFINE(link_tid, 4096, link_thread, NULL, NULL, NULL, K_PRIO_PREEMPT(10), 0, 0);
