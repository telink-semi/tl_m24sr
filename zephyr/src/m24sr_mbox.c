/*
 * Copyright (c) 2026 Telink Semiconductor
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Zephyr M24SR mailbox driver.
 */

#include <m24sr_mbox.h>

#include <m24sr.h>
#include "m24sr_ext.h"
#include <zephyr/sys/byteorder.h>
#include <mbedtls/sha256.h>
#include <stdlib.h>

#include <zephyr/logging/log.h>

#define MODULE_NAME m24sr_mbox
LOG_MODULE_REGISTER(MODULE_NAME, CONFIG_M24SR_LOG_LEVEL);

static const char *m24sr_mbox_module_name = STRINGIFY(MODULE_NAME);

static inline void m24sr_mbox_data_lock(struct m24sr_mbox_data *data)
{
	int r = k_mutex_lock(&data->lock, K_FOREVER);

	if (r) {
		LOG_ERR("%s lock fail %d", m24sr_mbox_module_name, r);
	}
}

static inline void m24sr_mbox_data_unlock(struct m24sr_mbox_data *data)
{
	int r = k_mutex_unlock(&data->lock);

	if (r) {
		LOG_ERR("%s unlock fail %d", m24sr_mbox_module_name, r);
	}
}

static inline void m24sr_mbox_data_init(struct m24sr_mbox_data *data)
{
	int r = k_mutex_init(&data->lock);

	if (r) {
		LOG_ERR("%s init mutex fail %d", m24sr_mbox_module_name, r);
	}
	m24sr_mbox_data_lock(data);
	data->write_in_process = false;
	memset(data->last_msg_sha, 0, sizeof(data->last_msg_sha));
	data->on_data_received = NULL;
	data->on_data_sent = NULL;
	data->on_session_update = NULL;
	data->ctx = NULL;
	data->max_ndef_size = M24SR_MBOX_DEFAULT_MAX_NDEF_SIZE;
	data->session_timeout = K_MSEC(M24SR_MBOX_DEFAULT_SESSION_TIMEOUT_MS);
	data->session_active = false;
	m24sr_mbox_data_unlock(data);
}

static inline void m24sr_mbox_data_set_callbacks(struct m24sr_mbox_data *data, void *ctx,
						 m24sr_mbox_data_received on_data_received,
						 m24sr_mbox_data_sent on_data_sent,
						 m24sr_mbox_session_update on_session_update)
{
	m24sr_mbox_data_lock(data);
	data->on_data_received = on_data_received;
	data->on_data_sent = on_data_sent;
	data->on_session_update = on_session_update;
	data->ctx = ctx;
	m24sr_mbox_data_unlock(data);
}

static void m24sr_mbox_end_session_work_handler(struct k_work *work)
{
	struct m24sr_mbox_data *data = CONTAINER_OF(k_work_delayable_from_work(work),
						    struct m24sr_mbox_data, end_session_work);

	m24sr_mbox_data_lock(data);
	data->session_active = false;
	LOG_DBG("%s session finished", m24sr_mbox_module_name);
	if (data->on_session_update) {
		data->on_session_update(data->ctx, false);
	}
	m24sr_mbox_data_unlock(data);
}

static void m24sr_mbox_internal_callback(void *ctx)
{
	struct m24sr_mbox_data *data = (struct m24sr_mbox_data *)ctx;
	uint8_t gpo_pin;

	NFC_IO_ReadState(&gpo_pin);
	if (gpo_pin) {
		M24SR_RFConfig(0);
		LOG_DBG("%s rf session finished", m24sr_mbox_module_name);

		if (!data->session_active) {
			data->session_active = true;
			LOG_DBG("%s session started", m24sr_mbox_module_name);
			if (data->on_session_update) {
				data->on_session_update(data->ctx, true);
			}
		}
		if (k_work_reschedule_for_queue(NFC_IO_Get_WorkQ(), &data->end_session_work,
						data->session_timeout) < 0) {
			LOG_ERR("%s restart session timer failed", m24sr_mbox_module_name);
		}

		uint8_t *ndef_data = malloc(data->max_ndef_size);

		do {
			if (!ndef_data) {
				LOG_ERR("%s can't allocate income ndef", m24sr_mbox_module_name);
				break;
			}

			uint16_t ndef_len = data->max_ndef_size;
			uint8_t sha[sizeof(data->last_msg_sha)];

			memcpy(sha, data->last_msg_sha, sizeof(sha));
			if (!m24sr_mbox_receive(data, ndef_data, &ndef_len)) {
				LOG_ERR("%s read ndef failed", m24sr_mbox_module_name);
				break;
			}

			bool same_msg =
				(memcmp(data->last_msg_sha, sha, sizeof(data->last_msg_sha)) == 0);

			if (data->write_in_process) {
				if (!same_msg) {
					data->write_in_process = false;
				}
				LOG_DBG("%s ndef sent", m24sr_mbox_module_name);
				if (data->on_data_sent) {
					data->on_data_sent(data->ctx);
				}
			}
			if (same_msg) {
				break;
			}
			LOG_HEXDUMP_DBG(ndef_data, ndef_len,
					STRINGIFY(MODULE_NAME) " ndef receivd");
			if (data->on_data_received) {
				data->on_data_received(data->ctx, ndef_data, ndef_len);
			}
		} while (0);
		if (ndef_data) {
			free(ndef_data);
		}
		M24SR_RFConfig(1);
		m24sr_mbox_data_unlock(data);
	} else {
		m24sr_mbox_data_lock(data);
	}
}

