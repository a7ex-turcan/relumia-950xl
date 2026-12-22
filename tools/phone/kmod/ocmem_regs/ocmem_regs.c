// SPDX-License-Identifier: GPL-2.0
/*
 * ocmem_regs: read OCMEM's control registers, and optionally try the
 * non-secure way of giving the GPU its GMEM (cityman, #9).
 *
 * TrustZone refuses every OCMEM lock call on this phone (-EIO, any client,
 * size or mode), and Windows' OCMEM driver maps the control registers
 * itself. Does HLOS own them here, as in downstream's MSM_OCMEM_NONSECURE?
 *
 *   mpu_end=<bytes>  write GFX_MPU_START = 0, GFX_MPU_END = mpu_end, read back
 *   mode=<v>         write REGION_MODE_CTL, read back
 *   clocks=1         turn OCMEM's clocks on itself (from its DT node), so it can run
 *                    without ocmem.ko, i.e. without TZ's restore_sec_cfg(OCMEM)
 *
 * Without clocks=1, load only with ocmem.ko loaded: its clocks must be on.
 * Found (16 Dec), after ocmem.ko's probe: HW_VERSION 0x10060000, PROFILE 0x00022008, regions
 * 0-2 CORE_ON, region 3 off, REGION_MODE_CTL 0, graphics MPU 0-0. Writing the graphics MPU
 * window resets the phone. With clocks=1 and no ocmem.ko (so no restore_sec_cfg(OCMEM)), even
 * the first read resets it.
 *
 * Always returns -ENODEV, so it can be insmod-ed again at once.
 */
#include <linux/clk.h>
#include <linux/io.h>
#include <linux/of.h>
#include <linux/module.h>

#define OCMEM_BASE		0xfdd00000
#define HW_VERS			0x0000
#define HW_PROFILE		0x0004
#define GEN_STATUS		0x000c
#define PSGSC_STATUS		0x0038
#define PSGSC_CTL(i)		(0x003c + 4 * (i))
#define REGION_MODE_CTL		0x1000
#define GFX_MPU_START		0x1004
#define GFX_MPU_END		0x1008

static int mpu_end = -1, mode = -1, clocks;
module_param(clocks, int, 0444);
module_param(mpu_end, int, 0444);
module_param(mode, int, 0444);

static void dump(void __iomem *b, const char *when)
{
	pr_info("ocmem_regs %s: vers %08x profile %08x gen %08x psgsc_status %08x ctl %08x %08x %08x %08x mode %08x mpu %08x-%08x\n",
		when, readl(b + HW_VERS), readl(b + HW_PROFILE), readl(b + GEN_STATUS),
		readl(b + PSGSC_STATUS), readl(b + PSGSC_CTL(0)), readl(b + PSGSC_CTL(1)),
		readl(b + PSGSC_CTL(2)), readl(b + PSGSC_CTL(3)), readl(b + REGION_MODE_CTL),
		readl(b + GFX_MPU_START), readl(b + GFX_MPU_END));
}

static int __init ocmem_regs_init(void)
{
	struct clk *clk[2] = {};
	void __iomem *b;
	int i;

	if (clocks) {
		struct device_node *np = of_find_compatible_node(NULL, NULL, "qcom,msm8974-ocmem");

		for (i = 0; np && i < 2; i++) {
			clk[i] = of_clk_get(np, i);
			if (IS_ERR(clk[i]) || clk_prepare_enable(clk[i])) {
				pr_err("ocmem_regs: clock %d failed\n", i);
				clk[i] = NULL;
				break;
			}
		}
		of_node_put(np);
		if (!clk[0] || !clk[1])
			goto out;
	}
	b = ioremap(OCMEM_BASE, 0x2000);
	if (!b)
		goto out;
	dump(b, "now");
	if (mode >= 0) {
		writel(mode, b + REGION_MODE_CTL);
		mb();
	}
	if (mpu_end >= 0) {
		writel(0, b + GFX_MPU_START);
		writel(mpu_end, b + GFX_MPU_END);
		mb();
	}
	if (mode >= 0 || mpu_end >= 0)
		dump(b, "after");
	iounmap(b);
out:
	for (i = 1; i >= 0; i--)
		if (clk[i]) {
			clk_disable_unprepare(clk[i]);
			clk_put(clk[i]);
		}
	return 0;
}
module_init(ocmem_regs_init);
static void __exit ocmem_regs_exit(void) {}
module_exit(ocmem_regs_exit);

MODULE_DESCRIPTION("Read and try OCMEM's control registers");
MODULE_LICENSE("GPL");
