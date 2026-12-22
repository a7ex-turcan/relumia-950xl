// SPDX-License-Identifier: GPL-2.0
/*
 * gpu_probe: power the Adreno 430 up by hand, one step at a time (cityman, #9).
 *
 * msm's first GPU power-up reset the phone about 1 s after the microcode loaded, with
 * nothing in the log. This does msm's steps one by one, printing and pausing after
 * each, so the kernel log stream gets the last good step out before a crash.
 *
 * Run after display-up.sh, before any microcode is there (msm has bound the GPU and
 * attached it to OXILI_GX_GDSC, but never powered it up):
 *   step=1  read the OXILI CX/GX GDSC registers (mmcc)
 *   step=2  + set the core (150 MHz) and rbbmtimer (19.2 MHz) rates, enable the
 *             clocks in msm's order (core, iface, rbbmtimer, mem_iface)
 *   step=3  + read RBBM registers (HW_VERSION, STATUS, POWER_STATUS, POWER_CNTL_IP)
 *   step=4  + a4xx_pm_resume()'s A430 write: POWER_CNTL_IP = 0x778000, then wait up
 *             to 10 ms for SP/TP power
 *   smmu=<n>    with the clocks on (step >= 2), read the first n of a list of the GPU SMMU's
 *               (ACPI MMU3, 0xfdb10000) context bank registers, one per line
 *   sec_id=<n>  call TZ's restore_sec_cfg(n, 0) once the clocks are on (18: the GPU SMMU,
 *               downstream's kgsl_iommu qcom,iommu-secure-id, and Windows' qcsmmu8994.sys
 *               for ACPI MMU3)
 *   ptbl=1      first give TZ its secure IOMMU page-table pool, once per boot, as downstream
 *               (msm_iommu_sec_ptbl_init) and Windows' qcsmmu8994.sys do before any
 *               restore_sec_cfg: IOMMU_SECURE_PTBL_SIZE(0), a 16 KB-aligned contiguous block
 *               of that size, IOMMU_SECURE_PTBL_INIT(addr, size, 0). The block belongs to TZ
 *               from then on and is never freed.
 *   glob=<n>    like smmu, the first n of the SMMU's global registers (sCR0, IDR0-2)
 *   max=1       leave the core clock at what msm's order gives it: the RPM clock's
 *               starting rate, INT_MAX, i.e. the RPM's highest GPU clock
 *   force=1     go on to step 3 even if the GX GDSC reads off
 * Found (16 Dec, kernel #61): the CX/GX GDSCs on, the clocks on, RBBM_HW_VERSION 0x00010011,
 * SP/TP power on at once, at 150 MHz and at the RPM's maximum. The core clock needs its rate
 * set *after* the enable (an RPM clock ignores set_rate while off and starts at INT_MAX).
 * Every SMMU register is a synchronous external abort (ESR 0x96000010): with panic_on_oops 1
 * (our command line) that resets the phone; echo 0 > /proc/sys/kernel/panic_on_oops first.
 * Later (kernel #61): ptbl=1 gets PTBL_SIZE 0x25000 and PTBL_INIT -> 0; then sec_id=18 -> 0
 * (it was -EINVAL without the pool), and the context banks read: CB0 SCTLR 0 (translation
 * off), FSR 0. The global space (glob) still resets the phone at the first read, even then:
 * never use glob. A second PTBL_INIT gets -EINVAL. msm does both now (patch 0031).
 *
 * Clocks are turned off again at the end. Always returns -ENODEV.
 */
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/firmware/qcom/qcom_scm.h>
#include <linux/gfp.h>
#include <linux/io.h>
#include <linux/mm.h>
#include <linux/sizes.h>
#include <linux/module.h>
#include <linux/of.h>

#define MMCC_BASE	0xfd8c0000
#define GPU_BASE	0xfdb00000
#define RBBM_HW_VERSION		(0x000 * 4)
#define RBBM_POWER_CNTL_IP	(0x098 * 4)
#define RBBM_STATUS		(0x191 * 4)
#define RBBM_POWER_STATUS	(0x1b0 * 4)
#define SP_TP_PWR_ON		BIT(20)

static int step = 1, sec_id = -1, force, max, smmu, glob, ptbl;
module_param(glob, int, 0444);
module_param(ptbl, int, 0444);
module_param(smmu, int, 0444);
module_param(max, int, 0444);
module_param(step, int, 0444);
module_param(sec_id, int, 0444);
module_param(force, int, 0444);

static const char * const names[] = { "core", "iface", "rbbmtimer", "mem_iface" };

#define say(fmt, ...) do { pr_info("gpu_probe: " fmt "\n", ##__VA_ARGS__); msleep(300); } while (0)

