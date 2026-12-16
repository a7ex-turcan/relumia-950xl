// SPDX-License-Identifier: GPL-2.0
/*
 * mdss_hold: display bring-up helper for the Lumia 950 XL (MSM8994), issue #9.
 *
 * UEFI leaves the display subsystem running: the MDSS clocks on, MDSS_GDSC on,
 * and mmpll0 (the MDP core clock's PLL) voted on through the same APCS vote bit
 * Linux uses. Linux starts with all of these at an enable count of 0, so the
 * first runtime suspend in msm really turns them off, and on this board that
 * hangs the bus (see docs/log.md, 16 Dec). Until msm's power management works
 * here, this module takes one enable on each of those clocks while they are
 * still running and keeps the MDSS device runtime-active, so nothing UEFI left
 * on is ever switched off underneath the display. Unloading gives it all back.
 *
 * Bring-up scaffolding only: insmod it before msm.ko, rmmod it after msm.
 */
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <dt-bindings/clock/qcom,mmcc-msm8994.h>

#define MMSS_CC_BASE	0xfd8c0000
#define MMPLL0_MODE	0x000
#define MMSS_PLL_VOTE	0x100

static const struct {
	unsigned int id;
	const char *name;
} hold[] = {
	{ MDSS_AHB_CLK,		"mdss_ahb_clk" },
	{ MDSS_AXI_CLK,		"mdss_axi_clk" },
	{ MDSS_VSYNC_CLK,	"mdss_vsync_clk" },
	{ MMSS_MISC_AHB_CLK,	"mmss_misc_ahb_clk" },
	{ MDSS_MDP_CLK,		"mdss_mdp_clk" },	/* last: votes mmpll0 */
};

static struct clk *clks[ARRAY_SIZE(hold)];
static struct device *mdss_dev;

static void log_mmpll0(const char *when)
{
	void __iomem *cc = ioremap(MMSS_CC_BASE, 0x200);

	if (!cc)
		return;
	pr_info("mdss_hold: %s: MMPLL0_MODE %08x, PLL vote %08x\n", when,
		readl(cc + MMPLL0_MODE), readl(cc + MMSS_PLL_VOTE));
	iounmap(cc);
}

static void mdss_hold_release(void)
{
	int i;

	if (mdss_dev) {
		pm_runtime_allow(mdss_dev);
		put_device(mdss_dev);
		mdss_dev = NULL;
	}
	for (i = ARRAY_SIZE(hold) - 1; i >= 0; i--) {
		if (IS_ERR_OR_NULL(clks[i]))
			continue;
		clk_disable_unprepare(clks[i]);
		clk_put(clks[i]);
		clks[i] = NULL;
	}
}

static int __init mdss_hold_init(void)
{
	struct of_phandle_args args = { .args_count = 1 };
	struct platform_device *pdev;
	struct device_node *np;
	int i, try, ret;

	np = of_find_compatible_node(NULL, NULL, "qcom,mmcc-msm8994");
	if (!np)
		return -ENODEV;
	args.np = np;

	log_mmpll0("before");
	for (i = 0; i < ARRAY_SIZE(hold); i++) {
		args.args[0] = hold[i].id;
		clks[i] = of_clk_get_from_provider(&args);
		if (IS_ERR(clks[i])) {
			ret = PTR_ERR(clks[i]);
			pr_err("mdss_hold: %s: get failed: %d\n", hold[i].name, ret);
			goto fail;
		}
		/* mmpll0's FSM vote once timed out on this board: retry it */
		for (try = 0; try < 5; try++) {
			ret = clk_prepare_enable(clks[i]);
			if (ret != -ETIMEDOUT)
				break;
			msleep(2);
		}
		if (ret) {
			pr_err("mdss_hold: %s: enable failed: %d\n", hold[i].name, ret);
			clk_put(clks[i]);
			clks[i] = NULL;
			goto fail;
		}
		pr_info("mdss_hold: holding %s (%lu Hz)%s\n", hold[i].name,
			clk_get_rate(clks[i]), try ? " after retries" : "");
	}
	log_mmpll0("after");

	np = of_find_compatible_node(NULL, NULL, "qcom,mdss");
	pdev = np ? of_find_device_by_node(np) : NULL;
	of_node_put(np);
	if (!pdev) {
		pr_err("mdss_hold: no MDSS device\n");
		ret = -ENODEV;
		goto fail;
	}
	mdss_dev = &pdev->dev;
	pm_runtime_forbid(mdss_dev);
	pr_info("mdss_hold: %s kept runtime-active\n", dev_name(mdss_dev));
	of_node_put(args.np);
	return 0;

fail:
	of_node_put(args.np);
	mdss_hold_release();
	return ret;
}

static void __exit mdss_hold_exit(void)
{
	mdss_hold_release();
	log_mmpll0("released");
}

module_init(mdss_hold_init);
module_exit(mdss_hold_exit);
MODULE_DESCRIPTION("Lumia 950 XL display bring-up: hold the MDSS state UEFI left on");
MODULE_LICENSE("GPL");