bool m24sr_mbox_init(struct m24sr_mbox_data *data)
{
	bool m24sr_mbox_inited = false;
	uint16_t r;
	bool session_open = false;

	m24sr_mbox_data_init(data);
	m24sr_mbox_data_lock(data);
	do {
		M24SR_Init(M24SR_I2C_ADDRESS, M24SR_GPO_INTERRUPT);
		r = M24SR_GetSession(M24SR_I2C_ADDRESS);
		if (r != M24SR_ACTION_COMPLETED) {
			LOG_ERR("%s get session failed %x", m24sr_mbox_module_name, r);
			break;
		}
		session_open = true;
		r = M24SR_ManageI2CGPO(M24SR_I2C_ADDRESS, M24SR_GPO_MODE_HIGH_IMPEDANCE);
		if (r != M24SR_ACTION_COMPLETED) {
			LOG_ERR("%s disabling i2c interrupts failed %x", m24sr_mbox_module_name, r);
			break;
		}
		r = M24SR_ManageRFGPO(M24SR_I2C_ADDRESS, M24SR_GPO_MODE_SESSION_OPENED);
		if (r != M24SR_ACTION_COMPLETED) {
			LOG_ERR("%s enabling rf session interrupts failed %x",
				m24sr_mbox_module_name, r);
			break;
		}
		m24sr_mbox_inited = true;
		LOG_DBG("%s inited", m24sr_mbox_module_name);
	} while (0);
	if (session_open) {
		r = M24SR_Deselect(M24SR_I2C_ADDRESS);
		if (r != M24SR_ACTION_COMPLETED) {
			LOG_ERR("%s deselect failed %x", m24sr_mbox_module_name, r);
		}
	}
	if (m24sr_mbox_inited) {
		uint8_t *ndef_data = malloc(data->max_ndef_size);

		if (ndef_data) {
			uint16_t ndef_len = data->max_ndef_size;

			if (!m24sr_mbox_receive(data, ndef_data, &ndef_len)) {
				LOG_ERR("%s intial read ndef failed", m24sr_mbox_module_name);
			}
			free(ndef_data);
		} else {
			LOG_ERR("%s can't allocate income ndef", m24sr_mbox_module_name);
		}
		k_work_init_delayable(&data->end_session_work, m24sr_mbox_end_session_work_handler);
		M24SR_SetEventHandler(m24sr_mbox_internal_callback, data);
		M24SR_RFConfig(1);
	}
	m24sr_mbox_data_unlock(data);

	return m24sr_mbox_inited;
}

void m24sr_mbox_set_callbacks(struct m24sr_mbox_data *data, void *ctx,
			      m24sr_mbox_data_received on_data_received,
			      m24sr_mbox_data_sent on_data_sent,
			      m24sr_mbox_session_update on_session_update)
{
	m24sr_mbox_data_set_callbacks(data, ctx, on_data_received, on_data_sent, on_session_update);
}

void m24sr_mbox_set_options(struct m24sr_mbox_data *data, uint16_t max_ndef_size,
			    uint32_t session_timeout_ms)
{
	m24sr_mbox_data_lock(data);
	data->max_ndef_size = max_ndef_size;
	data->session_timeout = K_MSEC(session_timeout_ms);
	m24sr_mbox_data_unlock(data);
}

