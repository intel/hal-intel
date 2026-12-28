/*
 * Copyright (c) 2023 - 2024 Intel Corporation
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <sedi_driver_common.h>
#include "sedi_driver_core.h"
#include "sedi_pmu_regs.h"
#include "sedi_ipc_regs.h"

/* counter for vnn_req/vnn_dereq per vnn_id */
static uint8_t vnn_req_counter[VNN_ID_TOP];
/* counter for hardware/software PMU_VNN_REQ desync detection */
static uint32_t vnn_mismatch_count;

void __attribute__((weak)) sedi_log(int level, const char *fmt, ...)
{
	PARAM_UNUSED(level);
	PARAM_UNUSED(fmt);
}

#ifdef CONFIG_DEBUG
void __attribute__((weak)) sedi_assert_halt(void)
{
	while (1)
		;
}
#endif

/* weak PM functions used by SEDI drivers when SEDI PM driver is not enabled */

void __attribute__((weak)) sedi_pm_set_device_power(IN sedi_devid_t id, IN sedi_power_state_t state)
{
	PARAM_UNUSED(id);
	PARAM_UNUSED(state);
}

sedi_power_state_t __attribute__((weak)) sedi_pm_get_device_power(IN sedi_devid_t id)
{
	PARAM_UNUSED(id);

	return SEDI_POWER_FULL;
}

uintptr_t __attribute__((weak)) sedi_core_virt_to_phys(uintptr_t virt)
{
	return virt;
}

void sedi_mia_reset(void)
{
	SEDI_IREG_RBF_SET(IPC, CSME, ISH_RST_CSE, RESET_BIT, 0);
	SEDI_IREG_RBF_SET(IPC, CSME, ISH_RST_CSE, RESET_BIT, 1);
}

uintptr_t __attribute__((weak)) sedi_core_phys_to_virt(uintptr_t phys)
{
	return phys;
}

bool PM_VNN_IS_ACTIVE(uint32_t *req_val)
{
	uint32_t req = SEDI_REG_GET(PMU, VNN_REQ);

	if (req || SEDI_REG_RBFV_IS_SET(PMU, VNN_REQ_ACK, VNN_REQ_ACK_STATUS, 1)) {
		*req_val = req;
		return true;
	} else {
		return false;
	}
}

void PM_VNN_DRIVER_REQ(vnn_id_t vnn_id)
{
	unsigned int key = sedi_core_irq_lock();
	uint32_t req = SEDI_REG_GET(PMU, VNN_REQ);
	bool hw_set = (req & BIT(vnn_id)) != 0U;
	uint8_t prev_cnt = vnn_req_counter[vnn_id];
	bool mismatch = (prev_cnt == 0U) ? hw_set : !hw_set;
	uint32_t mismatch_total = 0;

	if (mismatch) {
		mismatch_total = ++vnn_mismatch_count;
	}
	if (!hw_set) {
		SEDI_REG_SET(PMU, VNN_REQ, BIT(vnn_id));
	}
	++vnn_req_counter[vnn_id];

	sedi_core_irq_unlock(key);

	SEDI_POLL_UNTIL(SEDI_REG_RBFV_IS_SET(PMU, VNN_REQ_ACK, VNN_REQ_ACK_STATUS, 1), 1000);

	if (mismatch) {
		SEDI_LOG_WRN("VNN REQ mismatch: id=%u cnt=%u req=0x%08x total=%u\n",
			     (unsigned int)vnn_id, (unsigned int)prev_cnt,
			     (unsigned int)req, (unsigned int)mismatch_total);
	}
}

void PM_VNN_DRIVER_DEREQ(vnn_id_t vnn_id)
{
	unsigned int key = sedi_core_irq_lock();
	uint32_t req = SEDI_REG_GET(PMU, VNN_REQ);
	bool hw_set = (req & BIT(vnn_id)) != 0U;
	uint8_t prev_cnt = vnn_req_counter[vnn_id];
	bool mismatch = (prev_cnt == 0U) ? hw_set : !hw_set;
	uint32_t mismatch_total = 0;

	if (mismatch) {
		mismatch_total = ++vnn_mismatch_count;
	}
	if (prev_cnt == 0U) {
		goto out;
	}
	vnn_req_counter[vnn_id]--;
	if (vnn_req_counter[vnn_id] != 0U) {
		goto out;
	}

	if (hw_set) {
		SEDI_REG_SET(PMU, VNN_REQ, BIT(vnn_id));
	}
	SEDI_REG_SET(PMU, VNN_REQ_ACK, SEDI_REG_GET(PMU, VNN_REQ_ACK));
out:
	sedi_core_irq_unlock(key);

	if (mismatch) {
		SEDI_LOG_WRN("VNN DEREQ mismatch: id=%u cnt=%u req=0x%08x total=%u\n",
			     (unsigned int)vnn_id, (unsigned int)prev_cnt,
			     (unsigned int)req, (unsigned int)mismatch_total);
	}
}

void PM_VNN_ALL_RESET(void)
{
	unsigned int key = sedi_core_irq_lock();

	SEDI_REG_SET(PMU, VNN_REQ, SEDI_REG_GET(PMU, VNN_REQ));
	SEDI_REG_SET(PMU, VNN_REQ_ACK, SEDI_REG_GET(PMU, VNN_REQ_ACK));

	for (int i = 0; i < VNN_ID_TOP; i++) {
		vnn_req_counter[i] = 0;
	}

	sedi_core_irq_unlock(key);
}

void PM_VNN_DRIVER_RESET(vnn_id_t vnn_id)
{
	unsigned int key = sedi_core_irq_lock();

	SEDI_REG_SET(PMU, VNN_REQ, SEDI_REG_GET(PMU, VNN_REQ) & BIT(vnn_id));
	SEDI_REG_SET(PMU, VNN_REQ_ACK, SEDI_REG_GET(PMU, VNN_REQ_ACK));
	vnn_req_counter[vnn_id] = 0;

	sedi_core_irq_unlock(key);
}