static int __init gpu_probe_init(void)
{
	struct clk *clk[ARRAY_SIZE(names)] = {};
	bool on[ARRAY_SIZE(names)] = {};
	struct device_node *np = NULL;
	void __iomem *mmcc, *gpu = NULL;
	u32 cx, gx, gxc, reg;
	int i, n = 0, ret, tries;

	mmcc = ioremap(MMCC_BASE, 0x5000);
	if (!mmcc)
		return -ENOMEM;
	cx = readl(mmcc + 0x4034);
	gx = readl(mmcc + 0x4024);
	gxc = readl(mmcc + 0x4028);
	iounmap(mmcc);
	say("1: CX GDSCR %08x (%s), GX GDSCR %08x (%s), GX CXC %08x", cx,
	    cx & BIT(31) ? "on" : "off", gx, gx & BIT(31) ? "on" : "off", gxc);
	if (ptbl) {
		size_t psize = 0;
		struct page *pg;
		phys_addr_t pa;

		ret = qcom_scm_iommu_secure_ptbl_size(0, &psize);
		say("p: IOMMU_SECURE_PTBL_SIZE -> %d, size %zu (%#zx)", ret, psize, psize);
		if (ret || !psize || psize > SZ_8M)
			goto out;
		/* as Windows: 16 KB more, then align the start to 16 KB; never freed */
		pg = alloc_pages(GFP_KERNEL | __GFP_ZERO, get_order(psize + SZ_16K));
		if (!pg) {
			say("p: no memory for %zu bytes", psize);
			goto out;
		}
		pa = ALIGN(page_to_phys(pg), SZ_16K);
		ret = qcom_scm_iommu_secure_ptbl_init(pa, psize, 0);
		say("p: IOMMU_SECURE_PTBL_INIT(%pa, %#zx) -> %d", &pa, psize, ret);
	}
	if (step < 2)
		goto out;

	np = of_find_compatible_node(NULL, NULL, "qcom,adreno");
	if (!np) {
		say("no GPU node");
		goto out;
	}
	for (n = 0; n < ARRAY_SIZE(names); n++) {
		clk[n] = of_clk_get_by_name(np, names[n]);
		if (IS_ERR(clk[n])) {
			say("2: clock %s: %ld", names[n], PTR_ERR(clk[n]));
			clk[n] = NULL;
			goto out;
		}
	}
	ret = clk_set_rate(clk[0], 150000000);
	say("2: core set_rate 150 MHz -> %d, now %lu", ret, clk_get_rate(clk[0]));
	ret = clk_set_rate(clk[2], 19200000);
	say("2: rbbmtimer set_rate -> %d, now %lu", ret, clk_get_rate(clk[2]));
	for (i = 0; i < n; i++) {
		ret = clk_prepare_enable(clk[i]);
		say("2: enable %s -> %d", names[i], ret);
		if (ret)
			goto out;
		on[i] = true;
	}
	/* an RPM clock ignores set_rate while it is off, and starts at INT_MAX */
	if (!max) {
		ret = clk_set_rate(clk[0], 150000000);
		say("2: core set_rate 150 MHz again, now on -> %d, now %lu", ret, clk_get_rate(clk[0]));
	}
	if (sec_id >= 0) {
		ret = qcom_scm_restore_sec_cfg(sec_id, 0);
		say("2: restore_sec_cfg(%d) -> %d", sec_id, ret);
	}
	if (glob) {
		static const u16 gregs[] = { 0x0, 0x20, 0x24, 0x28 };
		void __iomem *g = ioremap(0xfdb10000, 0x1000);

		for (i = 0; i < ARRAY_SIZE(gregs) && i < glob; i++) {
			say("g: reading %#06x", gregs[i]);
			say("g: %#06x = %08x", gregs[i], readl(g + gregs[i]));
		}
		iounmap(g);
	}
	if (smmu) {
		/* one register per line, the Lumia 830's known-good ones first */
		/*
		 * The global space (0xfdb10000) is a fatal bus error from Linux on this phone (even
		 * CR0; ACPI MMU3.XPUE = 1: TrustZone owns it, Windows' driver leaves it alone): the
		 * context banks only. SCTLR, TTBR0, TCR, FSR, FAR of banks 0, 1, 2.
		 */
		static const u16 regs[] = { 0x8000, 0x8058, 0x8020, 0x8030, 0x8060,
			0x9000, 0x9058, 0xa000, 0xa058 };
		void __iomem *g = ioremap(0xfdb10000, 0xb000);

		for (i = 0; i < ARRAY_SIZE(regs) && i < smmu; i++) {
			say("s: reading %#06x", regs[i]);
			say("s: %#06x = %08x", regs[i], readl(g + regs[i]));
		}
		iounmap(g);
	}
	if (step < 3)
		goto out;

	mmcc = ioremap(MMCC_BASE, 0x5000);
	gx = readl(mmcc + 0x4024);
	iounmap(mmcc);
	say("3: GX GDSCR %08x now", gx);
	if (!(gx & BIT(31)) && !force) {
		say("3: GX is off: stop (force=1 to go on)");
		goto out;
	}
	gpu = ioremap(GPU_BASE, 0x1000);
	say("3: reading RBBM_HW_VERSION");
	say("3: HW_VERSION %08x", readl(gpu + RBBM_HW_VERSION));
	say("3: STATUS %08x POWER_STATUS %08x POWER_CNTL_IP %08x", readl(gpu + RBBM_STATUS),
	    readl(gpu + RBBM_POWER_STATUS), readl(gpu + RBBM_POWER_CNTL_IP));
	if (step < 4)
		goto out;

	say("4: writing POWER_CNTL_IP = 0x778000");
	writel(0x778000, gpu + RBBM_POWER_CNTL_IP);
	for (tries = 2000; tries; tries--) {
		udelay(5);
		reg = readl(gpu + RBBM_POWER_STATUS);
		if (reg & SP_TP_PWR_ON)
			break;
	}
	say("4: POWER_STATUS %08x after %d us: SP/TP %s", reg, (2000 - tries) * 5,
	    tries ? "on" : "NOT on");

out:
	if (gpu)
		iounmap(gpu);
	for (i = ARRAY_SIZE(names) - 1; i >= 0; i--) {
		if (!clk[i])
			continue;
		if (on[i])
			clk_disable_unprepare(clk[i]);
		clk_put(clk[i]);
	}
	of_node_put(np);
	pr_info("gpu_probe: done\n");
	return 0;
}
module_init(gpu_probe_init);
static void __exit gpu_probe_exit(void) {}
module_exit(gpu_probe_exit);

MODULE_DESCRIPTION("Power the Adreno 430 up by hand, step by step");
MODULE_LICENSE("GPL");
