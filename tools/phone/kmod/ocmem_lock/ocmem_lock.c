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
 *   smc32=1    with sip=1: as SMC32 calls (0x02000f01), exactly as Windows
 *   sip=1      make the lock/unlock calls here, as SMC64 SiP calls (0x42000f01/02), not
 *              through qcom_scm_ocmem_lock(): mainline's OCMEM calls have no .owner, so
 *              on arm64 they go out as Arm architecture calls (0x40000f01), which
 *              TrustZone rejects. Windows' qcocmem8994.sys makes them as SiP calls
 *              (0x02000f01, SMC32).
 *
 * Found (16 Dec): restore_sec_cfg(5) returns 0, and every qcom_scm_ocmem_lock() returns
 * -EIO: client 1 at 1.5 MB in either mode, 512 KB, 2 MB, client 2, unlock first. That was
 * the missing owner (above): sip=1 smc32=1 locks client 1 at 1.5 MB (wide) -> 0, and GMEM
 * rendering works afterwards (patch 0033). SMC64 (sip=1 alone) gets -1: this TrustZone takes
 * SMC32 calls only (qcom_scm: "convention: smc arm 32").
 *
 * Always returns -ENODEV, so it can be insmod-ed again at once.
 */
#include <linux/arm-smccc.h>
#include <linux/module.h>
#include <linux/firmware/qcom/qcom_scm.h>

static int restore = 1, unlock, id = 1, off, size = 0x180000, mode, keep, sip, smc32;
module_param(sip, int, 0444);
module_param(smc32, int, 0444);
module_param(restore, int, 0444);
module_param(unlock, int, 0444);
module_param(id, int, 0444);
module_param(off, int, 0444);
module_param(size, int, 0444);
module_param(mode, int, 0444);
module_param(keep, int, 0444);

/* svc 0xf (OCMEM), cmd 1 lock / 2 unlock; arginfo = number of value args */
static long sip_call(u32 cmd, u32 nargs, u32 a, u32 b, u32 c, u32 d)
{
	struct arm_smccc_res res;
	u32 fn = ARM_SMCCC_CALL_VAL(ARM_SMCCC_STD_CALL,
				    smc32 ? ARM_SMCCC_SMC_32 : ARM_SMCCC_SMC_64,
				    ARM_SMCCC_OWNER_SIP, (0xf << 8) | cmd);

	do {
		arm_smccc_smc(fn, nargs, a, b, c, d, 0, 0, &res);
	} while ((long)res.a0 == 1);	/* QCOM_SCM_INTERRUPTED */

	pr_info("ocmem_lock: SiP %#x (%u, %#x, %#x, %u) -> a0 %ld a1 %#lx\n", fn, a, b, c, d,
		(long)res.a0, res.a1);
	return (long)res.a0;
}

static int __init ocmem_lock_init(void)
{
	int ret;

	pr_info("ocmem_lock: lock available %d, restore available %d\n",
		qcom_scm_ocmem_lock_available(), qcom_scm_restore_sec_cfg_available());
	if (restore) {
		ret = qcom_scm_restore_sec_cfg(5, 0);
		pr_info("ocmem_lock: restore_sec_cfg(5) -> %d\n", ret);
	}
	if (sip) {
		if (unlock)
			sip_call(2, 3, id, off, size, 0);
		ret = sip_call(1, 4, id, off, size, mode);
		if (!ret && !keep)
			sip_call(2, 3, id, off, size, 0);
		return -ENODEV;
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
	return 0;
}
module_init(ocmem_lock_init);
static void __exit ocmem_lock_exit(void) {}
module_exit(ocmem_lock_exit);

MODULE_DESCRIPTION("Try TrustZone's OCMEM lock by hand");
MODULE_LICENSE("GPL");
