/* SPDX-License-Identifier: Apache-2.0 */
#ifndef LINK_H
#define LINK_H

#include "packet.h"

#ifdef CONFIG_PLATE_LINK
/* Queues a confirmed plate for the PC. Never blocks; drops the event when the queue is full. */
void link_send(const struct plate_event *e);
#else
static inline void link_send(const struct plate_event *e)
{
	(void)e;
}
#endif

#endif
