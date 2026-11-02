/*
 * Copyright (c) 2026 Telink Semiconductor
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Zephyr M24SR driver low level IO.
 */

#ifndef M24SR_NFC_IO_H
#define M24SR_NFC_IO_H

#include <zephyr/drivers/i2c.h>
#include <zephyr/drivers/gpio.h>

#include "m24sr_ext.h"

typedef void (*m24sr_on_event)(void *ctx);

struct m24sr_data {
	const struct device *const i2c_bus;
	const struct device *const dis_port;
	const uint8_t dis_port_pin;
	const struct device *const gpo_port;
	const uint8_t gpo_port_pin;
	struct gpio_callback gpio_cb;
	struct k_work isr_work;
	M24SR_OnEvent event_handler;
	void *event_ctx;
};

#define M24SR_DATA_DEFINE(name, m24sr_node_label)                                                  \
	struct m24sr_data name = {                                                                 \
		.i2c_bus = DEVICE_DT_GET(DT_PHANDLE(DT_NODELABEL(m24sr_node_label), i2c_bus)),     \
		.dis_port = DEVICE_DT_GET(DT_PHANDLE(DT_NODELABEL(m24sr_node_label), dis_port)),   \
		.dis_port_pin = DT_PROP(DT_NODELABEL(m24sr_node_label), dis_port_pin),             \
		.gpo_port = DEVICE_DT_GET(DT_PHANDLE(DT_NODELABEL(m24sr_node_label), gpo_port)),   \
		.gpo_port_pin = DT_PROP(DT_NODELABEL(m24sr_node_label), gpo_port_pin),             \
	}

#endif /* M24SR_NFC_IO_H */
