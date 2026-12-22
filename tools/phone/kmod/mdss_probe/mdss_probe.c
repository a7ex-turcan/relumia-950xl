// SPDX-License-Identifier: GPL-2.0
/*
 * mdss_probe: display power experiments for the Lumia 950 XL (MSM8994), issue #9.
 * Diagnostic only. It touches only always-on MMSS clock controller registers
 * unless check_ver or quiesce ask for MDSS ones, which hang the bus when the
 * MDSS is unpowered, unclocked, or power-cycled without sec_cfg.
 *
 * What it found (16 Dec, docs/log.md): mmpll0's FSM needs 720-790 us to
 * come back after a vote drop (patch 0023). After any MDSS_GDSC power cycle,
 * MDSS register reads hang until TrustZone restores its MDSS access
 * configuration with scm_restore_sec_cfg(1, 0) (patch 0024). Gating the
 * clocks, ARES pulses and quiescing UEFI's display do not help.
 *
 *  pll_cycles=N   drop and restore the APCS vote for mmpll0 N times and time
 *                 how long the FSM takes to clear and set ACTIVE (and LOCK_DET)
 *  gdsc_cycles=N  collapse and restore MDSS_GDSC N times by hand, the way
 *                 drivers/clk/qcom/gdsc.c does it, logging each step
 *  quick_cycles=N the same, but power the GDSC back on right after it reports off,
 *                 as genpd does when a suspend is followed at once by a resume
 *  check_ver      after each cycle read MDSS HW_VERSION (an MDSS register: this
 *                 is the access that hangs if the cycle left MDSS broken)
 *  gate_dsi       before the cycles, switch off the DSI byte/pixel/escape branches
 *                 UEFI left on (their source, the DSI PLL, dies with the GDSC)
 *  ares           after each power-up, pulse the async reset (CBCR bit 2) of the
 *                 MDP, AHB and AXI branches the way the phone's ACPI tables do it
 *                 (PEP PSTATE_SET 0: assert mdp, ahb, axi; delay; release axi, ahb, mdp)
 *  quiesce        first stop what UEFI left running: auto-refresh off on all four
 *                 pingpongs, let the last frame finish, then halt the VBIF AXI port
 *                 and wait for it to go idle (downstream mdss_mdp_vbif_axi_halt)
 *  clk_order      in the slow cycles switch the MDSS branches off before the
 *                 collapse and on again after the power-up (the driver order),
 *                 instead of leaving UEFI's clocks running through it
 *  sec_cfg        after each power-up ask TrustZone to restore the MDSS secure
 *                 configuration (scm_restore_sec_cfg(SEC_DEVICE_MDSS = 1, 0)), as the
 *                 downstream MSM8994 driver does from its GDSC enable notifier
 *  settle_ms      pause after each step so the log gets out before the next one
 */
#include <linux/delay.h>
#include <linux/firmware/qcom/qcom_scm.h>
#include <linux/io.h>
#include <linux/irqflags.h>
#include <linux/ktime.h>
#include <linux/module.h>

#define MMSS_CC_BASE	0xfd8c0000
#define MMPLL0_MODE	0x0000
#define PLL_VOTE	0x0100
#define MDSS_GDSCR	0x2304
#define AHB_CBCR	0x2308
#define AXI_CBCR	0x2310
#define MDP_CBCR	0x231c
#define PWR_ON		BIT(31)
#define SW_COLLAPSE	BIT(0)
#define MEM_ON		(BIT(14) | BIT(13))
#define ACTIVE		BIT(30)
#define LOCK_DET	BIT(31)
/* the MDSS interrupt, GIC SPI 83 = INTID 115: GICD word 3, bit 19 */
#define GICD_BASE	0xf9000000
#define GICD_ISENABLER3	0x10c
#define GICD_ISPENDR3	0x20c
#define GICD_ISACTIVER3	0x30c
#define MDSS_IRQ_BIT	BIT(19)

