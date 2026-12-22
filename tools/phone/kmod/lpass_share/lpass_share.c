// SPDX-License-Identifier: GPL-2.0
/*
 * lpass_share: let the ADSP (LPASS) reach a piece of the OS's DDR (cityman, #14).
 *
 * Playback reset the phone (TrustZone, PS_HOLD) as soon as the ADSP read an audio buffer in
 * the OS's RAM; buffers in SMEM played. The DDR MPU only lets the ADSP into regions that
 * TrustZone partitions for it. Windows' qcpil8994.sys asks TrustZone for that with its
 * "share subsystem memory" request: the SiP call PIL (svc 2) command 0xb, SMC32
 * (0x0200020b), four value arguments. In TZ.bin (19 Dec) that handler:
 *   (start, size, 1, perms)  start and size page-aligned, perms 1..3: adds an MPU partition
 *                            [start, start + size) that VMID 3 (the OS) may read and write and
 *                            VMID 5 may read (perms bit 0) and write (bit 1). TrustZone has two
 *                            such dynamic partitions.
 *   (start, size, 1, 0)      removes it again.
 *   (0, 0, 1, perms)         the same permissions for the unpartitioned DDR (not used here).
 * Any other third argument, or unaligned values, gets -1.
 *
 *   start, size, perms (3), sub (1)   the call's arguments
 *
 * Always returns -ENODEV, so it can be insmod-ed again at once.
 */
#include <linux/arm-smccc.h>
#include <linux/module.h>

static ulong start, size;
static int perms = 3, sub = 1;
module_param(start, ulong, 0444);
module_param(size, ulong, 0444);
module_param(perms, int, 0444);
module_param(sub, int, 0444);

static int __init lpass_share_init(void)
{
	struct arm_smccc_res res;
	u32 fn = ARM_SMCCC_CALL_VAL(ARM_SMCCC_STD_CALL, ARM_SMCCC_SMC_32,
				    ARM_SMCCC_OWNER_SIP, (2 << 8) | 0xb);

	do {
		arm_smccc_smc(fn, 4, start, size, sub, perms, 0, 0, &res);
	} while ((long)res.a0 == 1);	/* QCOM_SCM_INTERRUPTED */

	pr_info("lpass_share: SiP %#x (%#lx, %#lx, %d, %d) -> a0 %ld a1 %#lx\n", fn, start, size,
		sub, perms, (long)res.a0, res.a1);
	return 0;
}
module_init(lpass_share_init);
static void __exit lpass_share_exit(void) {}
module_exit(lpass_share_exit);

MODULE_DESCRIPTION("Share a DDR region with the ADSP through TrustZone (test)");
MODULE_LICENSE("GPL");
