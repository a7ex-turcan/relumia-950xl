// SPDX-License-Identifier: GPL-2.0
/*
 * tz_irqmon: watch TrustZone's secure-interrupt counters and log every change (#44).
 *
 * TrustZone's diag area (magic "tzda", version 5.0) sits in IMEM at 0xfe87b000 (the pointer at
 * shared IMEM 0xfe87f720, ACPI CDI's TZ_LOG). Its table at +0x230 has 32 entries of 88 bytes:
 * u16 flags, u8 avail, u8 spare, u32 irq, char desc[16], u64 count[8 CPUs]; on this phone they
 * name the xPU violation SPIs (227, 228), the watchdogs (36, 213), the RPM (206, 269), the LPASS
 * (191) and others. The release TZ keeps no text log, but it counts these.
 *
 * An hrtimer reads the counters every `period_us` and logs each change at KERN_EMERG, so it
 * goes out on the console and the kernel log stream (tools/kmsg_stream.py) at once: if TZ takes
 * an xPU or RPM interrupt just before it resets the phone, the line may reach the PC first.
 * TZ clears the area at boot, so nothing of it survives a reset.
 *
 *   insmod tz_irqmon.ko [period_us=1000] [quiet_irq=213]
 */
#include <linux/hrtimer.h>
#include <linux/io.h>
#include <linux/module.h>

#define TZDIAG_BASE	0xfe87b000
#define TZDIAG_SIZE	0x2000
#define TZDIAG_MAGIC	0x747a6461	/* "adzt" */
#define INT_OFF		0x230
#define INT_NUM		32
#define INT_SIZE	88
#define NCPU		8

static unsigned int period_us = 1000;
module_param(period_us, uint, 0444);
static int quiet_irq = 213;	/* TZ's periodic watchdog-pet SPI: logged only every 32nd change */
module_param(quiet_irq, int, 0444);

static void __iomem *diag;
static struct hrtimer timer;
static u64 last[INT_NUM][NCPU];
static u32 irqs[INT_NUM];
static char descs[INT_NUM][17];
static unsigned int nint, quiet_seen;

static u64 rd64(unsigned int off)
{
	return readl_relaxed(diag + off) | (u64)readl_relaxed(diag + off + 4) << 32;
}

static enum hrtimer_restart tz_irqmon_tick(struct hrtimer *t)
{
	unsigned int i, c;

	for (i = 0; i < nint; i++) {
		for (c = 0; c < NCPU; c++) {
			u64 v = rd64(INT_OFF + i * INT_SIZE + 24 + c * 8);

			if (v == last[i][c])
				continue;
			if (irqs[i] != quiet_irq || !(quiet_seen++ & 31))
				pr_emerg("tz_irqmon: irq %u %s cpu%u %llu -> %llu\n", irqs[i], descs[i], c,
					 last[i][c], v);
			last[i][c] = v;
		}
	}
	hrtimer_forward_now(t, ns_to_ktime((u64)period_us * NSEC_PER_USEC));
	return HRTIMER_RESTART;
}

static int __init tz_irqmon_init(void)
{
	unsigned int i, c;

	diag = ioremap(TZDIAG_BASE, TZDIAG_SIZE);
	if (!diag)
		return -ENOMEM;
	if (readl_relaxed(diag) != TZDIAG_MAGIC) {
		pr_err("tz_irqmon: no TZ diag magic at %#x\n", TZDIAG_BASE);
		iounmap(diag);
		return -ENODEV;
	}
	for (i = 0; i < INT_NUM; i++) {
		unsigned int o = INT_OFF + i * INT_SIZE;

		irqs[i] = readl_relaxed(diag + o + 4);
		memcpy_fromio(descs[i], diag + o + 8, 16);
		descs[i][16] = 0;
		if (!irqs[i] && !descs[i][0])
			break;
		for (c = 0; c < NCPU; c++)
			last[i][c] = rd64(o + 24 + c * 8);
		pr_info("tz_irqmon: %2u irq %3u %-16s %llu %llu %llu %llu %llu %llu %llu %llu\n", i,
			irqs[i], descs[i], last[i][0], last[i][1], last[i][2], last[i][3], last[i][4],
			last[i][5], last[i][6], last[i][7]);
	}
	nint = i;
	hrtimer_init(&timer, CLOCK_MONOTONIC, HRTIMER_MODE_REL_PINNED);
	timer.function = tz_irqmon_tick;
	hrtimer_start(&timer, ns_to_ktime((u64)period_us * NSEC_PER_USEC), HRTIMER_MODE_REL_PINNED);
	pr_info("tz_irqmon: watching %u counters every %u us\n", nint, period_us);
	return 0;
}

static void __exit tz_irqmon_exit(void)
{
	hrtimer_cancel(&timer);
	iounmap(diag);
}

module_init(tz_irqmon_init);
module_exit(tz_irqmon_exit);
MODULE_DESCRIPTION("Log changes of TrustZone's secure-interrupt counters (relumia-950xl #44)");
MODULE_LICENSE("GPL");