static unsigned int pll_cycles, gdsc_cycles, quick_cycles, settle_ms = 300;
static bool check_ver, gate_dsi, ares, quiesce, clk_order, sec_cfg;
module_param(sec_cfg, bool, 0444);
module_param(clk_order, bool, 0444);
module_param(quiesce, bool, 0444);
module_param(ares, bool, 0444);
module_param(gate_dsi, bool, 0444);
module_param(pll_cycles, uint, 0444);
module_param(quick_cycles, uint, 0444);
module_param(check_ver, bool, 0444);
module_param(gdsc_cycles, uint, 0444);
module_param(settle_ms, uint, 0444);

static void __iomem *cc, *gicd;

static void show(const char *step)
{
	pr_info("mdss_probe: %s: GDSCR %08x AHB %08x AXI %08x MDP %08x PLL0 %08x vote %08x; MDSS irq pending %d enabled %d active %d\n",
		step, readl(cc + MDSS_GDSCR), readl(cc + AHB_CBCR), readl(cc + AXI_CBCR),
		readl(cc + MDP_CBCR), readl(cc + MMPLL0_MODE), readl(cc + PLL_VOTE),
		!!(readl(gicd + GICD_ISPENDR3) & MDSS_IRQ_BIT),
		!!(readl(gicd + GICD_ISENABLER3) & MDSS_IRQ_BIT),
		!!(readl(gicd + GICD_ISACTIVER3) & MDSS_IRQ_BIT));
	msleep(settle_ms);
}

/* microseconds until (MODE & mask) == want, or -1 after limit_us */
static long wait_mode(u32 mask, u32 want, long limit_us)
{
	ktime_t t0 = ktime_get();
	long us;

	do {
		if ((readl(cc + MMPLL0_MODE) & mask) == want)
			return ktime_us_delta(ktime_get(), t0);
		us = ktime_us_delta(ktime_get(), t0);
	} while (us < limit_us);
	return -1;
}

static void pll_test(void)
{
	unsigned long flags;
	long off, on, lock;
	u32 vote;
	int i;

	for (i = 0; i < pll_cycles; i++) {
		local_irq_save(flags);
		vote = readl(cc + PLL_VOTE);
		writel(vote & ~BIT(0), cc + PLL_VOTE);
		off = wait_mode(ACTIVE, 0, 5000);
		writel(vote | BIT(0), cc + PLL_VOTE);
		on = wait_mode(ACTIVE, ACTIVE, 20000);
		lock = wait_mode(LOCK_DET, LOCK_DET, 20000);
		local_irq_restore(flags);
		pr_info("mdss_probe: mmpll0 vote cycle %d: ACTIVE clear after %ld us, set again after %ld us, LOCK_DET after %ld us more\n",
			i, off, on, lock);
		msleep(settle_ms);
	}
}

static int poll_pwr(bool on)
{
	ktime_t t0 = ktime_get();

	while (ktime_us_delta(ktime_get(), t0) < 500)
		if (!!(readl(cc + MDSS_GDSCR) & PWR_ON) == on)
			return ktime_us_delta(ktime_get(), t0);
	return -1;
}

static const struct { u32 off; const char *name; } cbcr[] = {
	{ 0x2308, "ahb" }, { 0x2310, "axi" }, { 0x231c, "mdp" }, { 0x2328, "vsync" },
	{ 0x233c, "byte0" }, { 0x2340, "byte1" }, { 0x2314, "pclk0" }, { 0x2318, "pclk1" },
	{ 0x2344, "esc0" }, { 0x2348, "esc1" }, { 0x502c, "misc_ahb" },
};

static void show_cbcrs(const char *when)
{
	char buf[256];
	int i, n = 0;

	for (i = 0; i < ARRAY_SIZE(cbcr); i++)
		n += scnprintf(buf + n, sizeof(buf) - n, " %s %08x", cbcr[i].name,
			       readl(cc + cbcr[i].off));
	pr_info("mdss_probe: %s:%s\n", when, buf);
	msleep(settle_ms);
}

static void dump_block(const char *when)
{
	char buf[400];
	int off, n = 0;

	for (off = 0x2300; off < 0x2360; off += 4)
		n += scnprintf(buf + n, sizeof(buf) - n, " %03x:%08x", off & 0xfff,
			       readl(cc + off));
	pr_info("mdss_probe: %s MMCC 0x2300..:%s\n", when, buf);
	msleep(settle_ms);
}