bool m24sr_mbox_send(struct m24sr_mbox_data *data, const void *ndef_data, uint16_t ndef_len)
{
	if (ndef_len >= sizeof(uint16_t) &&
	    sizeof(uint16_t) + sys_be16_to_cpu(*(uint16_t *)ndef_data) != ndef_len) {
		LOG_ERR("%s send malformed ndef data", m24sr_mbox_module_name);
		return false;
	}

	bool m24sr_mbox_written = false;
	uint16_t r;
	bool session_open = false;

	m24sr_mbox_data_lock(data);
	do {
		if (ndef_len > data->max_ndef_size) {
			LOG_ERR("%s send ndef length overflow %x", m24sr_mbox_module_name,
				ndef_len);
			break;
		}
		M24SR_RFConfig(0);
		r = M24SR_GetSession(M24SR_I2C_ADDRESS);
		if (r != M24SR_ACTION_COMPLETED) {
			LOG_ERR("%s get session failed %x", m24sr_mbox_module_name, r);
			break;
		}
		session_open = true;
		r = M24SR_SelectApplication(M24SR_I2C_ADDRESS);
		if (r != M24SR_ACTION_COMPLETED) {
			LOG_ERR("%s select app failed %x", m24sr_mbox_module_name, r);
			break;
		}
		r = M24SR_SelectNDEFfile(M24SR_I2C_ADDRESS, 0x0001);
		if (r != M24SR_ACTION_COMPLETED) {
			LOG_ERR("%s select ndef failed %x", m24sr_mbox_module_name, r);
			break;
		}
		r = M24SR_UpdateBinary(M24SR_I2C_ADDRESS, 0, ndef_len, (uint8_t *)ndef_data);
		if (r != M24SR_ACTION_COMPLETED) {
			LOG_ERR("%s write ndef failed %x", m24sr_mbox_module_name, r);
		}
		(void)mbedtls_sha256(ndef_data, ndef_len, data->last_msg_sha, false);
		data->write_in_process = true;
		m24sr_mbox_written = true;
		LOG_DBG("%s ndef written", m24sr_mbox_module_name);
	} while (0);
	if (session_open) {
		r = M24SR_Deselect(M24SR_I2C_ADDRESS);
		if (r != M24SR_ACTION_COMPLETED) {
			LOG_ERR("%s deselect failed %x", m24sr_mbox_module_name, r);
		}
	}
	M24SR_RFConfig(1);
	m24sr_mbox_data_unlock(data);

	return m24sr_mbox_written;
}

bool m24sr_mbox_receive(struct m24sr_mbox_data *data, void *ndef_data, uint16_t *ndef_len)
{
	bool m24sr_mbox_read = false;
	uint16_t r;
	bool session_open = false;

	m24sr_mbox_data_lock(data);
	do {
		M24SR_RFConfig(0);
		r = M24SR_GetSession(M24SR_I2C_ADDRESS);
		if (r != M24SR_ACTION_COMPLETED) {
			LOG_ERR("%s get session failed %x", m24sr_mbox_module_name, r);
			break;
		}
		session_open = true;
		r = M24SR_SelectApplication(M24SR_I2C_ADDRESS);
		if (r != M24SR_ACTION_COMPLETED) {
			LOG_ERR("%s select app failed %x", m24sr_mbox_module_name, r);
			break;
		}
		r = M24SR_SelectNDEFfile(M24SR_I2C_ADDRESS, 0x0001);
		if (r != M24SR_ACTION_COMPLETED) {
			LOG_ERR("%s select ndef failed %x", m24sr_mbox_module_name, r);
			break;
		}

		uint16_t cur_len;

		r = M24SR_ReadBinary(M24SR_I2C_ADDRESS, 0, sizeof(cur_len), (uint8_t *)&cur_len);
		if (r != M24SR_ACTION_COMPLETED) {
			LOG_ERR("%s read ndef length failed %x", m24sr_mbox_module_name, r);
			break;
		}
		cur_len = sys_be16_to_cpu(cur_len);
		if (cur_len > data->max_ndef_size - sizeof(cur_len)) {
			LOG_ERR("%s ndef length error: %u", m24sr_mbox_module_name, cur_len);

			uint8_t ndef_empty[2] = {0};

			r = M24SR_UpdateBinary(M24SR_I2C_ADDRESS, 0, sizeof(ndef_empty),
					       ndef_empty);
			if (r != M24SR_ACTION_COMPLETED) {
				LOG_ERR("%s erase ndef failed %x", m24sr_mbox_module_name, r);
				break;
			}
			cur_len = 0;
		}
		if (cur_len > *ndef_len) {
			LOG_ERR("%s ndef read buffer too small (%u > %u)", m24sr_mbox_module_name,
				cur_len, *ndef_len);
			break;
		}
		if (cur_len) {
			r = M24SR_ReadBinary(M24SR_I2C_ADDRESS, sizeof(cur_len), cur_len,
					     &((uint8_t *)ndef_data)[sizeof(cur_len)]);
			if (r != M24SR_ACTION_COMPLETED) {
				LOG_ERR("%s ndef read data failed %x", m24sr_mbox_module_name, r);
				break;
			}
		}
		*(uint16_t *)ndef_data = sys_cpu_to_be16(cur_len);
		*ndef_len = sizeof(cur_len) + cur_len;
		(void)mbedtls_sha256(ndef_data, *ndef_len, data->last_msg_sha, false);
		m24sr_mbox_read = true;
		LOG_DBG("%s ndef read", m24sr_mbox_module_name);
	} while (0);
	if (session_open) {
		r = M24SR_Deselect(M24SR_I2C_ADDRESS);
		if (r != M24SR_ACTION_COMPLETED) {
			LOG_ERR("%s deselect failed %x", m24sr_mbox_module_name, r);
		}
	}
	M24SR_RFConfig(1);
	m24sr_mbox_data_unlock(data);

	return m24sr_mbox_read;
}
