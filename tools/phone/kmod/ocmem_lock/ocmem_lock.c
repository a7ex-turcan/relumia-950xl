// SPDX-License-Identifier: GPL-2.0
/*
 * ocmem_lock: try TrustZone's OCMEM lock call by hand (cityman, #9).
 *
 * Mainline's ocmem_allocate() gets -EIO (TZ's generic error) from
 * qcom_scm_ocmem_lock() for the Adreno 430's GMEM (client 1, offset 0,
 * 1.5 MB, wide mode: the same as downstream and the ACPI's OMEM client 1).
 * Downstream calls restore_sec_cfg(OCMEM, 0) right before every lock.
 *
 *   restore=1  restore_sec_cfg(5, 0) first
 *   unlock=1   unlock (id, off, size) first
 *   id, off, size, mode   the lock's arguments
 *   keep=0     unlock again after a successful lock
 *
 * Found (16 Dec): restore_sec_cfg(5) returns 0, and every lock returns -EIO: client 1 at 1.5 MB
 * in either mode, 512 KB, 2 MB, client 2, unlock first. This TrustZone has no OCMEM locking;
 * it set OCMEM up at boot (patch 0029, qcom,static-config).
 *
 * Always returns -ENODEV, so it can be insmod-ed again at once.
 */
#include <linux/module.h>
#include <linux/firmware/qcom/qcom_scm.h>

static int restore = 1, unlock, id = 1, off, size = 0x180000, mode, keep;
module_param(restore, int, 0444);
module_param(unlock, int, 0444);
module_param(id, int, 0444);
module_param(off, int, 0444);
module_param(size, int, 0444);
module_param(mode, int, 0444);
module_param(keep, int, 0444);

static int __init ocmem_lock_init(void)
{
	int ret;

	pr_info("ocmem_lock: lock available %d, restore available %d\n",
		qcom_scm_ocmem_lock_available(), qcom_scm_restore_sec_cfg_available());
	if (restore) {
		ret = qcom_scm_restore_sec_cfg(5, 0);
		pr_info("ocmem_lock: restore_sec_cfg(5) -> %d\n", ret);
	}
	if (unlock) {
		ret = qcom_scm_ocmem_unlock(id, off, size);
		pr_info("ocmem_lock: unlock(%d, %#x, %#x) -> %d\n", id, off, size, ret);
	}
	ret = qcom_scm_ocmem_lock(id, off, size, mode);
	pr_info("ocmem_lock: lock(%d, %#x, %#x, mode %d) -> %d\n", id, off, size, mode, ret);
	if (!ret && !keep) {
		ret = qcom_scm_ocmem_unlock(id, off, size);
		pr_info("ocmem_lock: unlock again -> %d\n", ret);
	}
	return -ENODEV;
}
module_init(ocmem_lock_init);

MODULE_DESCRIPTION("Try TrustZone's OCMEM lock by hand");
MODULE_LICENSE("GPL");
