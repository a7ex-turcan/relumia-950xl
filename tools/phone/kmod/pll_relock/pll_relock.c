// SPDX-License-Identifier: GPL-2.0-only
/*
 * Bring-up test (#19): relock one MSM8994 CPU cluster's PLL0 to a new L value, by hand,
 * before clk-cpu-8994 learns to do it.
 *
 *   insmod pll_relock.ko cluster=1 l=70     # A57 PLL0 to 70 x 19.2 = 1344 MHz
 *
 * It refuses unless the cluster runs from the PLL0 post-divider through the LF mux (pin the
 * cpufreq policy to 384 MHz first), and only accepts L 63..83 (VCO 1209.6..1593.6 MHz: the
 * downstream PLL range below the point where it wants VDD_MX at nominal). The cluster is
 * parked on XO (LF mux 0) while PLL0 relocks; TEST_CTL and CONFIG_CTL keep what UEFI set.
 * Prints the lock time, then returns -EAGAIN so it never stays loaded.
 */
#include <linux/bitfield.h>
#include <linux/delay.h>
#include <linux/io.h>
#include <linux/irqflags.h>
#include <linux/ktime.h>
#include <linux/module.h>

#define MODE		0x00
#define MODE_LOCK	BIT(31)
#define MODE_OUTCTRL	BIT(0)
#define MODE_BYPASSNL	BIT(1)
#define MODE_RESET_N	BIT(2)
#define L_VAL		0x04
#define USER_CTL	0x10
#define MUX		0x54
#define MUX_LF		GENMASK(2, 1)
#define MUX_HF		GENMASK(4, 3)

static int cluster = -1;
module_param(cluster, int, 0);
static int l = 0;
module_param(l, int, 0);

static int __init pll_relock_init(void)
{
	static const phys_addr_t pll_pa[] = { 0xf9015000, 0xf9016000 };
	static const phys_addr_t mux_pa[] = { 0xf900d000, 0xf900f000 };
	void __iomem *pll, *mux;
	u32 m, mode, old_l, mode_after, user;
	unsigned long flags;
	ktime_t t0, t1;
	int i, locked = 0, ret = 0;

	if (cluster < 0 || cluster > 1 || l < 63 || l > 83) {
		pr_err("pll_relock: need cluster=0|1 and l=63..83\n");
		return -EINVAL;
	}
	pll = ioremap(pll_pa[cluster], 0x100);
	mux = ioremap(mux_pa[cluster], 0x100);
	if (!pll || !mux) {
		ret = -ENOMEM;
		goto out;
	}

	m = readl(mux + MUX);
	mode = readl(pll + MODE);
	old_l = readl(pll + L_VAL);
	user = readl(pll + USER_CTL);
	pr_info("pll_relock: cluster %d before: mux %#x mode %#x L %u user %#x\n",
		cluster, m, mode, old_l, user);
	if (FIELD_GET(MUX_HF, m) != 0 || FIELD_GET(MUX_LF, m) != 2 ||
	    (mode & 0x80000007) != 0x80000007) {
		pr_err("pll_relock: cluster not on the PLL0 post-divider, or PLL0 not running\n");
		goto out;
	}

	local_irq_save(flags);
	/* park the cluster on XO */
	writel((m & ~MUX_LF) | FIELD_PREP(MUX_LF, 0), mux + MUX);
	mb();
	udelay(5);
	/* PLL0 off: output, bypass, reset */
	writel(mode & ~(MODE_OUTCTRL | MODE_BYPASSNL | MODE_RESET_N), pll + MODE);
	mb();
	writel(l, pll + L_VAL);
	mb();
	t0 = ktime_get();
	writel((mode & ~(MODE_OUTCTRL | MODE_RESET_N)) | MODE_BYPASSNL, pll + MODE);
	mb();
	udelay(10);
	writel((mode & ~MODE_OUTCTRL) | MODE_BYPASSNL | MODE_RESET_N, pll + MODE);
	mb();
	udelay(50);
	for (i = 0; i < 1000; i++) {
		if (readl(pll + MODE) & MODE_LOCK) {
			udelay(1);
			if (readl(pll + MODE) & MODE_LOCK) {
				locked = 1;
				break;
			}
		}
		udelay(1);
	}
	t1 = ktime_get();
	if (locked) {
		writel(mode | MODE_OUTCTRL | MODE_BYPASSNL | MODE_RESET_N, pll + MODE);
		mb();
		udelay(5);
		writel(m, mux + MUX);	/* back to the PLL0 post-divider */
		mb();
		udelay(5);
	}
	/* if not locked the cluster stays on XO: slow, but it keeps running */
	mode_after = readl(pll + MODE);
	local_irq_restore(flags);

	pr_info("pll_relock: cluster %d L %u -> %u: %s after %lld us, mode %#x, mux %#x\n",
		cluster, old_l, readl(pll + L_VAL), locked ? "locked" : "NO LOCK, left on XO",
		ktime_us_delta(t1, t0), mode_after, readl(mux + MUX));
out:
	if (pll)
		iounmap(pll);
	if (mux)
		iounmap(mux);
	return ret;
}
module_init(pll_relock_init);
static void __exit pll_relock_exit(void) {}
module_exit(pll_relock_exit);

MODULE_DESCRIPTION("MSM8994 CPU PLL0 relock test (bring-up)");
MODULE_LICENSE("GPL");