static void gate_dsi_clocks(void)
{
	int i;

	for (i = 4; i < 10; i++)	/* byte0 .. esc1 */
		writel(readl(cc + cbcr[i].off) & ~BIT(0), cc + cbcr[i].off);
	udelay(10);
	show_cbcrs("DSI branches gated");
}

#define CLK_ARES	BIT(2)

static void ares_pulse(void)
{
	static const u32 order[] = { MDP_CBCR, AHB_CBCR, AXI_CBCR };
	int i;

	if (!ares)
		return;
	for (i = 0; i < ARRAY_SIZE(order); i++)
		writel(readl(cc + order[i]) | CLK_ARES, cc + order[i]);
	udelay(100);
	for (i = ARRAY_SIZE(order) - 1; i >= 0; i--)
		writel(readl(cc + order[i]) & ~CLK_ARES, cc + order[i]);
	udelay(100);
	show_cbcrs("after ARES pulse");
}

#define PP_BASE			0xfd971000	/* PP0; PP1..3 every 0x800 */
#define PP_AUTOREFRESH_CONFIG	0x030
#define VBIF_BASE		0xfd9c8000
#define VBIF_AXI_HALT_CTRL0	0x208
#define VBIF_AXI_HALT_CTRL1	0x20c

static void quiesce_uefi(void)
{
	void __iomem *pp = ioremap(PP_BASE, 0x2000);
	void __iomem *vbif = ioremap(VBIF_BASE, 0x1000);
	ktime_t t0;
	u32 v;
	int i;

	if (!pp || !vbif)
		goto out;
	for (i = 0; i < 4; i++) {
		v = readl(pp + 0x800 * i + PP_AUTOREFRESH_CONFIG);
		pr_info("mdss_probe: PP%d AUTOREFRESH_CONFIG %08x -> 0\n", i, v);
		writel(0, pp + 0x800 * i + PP_AUTOREFRESH_CONFIG);
	}
	msleep(100);	/* let a frame in flight finish */
	v = readl(vbif + VBIF_AXI_HALT_CTRL1);
	pr_info("mdss_probe: VBIF AXI_HALT_CTRL1 %08x before the halt\n", v);
	writel(1, vbif + VBIF_AXI_HALT_CTRL0);
	t0 = ktime_get();
	do {
		v = readl(vbif + VBIF_AXI_HALT_CTRL1);
		if (v & BIT(4))
			break;
	} while (ktime_us_delta(ktime_get(), t0) < 16000);
	pr_info("mdss_probe: VBIF AXI halt: CTRL1 %08x after %lld us\n", v,
		ktime_us_delta(ktime_get(), t0));
	writel(0, vbif + VBIF_AXI_HALT_CTRL0);
	msleep(settle_ms);
out:
	if (vbif)
		iounmap(vbif);
	if (pp)
		iounmap(pp);
}

static void restore_sec(void)
{
	int ret;

	if (!sec_cfg)
		return;
	ret = qcom_scm_restore_sec_cfg(1, 0);
	pr_info("mdss_probe: scm_restore_sec_cfg(MDSS): %d\n", ret);
	msleep(settle_ms);
}

static void check_mdss(const char *when)
{
	void __iomem *mdss;

	if (!check_ver)
		return;
	pr_info("mdss_probe: %s: reading MDSS HW_VERSION...\n", when);
	msleep(settle_ms);
	mdss = ioremap(0xfd900000, 0x100);
	if (!mdss)
		return;
	pr_info("mdss_probe: %s: MDSS HW_VERSION %08x\n", when, readl(mdss));
	iounmap(mdss);
	msleep(settle_ms);
}

static void gdsc_off(void)
{
	writel(readl(cc + AXI_CBCR) & ~MEM_ON, cc + AXI_CBCR);
	writel(readl(cc + MDP_CBCR) & ~MEM_ON, cc + MDP_CBCR);
	writel(readl(cc + MDSS_GDSCR) | SW_COLLAPSE, cc + MDSS_GDSCR);
}

