/*
 * Copyright (c) 2026 Telink Semiconductor
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Zephyr M24SR driver low level IO.
 */

#include <m24sr.h>
#include "m24sr_nfc_io.h"

#include <zephyr/logging/log.h>

#define MODULE_NAME nfc_io
LOG_MODULE_REGISTER(MODULE_NAME, CONFIG_M24SR_LOG_LEVEL);

static const char *m24sr_module_name = STRINGIFY(MODULE_NAME);
static M24SR_DATA_DEFINE(m24sr_dev, m24sr_matter);
static struct k_work_q m24sr_workq;

static void NFC_IO_ISR_Handler(const struct device *port, struct gpio_callback *cb,
			       gpio_port_pins_t pins);
static void NFC_IO_ISR_Work_Handler(struct k_work *item);
static void NFC_IO_Dbg_Print_Buf(const char *comment, void *buf, size_t buf_len);

struct k_work_q *NFC_IO_Get_WorkQ(void)
{
	return &m24sr_workq;
}

void NFC_IO_Init(uint8_t GpoIrqEnable)
{
	do {
		LOG_DBG("%s %s", m24sr_module_name, __func__);

		if (!device_is_ready(m24sr_dev.i2c_bus)) {
			LOG_ERR("%s device %s not ready", m24sr_module_name,
				m24sr_dev.i2c_bus->name);
			break;
		}
		if (!device_is_ready(m24sr_dev.dis_port)) {
			LOG_ERR("%s device %s not ready", m24sr_module_name,
				m24sr_dev.dis_port->name);
			break;
		}
		if (!device_is_ready(m24sr_dev.gpo_port)) {
			LOG_ERR("%s device %s not ready", m24sr_module_name,
				m24sr_dev.gpo_port->name);
			break;
		}

		int result;
		uint32_t i2c_config = I2C_SPEED_SET(I2C_SPEED_STANDARD) | I2C_MODE_CONTROLLER;

		result = i2c_configure(m24sr_dev.i2c_bus, i2c_config);
		if (result) {
			LOG_ERR("%s i2c configuration failed %d", m24sr_module_name, result);
			break;
		}
		result = gpio_pin_configure(m24sr_dev.dis_port, m24sr_dev.dis_port_pin,
					    GPIO_OUTPUT_ACTIVE);
		if (result) {
			LOG_ERR("%s gpio dis setup failed %d", m24sr_module_name, result);
			break;
		}
		result = gpio_pin_interrupt_configure(m24sr_dev.gpo_port, m24sr_dev.gpo_port_pin,
						      GPIO_INT_DISABLE);
		if (result) {
			LOG_ERR("%s gpio isr disable failed %d", m24sr_module_name, result);
			break;
		}
		gpio_init_callback(&m24sr_dev.gpio_cb, NFC_IO_ISR_Handler,
				   BIT(m24sr_dev.gpo_port_pin));
		(void)gpio_remove_callback(m24sr_dev.gpo_port, &m24sr_dev.gpio_cb);
		result = gpio_pin_configure(m24sr_dev.gpo_port, m24sr_dev.gpo_port_pin,
					    GPIO_INPUT | GPIO_PULL_UP | GPIO_ACTIVE_LOW);
		if (result) {
			LOG_ERR("%s gpio gpo setup failed %d", m24sr_module_name, result);
			break;
		}
		if (!GpoIrqEnable) {
			break;
		}
		k_work_init(&m24sr_dev.isr_work, NFC_IO_ISR_Work_Handler);
		result = gpio_add_callback(m24sr_dev.gpo_port, &m24sr_dev.gpio_cb);
		if (result) {
			LOG_ERR("%s add gpio callback failed %d", m24sr_module_name, result);
			break;
		}
		result = gpio_pin_interrupt_configure(m24sr_dev.gpo_port, m24sr_dev.gpo_port_pin,
						      GPIO_INT_EDGE_BOTH);
		if (result) {
			LOG_ERR("%s gpio isr enable failed %d", m24sr_module_name, result);
			break;
		}
	} while (0);
}

void NFC_IO_DeInit(void)
{
	do {
		LOG_DBG("%s %s", m24sr_module_name, __func__);

		if (!device_is_ready(m24sr_dev.i2c_bus)) {
			LOG_ERR("%s device %s not ready", m24sr_module_name,
				m24sr_dev.i2c_bus->name);
			break;
		}
		if (!device_is_ready(m24sr_dev.gpo_port)) {
			LOG_ERR("%s device %s not ready", m24sr_module_name,
				m24sr_dev.gpo_port->name);
			break;
		}

		int result;

		result = gpio_pin_interrupt_configure(m24sr_dev.gpo_port, m24sr_dev.gpo_port_pin,
						      GPIO_INT_DISABLE);
		if (result) {
			LOG_ERR("%s gpio isr disable failed %d", m24sr_module_name, result);
			break;
		}
		gpio_init_callback(&m24sr_dev.gpio_cb, NFC_IO_ISR_Handler,
				   BIT(m24sr_dev.gpo_port_pin));
		(void)gpio_remove_callback(m24sr_dev.gpo_port, &m24sr_dev.gpio_cb);
		result = gpio_pin_configure(m24sr_dev.gpo_port, m24sr_dev.gpo_port_pin,
					    GPIO_DISCONNECTED);
		if (result) {
			LOG_ERR("%s gpio gpo disconnect failed %d", m24sr_module_name, result);
			break;
		}

		struct k_work_sync sync_handle;

		(void)k_work_cancel_sync(&m24sr_dev.isr_work, &sync_handle);
		result = gpio_pin_configure(m24sr_dev.dis_port, m24sr_dev.dis_port_pin,
					    GPIO_DISCONNECTED);
		if (result) {
			LOG_ERR("%s gpio dis disconnect failed %d", m24sr_module_name, result);
			break;
		}
	} while (0);
}

