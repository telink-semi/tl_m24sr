/*
 * Copyright (c) 2026 Telink Semiconductor
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Zephyr M24SR mailbox driver external header.
 */

#ifndef __M24SR_MBOX_H
#define __M24SR_MBOX_H

#include <zephyr/kernel.h>

#ifdef __cplusplus
extern "C" {
#endif

#define M24SR_MBOX_DEFAULT_MAX_NDEF_SIZE      261
#define M24SR_MBOX_DEFAULT_SESSION_TIMEOUT_MS 2000

typedef void (*m24sr_mbox_data_received)(void *ctx, void *ndef_data, uint16_t ndef_len);
typedef void (*m24sr_mbox_data_sent)(void *ctx);
typedef void (*m24sr_mbox_session_update)(void *ctx, bool start);

struct m24sr_mbox_data {
	struct k_mutex lock;
	bool write_in_process;
	uint8_t last_msg_sha[32];
	m24sr_mbox_data_received on_data_received;
	m24sr_mbox_data_sent on_data_sent;
	m24sr_mbox_session_update on_session_update;
	void *ctx;
	uint16_t max_ndef_size;
	k_timeout_t session_timeout;
	bool session_active;
	struct k_work_delayable end_session_work;
};

bool m24sr_mbox_init(struct m24sr_mbox_data *data);
void m24sr_mbox_set_callbacks(struct m24sr_mbox_data *data, void *ctx,
			      m24sr_mbox_data_received on_data_received,
			      m24sr_mbox_data_sent on_data_sent,
			      m24sr_mbox_session_update on_session_update);
void m24sr_mbox_set_options(struct m24sr_mbox_data *data, uint16_t max_ndef_size,
			    uint32_t session_timeout_ms);
bool m24sr_mbox_send(struct m24sr_mbox_data *data, const void *ndef_data, uint16_t ndef_len);
bool m24sr_mbox_receive(struct m24sr_mbox_data *data, void *ndef_data, uint16_t *ndef_len);

#ifdef __cplusplus
}
#endif

#endif /* __M24SR_MBOX_H */