static void gdsc_on(void)
{
	writel(readl(cc + MDSS_GDSCR) & ~SW_COLLAPSE, cc + MDSS_GDSCR);
}

static void gdsc_mem_on(void)
{
	writel(readl(cc + AXI_CBCR) | MEM_ON, cc + AXI_CBCR);
	writel(readl(cc + MDP_CBCR) | MEM_ON, cc + MDP_CBCR);
	udelay(1);
}

static void quick_test(void)
{
	unsigned long flags;
	int i, off, on;

	for (i = 0; i < quick_cycles; i++) {
		show("before quick cycle");
		local_irq_save(flags);
		gdsc_off();
		off = poll_pwr(false);
		gdsc_on();
		on = poll_pwr(true);
		gdsc_mem_on();
		local_irq_restore(flags);
		pr_info("mdss_probe: quick cycle %d: off after %d us, on again after %d us\n",
			i, off, on);
		show("after quick cycle");
		ares_pulse();
		check_mdss("after quick cycle");
	}
}

/* ahb, axi, mdp, vsync, byte0..esc1: everything in the MDSS domain */
static const int domain_clks[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9 };

static void branches(bool on)
{
	ktime_t t0;
	int i, j;

	for (j = 0; j < ARRAY_SIZE(domain_clks); j++) {
		i = on ? domain_clks[j] : domain_clks[ARRAY_SIZE(domain_clks) - 1 - j];
		if (on && i >= 4)
			continue;	/* DSI branches have no source until a PLL runs */
		if (on)
			writel(readl(cc + cbcr[i].off) | BIT(0), cc + cbcr[i].off);
		else
			writel(readl(cc + cbcr[i].off) & ~BIT(0), cc + cbcr[i].off);
		t0 = ktime_get();
		while (ktime_us_delta(ktime_get(), t0) < 200 &&
		       !!(readl(cc + cbcr[i].off) & BIT(31)) == on)
			;
	}
	show_cbcrs(on ? "branches on" : "branches off");
}

static void gdsc_test(void)
{
	int i, us;

	for (i = 0; i < gdsc_cycles; i++) {
		show("before collapse");
		if (clk_order)
			branches(false);
		writel(readl(cc + AXI_CBCR) & ~MEM_ON, cc + AXI_CBCR);
		writel(readl(cc + MDP_CBCR) & ~MEM_ON, cc + MDP_CBCR);
		writel(readl(cc + MDSS_GDSCR) | SW_COLLAPSE, cc + MDSS_GDSCR);
		us = poll_pwr(false);
		pr_info("mdss_probe: cycle %d: GDSC off after %d us\n", i, us);
		show("collapsed");
		writel(readl(cc + MDSS_GDSCR) & ~SW_COLLAPSE, cc + MDSS_GDSCR);
		us = poll_pwr(true);
		writel(readl(cc + AXI_CBCR) | MEM_ON, cc + AXI_CBCR);
		writel(readl(cc + MDP_CBCR) | MEM_ON, cc + MDP_CBCR);
		udelay(1);
		pr_info("mdss_probe: cycle %d: GDSC on after %d us\n", i, us);
		if (clk_order)
			branches(true);
		show("restored");
		show_cbcrs("restored");
		dump_block("restored");
		restore_sec();
		ares_pulse();
		check_mdss("after slow cycle");
	}
}

static int __init mdss_probe_init(void)
{
	cc = ioremap(MMSS_CC_BASE, 0x6000);
	gicd = ioremap(GICD_BASE, 0x1000);
	if (!cc || !gicd)
		return -ENOMEM;
	show("start");
	show_cbcrs("start");
	dump_block("start");
	check_mdss("start");
	if (quiesce)
		quiesce_uefi();
	if (gate_dsi)
		gate_dsi_clocks();
	pll_test();
	gdsc_test();
	quick_test();
	show("end");
	iounmap(gicd);
	iounmap(cc);
	return 0;	/* nothing to keep loaded */
}

module_init(mdss_probe_init);
static void __exit mdss_probe_exit(void) {}
module_exit(mdss_probe_exit);
MODULE_DESCRIPTION("Lumia 950 XL display power experiments (diagnostic)");
MODULE_LICENSE("GPL");