uint16_t NFC_IO_ReadMultiple(uint8_t Addr, uint8_t *pBuffer, uint16_t Length)
{
	int result = i2c_read(m24sr_dev.i2c_bus, pBuffer, Length, Addr >> 1);

	if (result) {
		LOG_ERR("%s i2c read failed %d", m24sr_module_name, result);
	}
	NFC_IO_Dbg_Print_Buf("<-", pBuffer, Length);
	return (!result) ? NFC_IO_STATUS_SUCCESS : M24SR_ERROR_DEFAULT;
}

uint16_t NFC_IO_WriteMultiple(uint8_t Addr, uint8_t *pBuffer, uint16_t Length)
{
	int result = i2c_write(m24sr_dev.i2c_bus, pBuffer, Length, Addr >> 1);

	if (result) {
		LOG_ERR("%s i2c write failed %d", m24sr_module_name, result);
	}
	NFC_IO_Dbg_Print_Buf("->", pBuffer, Length);
	return (!result) ? NFC_IO_STATUS_SUCCESS : M24SR_ERROR_DEFAULT;
}
uint16_t NFC_IO_IsDeviceReady(uint8_t Addr, uint32_t Trials)
{
	uint16_t result = NFC_IO_ERROR_TIMEOUT;

	for (uint32_t i = 0; i < Trials; ++i) {
		if (!i2c_write(m24sr_dev.i2c_bus, NULL, 0, Addr >> 1)) {
			result = NFC_IO_STATUS_SUCCESS;
			break;
		}
		k_msleep(1);
	}
	if (result == NFC_IO_ERROR_TIMEOUT) {
		LOG_ERR("%s device not ready", m24sr_module_name);
	}
	return result;
}

void NFC_IO_ReadState(uint8_t *pPinState)
{
	LOG_DBG("%s", __func__);

	if (pPinState != NULL) {

		int result = gpio_pin_get_raw(m24sr_dev.gpo_port, m24sr_dev.gpo_port_pin);

		if (result < 0) {
			*pPinState = 0;
			LOG_ERR("%s gpio read pin failed %d", m24sr_module_name, result);
		} else {
			*pPinState = !result ? 0 : 1;
		}
	}
}

void NFC_IO_RfDisable(uint8_t PinState)
{
	LOG_DBG("%s", __func__);

	int result = gpio_pin_set_raw(m24sr_dev.dis_port, m24sr_dev.dis_port_pin, PinState ? 1 : 0);
	if (result) {
		LOG_ERR("%s gpio radio %s failed %d", m24sr_module_name,
			PinState ? "disable" : "enable", result);
	}
}

void NFC_IO_Delay(uint32_t Delay)
{
	LOG_DBG("%s", __func__);
	k_msleep(Delay);
}

void M24SR_SetEventHandler(M24SR_OnEvent handler, void *context)
{
	m24sr_dev.event_ctx = context;
	m24sr_dev.event_handler = handler;
}

static void NFC_IO_ISR_Handler(const struct device *port, struct gpio_callback *cb,
			       gpio_port_pins_t pins)
{
	struct m24sr_data *data = CONTAINER_OF(cb, struct m24sr_data, gpio_cb);

	int result = k_work_submit_to_queue(&m24sr_workq, &data->isr_work);

	if (result < 0) {
		LOG_ERR("%s failed to submit isr work %d", m24sr_module_name, result);
	}
}

static void NFC_IO_ISR_Work_Handler(struct k_work *item)
{
	struct m24sr_data *data = CONTAINER_OF(item, struct m24sr_data, isr_work);

	M24SR_GPO_Callback();

	if (data->event_handler) {
		data->event_handler(data->event_ctx);
	}
}

static void NFC_IO_Dbg_Print_Buf(const char *comment, void *buf, size_t buf_len)
{
#if CONFIG_M24SR_LOG_LEVEL == LOG_LEVEL_DBG
	LOG_PRINTK("%s[%zu]:", comment, buf_len);
	for (size_t i = 0; i < buf_len; ++i) {
		LOG_PRINTK(" %02x", ((uint8_t *)buf)[i]);
	}
	LOG_PRINTK("\n");
#else
	ARG_UNUSED(comment);
	ARG_UNUSED(buf);
	ARG_UNUSED(buf_len);
#endif
}

static int NFC_IO_Init_Workq(void)
{
	static K_THREAD_STACK_DEFINE(m24sr_workq_stack, CONFIG_M24SR_WORKER_STACK_SIZE);

	LOG_DBG("%s %s", m24sr_module_name, __func__);
	k_work_queue_init(&m24sr_workq);
	k_work_queue_start(&m24sr_workq, m24sr_workq_stack,
			   K_THREAD_STACK_SIZEOF(m24sr_workq_stack), CONFIG_M24SR_WORKER_PRIORITY,
			   NULL);
	return 0;
}

SYS_INIT(NFC_IO_Init_Workq, POST_KERNEL, CONFIG_M24SR_WORKER_INIT_PRIO);
