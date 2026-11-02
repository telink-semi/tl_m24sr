/*
 * Copyright (c) 2026 Telink Semiconductor
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Zephyr M24SR driver low level extension.
 */

#ifndef __M24SR_EXT_H
#define __M24SR_EXT_H

#include <zephyr/kernel.h>

#ifdef __cplusplus
extern "C" {
#endif

#define M24SR_I2C_ADDRESS 0xac

typedef void (*M24SR_OnEvent)(void *ctx);

enum {
	M24SR_GPO_MODE_HIGH_IMPEDANCE = 0,
	M24SR_GPO_MODE_SESSION_OPENED = 1,
	M24SR_GPO_MODE_WIP = 2,
	M24SR_GPO_MODE_I2C_ANSWER_READY = 3,
	M24SR_GPO_MODE_INTERRUPT = 4,
	M24SR_GPO_MODE_STATE_CONTROL = 5,
};

void M24SR_SetEventHandler(M24SR_OnEvent handler, void *context);
struct k_work_q *NFC_IO_Get_WorkQ(void);

#ifdef __cplusplus
}
#endif

#endif /* __M24SR_EXT_H */
