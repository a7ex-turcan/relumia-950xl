// SPDX-License-Identifier: GPL-2.0
/*
 * smmu_probe: program a context bank of the GPU's SMMU by hand, one step at a time (cityman, #9).
 *
 * With qcom_iommu driving the GPU's SMMU (patch 0035, kernel #65), msm's first attach reset
 * the phone with nothing in the log. This repeats qcom_iommu's attach steps one by one,
 * printing and pausing after each, so the kernel log stream gets the last good step out.
 *
 * Run with msm NOT loaded, after session-up and the VDD_GFX vote (rpm_probe s2_corn=4
 * s2_en=1), and with "echo 0 > /proc/sys/kernel/panic_on_oops" so that a synchronous external
 * abort is an oops instead of a reset:
 *   step=1  pm_runtime_resume_and_get() on the qcom-iommu device: the GX domain, its clocks,
 *           restore_sec_cfg(sec id, 0) (patch 0035's resume); read SCTLR/TCR/TTBR0/FSR of
 *           banks 0 and 1 (32-bit reads)
 *   step=2  + restore_sec_cfg(sec id, cb), as qcom_iommu's first attach of bank cb
 *   step=3  + bank cb: SCTLR = 0
 *   step=4  + FAR = 0, FSR = all faults (clear)
 *   step=5  + TTBR0 = a test value: 64-bit store with wide=1 (qcom_iommu's writeq), else two
 *           32-bit stores (low, high)
 *   step=6  + TTBR1 = 0, the same way
 *   step=7  + TCR2, TCR (EAE), MAIR0/1: what io-pgtable's ARM_32_LPAE_S1 gives (ias 32, oas 40)
 *   step=8  + SCTLR as qcom_iommu sets it (translation on), read back, then SCTLR = 0 again
 *   ats=<iova>  instead: with the SMMU resumed (banks restored), print banks 0-1's fault
 *           registers, the GPU domain's iova_to_phys(iova) and a hardware translation of iova
 *           (ATS1PR/PAR) through each bank
 *   sctlr_or=<bits>  with ats: also translate with these bits ORed into the bank's SCTLR
 *           (then put back), e.g. 0x8 (AFFD)
 *   scratch=1  with ats: then point bank cb at a scratch table mapping 0x1001000 to a page of
 *           our own, and translate it (privileged read/write, user read) with several leaf
 *           encodings; the bank is put back afterwards
 *   bus_hz=<n>  first set the SMMU's bus clock (the GPU core clock) to n Hz
 *   delay=<ms>  pause after each printed line (default 300, for the log stream)
 *   hold=1  instead: resume the SMMU, attach the GPU device to its power domain (GX stays on,
 *           as the driver core does before a GPU probe), suspend the SMMU (its clocks off),
 *           wait holdms, detach
 *   gxfirst=1  instead: only attach the GPU device to its power domain (GX on, as the driver
 *           core does before a GPU probe) with the SMMU left suspended, so TrustZone's restore
 *           never runs; wait holdms, detach. Needs VDD_GFX voted first.
 *           scm_dev=<id>: meanwhile ask TrustZone to restore device id's config
 *           (qcom_scm_restore_sec_cfg(id, 0); 1 is MDSS, as msm does at each MDSS power-up)
 *   pool=1  first give TrustZone its secure page-table pool ourselves (as qcom_iommu does at
 *           its first attach), print where it is, wait pool_wait ms, then go on (step=1:
 *           resume the SMMU, i.e. restore_sec_cfg(18), read the banks, put)
 *           pool_mb=<n>: allocate the pool rounded up to n MB (CMA then aligns it to 1 MB)
 *           cp_pool=1: first IOMMU_SET_CP_POOL_SIZE(300 MB), as downstream's msm_iommu_sec
 *   attach=1  then the real thing: of_dma_configure() on the GPU device if it has no IOMMU
 *           yet (the driver core does it before a probe), a paging domain for it,
 *           iommu_attach_device(), read the banks back, detach, free
 * Always returns -ENODEV (busybox insmod then runs the init a second time).
 */
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/dma-map-ops.h>
#include <linux/firmware/qcom/qcom_scm.h>
#include <linux/io.h>
#include <linux/iommu.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_device.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/pm_domain.h>
#include <linux/pm_runtime.h>
#include <linux/sizes.h>

#define CB_BASE		0xfdb18000
#define SCTLR		0x00
#define TCR2		0x10
#define TTBR0		0x20
#define TTBR1		0x28
#define TCR		0x30
#define MAIR0		0x38
#define MAIR1		0x3c
#define FSR		0x58
#define FAR		0x60
#define FSYNR0		0x68
#define PAR		0x50
#define ATS1PR		0x800
#define ATSR		0x8f0
#define TLBIALL		0x618
#define TLBSYNC		0x7f0
#define TLBSTATUS	0x7f4

static int step = 1, cb, wide, attach, sec_id = 18, hold, holdms = 3000, gxfirst, scm_dev = -1, pool, pool_wait, pool_mb, cp_pool;
static unsigned long ats;
static unsigned int sctlr_or;
static int scratch, delay = 300;
static unsigned long bus_hz;
module_param(step, int, 0444);
module_param(cb, int, 0444);
module_param(wide, int, 0444);
module_param(attach, int, 0444);
module_param(sec_id, int, 0444);
module_param(hold, int, 0444);
module_param(holdms, int, 0444);
module_param(gxfirst, int, 0444);
module_param(scm_dev, int, 0444);
module_param(pool, int, 0444);
module_param(pool_wait, int, 0444);
module_param(pool_mb, int, 0444);
module_param(cp_pool, int, 0444);
module_param(ats, ulong, 0444);
module_param(sctlr_or, uint, 0444);
module_param(scratch, int, 0444);
module_param(delay, int, 0444);
module_param(bus_hz, ulong, 0444);

static int runs;

#define say(fmt, ...) do { pr_info("smmu_probe: " fmt "\n", ##__VA_ARGS__); if (delay) msleep(delay); } while (0)

static void dump(void __iomem *base, int n)
{
	void __iomem *b = base + n * 0x1000;

	say("cb%d SCTLR %08x TCR %08x TTBR0 %08x:%08x FSR %08x", n,
	    readl(b + SCTLR), readl(b + TCR), readl(b + TTBR0 + 4), readl(b + TTBR0),
	    readl(b + FSR));
}

static void wr64(void __iomem *reg, u64 v)
{
	if (wide) {
		writeq_relaxed(v, reg);
	} else {
		writel_relaxed(lower_32_bits(v), reg);
		writel_relaxed(upper_32_bits(v), reg + 4);
	}
	wmb();
}

static void tlb_flush(void __iomem *c)
{
	int t = 1000;

	writel_relaxed(0, c + TLBIALL);
	writel_relaxed(0, c + TLBSYNC);
	while ((readl(c + TLBSTATUS) & 1) && --t)
		udelay(10);
}

/* ATS1PR (0x800) / ATS1PW (0x808) / ATS1UR (0x810) of va on bank c: the 64-bit PAR */
static u64 translate(void __iomem *c, unsigned int op, u64 va)
{
	int t = 1000;

	writel_relaxed(lower_32_bits(va) & ~0xfffU, c + ATS1PR + op);
	writel_relaxed(upper_32_bits(va), c + ATS1PR + op + 4);
	wmb();
	while ((readl(c + ATSR) & 1) && --t)
		udelay(10);
	return (u64)readl(c + PAR + 4) << 32 | readl(c + PAR);
}

static void clean(struct device *dev, void *p)
{
	dma_addr_t a = dma_map_single(dev, p, PAGE_SIZE, DMA_TO_DEVICE);

	if (!dma_mapping_error(dev, a))
		dma_unmap_single(dev, a, PAGE_SIZE, DMA_TO_DEVICE);
}

/*
 * A scratch 32-bit LPAE table (levels 1-3) mapping va 0x1001000 to a page of our own, on
 * bank c; translate it with each leaf encoding, then put the bank back.
 */
static void scratch_test(struct device *dev, void __iomem *c, int n)
{
	static const u64 leaf[] = { 0xec3, 0x443, 0x4c3, 0x403 };
	/*
	 * {SCTLR, TCR2, TCR}: mainline's bank, + AFFD, then one change at a time, then
	 * downstream's (SCTLR and TCR). Never read ACTLR, TCR2 or CONTEXTIDR here: one of those
	 * reads is an SError, which resets the phone (16 Dec, kernel #65).
	 */
	static const u32 cfg[][3] = {
		{ 0x10e7, 0x38002, 0x80802020 },
		{ 0x10ef, 0x38002, 0x80802020 },
		{ 0x10e7, 0, 0x80802020 },
		{ 0x10e7, 0x38002, 0xb5003500 },
		{ 0x1041, 0, 0xb5003500 },
	};
	u64 *l1 = (u64 *)get_zeroed_page(GFP_KERNEL), *l2 = (u64 *)get_zeroed_page(GFP_KERNEL);
	u64 *l3 = (u64 *)get_zeroed_page(GFP_KERNEL);
	void *tgt = (void *)get_zeroed_page(GFP_KERNEL);
	u32 sctlr = readl(c + SCTLR), lo = readl(c + TTBR0), hi = readl(c + TTBR0 + 4);
	u32 tcr = readl(c + TCR);
	const u64 va = 0x1001000;
	int i, j;

	if (!l1 || !l2 || !l3 || !tgt)
		goto out;
	l1[0] = virt_to_phys(l2) | 3;
	l2[(va >> 21) & 0x1ff] = virt_to_phys(l3) | 3;
	clean(dev, l1);
	clean(dev, l2);
	say("cb%d now: SCTLR %08x TCR %08x", n, sctlr, tcr);
	writel_relaxed(0, c + SCTLR);
	writel_relaxed(lower_32_bits(virt_to_phys(l1)), c + TTBR0);
	writel_relaxed(upper_32_bits(virt_to_phys(l1)) | (n << 16), c + TTBR0 + 4);
	wmb();
	for (j = 0; j < ARRAY_SIZE(cfg); j++) {
		writel_relaxed(0, c + SCTLR);
		writel_relaxed(cfg[j][1], c + TCR2);
		writel_relaxed(cfg[j][2], c + TCR);
		writel_relaxed(cfg[j][0], c + SCTLR);
		wmb();
		for (i = 0; i < ARRAY_SIZE(leaf); i++) {
			l3[(va >> 12) & 0x1ff] = virt_to_phys(tgt) | leaf[i];
			clean(dev, l3);
			tlb_flush(c);
			say("cfg %04x %05x %08x leaf %03llx: PR %llx PW %llx UR %llx UW %llx",
			    cfg[j][0], cfg[j][1], cfg[j][2], leaf[i],
			    translate(c, 0, va) & 0xff, translate(c, 8, va) & 0xff,
			    translate(c, 0x10, va) & 0xff, translate(c, 0x18, va) & 0xff);
		}
	}
	writel_relaxed(0, c + SCTLR);
	writel_relaxed(0x38002, c + TCR2);	/* what qcom_iommu writes */
	writel_relaxed(tcr, c + TCR);
	writel_relaxed(lo, c + TTBR0);
	writel_relaxed(hi, c + TTBR0 + 4);
	writel_relaxed(sctlr, c + SCTLR);
	wmb();
	tlb_flush(c);
	say("cb%d put back", n);
out:
	free_page((unsigned long)l1);
	free_page((unsigned long)l2);
	free_page((unsigned long)l3);
	free_page((unsigned long)tgt);
}

static int __init smmu_probe_init(void)
{
	struct platform_device *smmu = NULL, *gpu = NULL;
	struct device_node *np;
	void __iomem *base, *b;
	int ret;

	if (runs++)
		return -ENODEV;

	np = of_find_compatible_node(NULL, NULL, "qcom,msm8994-iommu");
	if (np) {
		smmu = of_find_device_by_node(np);
		of_node_put(np);
	}
	np = of_find_compatible_node(NULL, NULL, "qcom,adreno");
	if (np) {
		gpu = of_find_device_by_node(np);
		of_node_put(np);
	}
	if (!smmu || !gpu) {
		pr_err("smmu_probe: no SMMU (%p) or GPU (%p) device\n", smmu, gpu);
		goto out;
	}
	base = ioremap(CB_BASE, 0x3000);
	if (!base)
		goto out;
	b = base + cb * 0x1000;

	if (bus_hz) {
		/* the SMMU's bus clock is the GPU core clock: its RPM boot rate is INT_MAX */
		struct clk *bus = clk_get(&smmu->dev, "bus");

		if (!IS_ERR(bus)) {
			int r = clk_set_rate(bus, bus_hz);

			say("bus clock %lu -> set %lu: %d, now %lu", clk_get_rate(bus), bus_hz, r,
			    clk_get_rate(bus));
			clk_put(bus);
		}
	}
	if (pool) {
		size_t psize = 0;
		dma_addr_t paddr = 0;
		void *cpu;
		size_t asize;
		int r;

		if (cp_pool)
			say("pool: set_cp_pool_size(300 MB) -> %d",
			    qcom_scm_iommu_set_cp_pool_size(0, 300 * SZ_1M));
		r = qcom_scm_iommu_secure_ptbl_size(0, &psize);
		asize = pool_mb ? ALIGN(psize, (size_t)pool_mb * SZ_1M) : psize;
		cpu = r ? NULL : dma_alloc_attrs(&smmu->dev, asize, &paddr, GFP_KERNEL,
						 DMA_ATTR_NO_KERNEL_MAPPING);
		say("pool: size %d %zu (allocated %zu), at %pad", r, psize, asize, &paddr);
		if (!cpu)
			goto unmap;
		r = qcom_scm_iommu_secure_ptbl_init(paddr, psize, 0);
		say("pool: ptbl_init -> %d; waiting %d ms", r, pool_wait);
		if (r) {
			dma_free_attrs(&smmu->dev, asize, cpu, paddr, DMA_ATTR_NO_KERNEL_MAPPING);
			goto unmap;
		}
		msleep(pool_wait);
	}
	if (gxfirst) {
		int r;

		say("gxfirst: GPU dev_pm_domain_attach, SMMU %s",
		    pm_runtime_suspended(&smmu->dev) ? "suspended" : "active");
		r = dev_pm_domain_attach(&gpu->dev, true);
		say("GPU dev_pm_domain_attach -> %d; waiting %d ms", r, holdms);
		if (scm_dev >= 0) {
			msleep(500);
			say("restore_sec_cfg(%d, 0) with GX on and the SMMU never restored", scm_dev);
			say("restore_sec_cfg(%d, 0) -> %d", scm_dev, qcom_scm_restore_sec_cfg(scm_dev, 0));
		}
		msleep(holdms);
		say("still alive");
		if (!r)
			dev_pm_domain_detach(&gpu->dev, true);
		say("GPU detached from GX");
		goto unmap;
	}
	say("step %d cb %d wide %d attach %d hold %d: resume %s", step, cb, wide, attach, hold,
	    dev_name(&smmu->dev));
	ret = pm_runtime_resume_and_get(&smmu->dev);
	if (!ret && ats) {
		struct iommu_domain *d = iommu_get_domain_for_dev(&gpu->dev);
		int n;

		say("SMMU dma-coherent %d, GPU dma-coherent %d", dev_is_dma_coherent(&smmu->dev),
		    dev_is_dma_coherent(&gpu->dev));
		say("GPU domain %p type %x, iova_to_phys(%lx) = %pa", d, d ? d->type : 0, ats,
		    &(phys_addr_t){ d ? iommu_iova_to_phys(d, ats) : 0 });
		{
			/* the CPU's view of the walk: 32-bit LPAE, 4 KB pages, start level 1 */
			u64 ttbr = ((u64)readl(base + TTBR0 + 4) << 32 | readl(base + TTBR0)) &
				   GENMASK_ULL(39, 4);
			u64 *t = phys_to_virt(ttbr), e1 = 0, e2 = 0, e3 = 0;

			if (ttbr)
				e1 = t[(ats >> 30) & 3];
			if ((e1 & 3) == 3) {
				t = phys_to_virt(e1 & GENMASK_ULL(39, 12));
				e2 = t[(ats >> 21) & 0x1ff];
				if ((e2 & 3) == 3) {
					t = phys_to_virt(e2 & GENMASK_ULL(39, 12));
					e3 = t[(ats >> 12) & 0x1ff];
				}
			}
			say("walk of %lx from %llx: L1 %016llx L2 %016llx L3 %016llx", ats, ttbr,
			    e1, e2, e3);
		}
		for (n = 0; n < 2; n++) {
			void __iomem *c = base + n * 0x1000;
			u32 st;
			int t = 1000;

			say("cb%d SCTLR %08x TCR %08x TTBR0 %08x:%08x FSR %08x FSYNR0 %08x FAR %08x:%08x",
			    n, readl(c + SCTLR), readl(c + TCR), readl(c + TTBR0 + 4),
			    readl(c + TTBR0), readl(c + FSR), readl(c + FSYNR0),
			    readl(c + FAR + 4), readl(c + FAR));
			writel_relaxed(lower_32_bits(ats) & ~0xfffU, c + ATS1PR);
			writel_relaxed(upper_32_bits(ats), c + ATS1PR + 4);
			wmb();
			while ((st = readl(c + ATSR)) & 1 && --t)
				udelay(10);
			say("cb%d ATS1PR(%lx): ATSR %08x PAR %08x:%08x", n, ats, st,
			    readl(c + PAR + 4), readl(c + PAR));
			writel_relaxed(0, c + TLBIALL);
			writel_relaxed(0, c + TLBSYNC);
			t = 1000;
			while ((readl(c + TLBSTATUS) & 1) && --t)
				udelay(10);
			writel_relaxed(lower_32_bits(ats) & ~0xfffU, c + ATS1PR);
			writel_relaxed(upper_32_bits(ats), c + ATS1PR + 4);
			wmb();
			t = 1000;
			while ((st = readl(c + ATSR)) & 1 && --t)
				udelay(10);
			say("cb%d after TLBIALL (sync %s): PAR %08x:%08x", n, t ? "ok" : "timeout",
			    readl(c + PAR + 4), readl(c + PAR));
			if (sctlr_or) {
				u32 old = readl(c + SCTLR);

				writel_relaxed(old | sctlr_or, c + SCTLR);
				writel_relaxed(0, c + TLBIALL);
				writel_relaxed(0, c + TLBSYNC);
				t = 1000;
				while ((readl(c + TLBSTATUS) & 1) && --t)
					udelay(10);
				writel_relaxed(lower_32_bits(ats) & ~0xfffU, c + ATS1PR);
				writel_relaxed(upper_32_bits(ats), c + ATS1PR + 4);
				wmb();
				t = 1000;
				while ((st = readl(c + ATSR)) & 1 && --t)
					udelay(10);
				say("cb%d SCTLR %08x: PAR %08x:%08x", n, readl(c + SCTLR),
				    readl(c + PAR + 4), readl(c + PAR));
				writel_relaxed(old, c + SCTLR);
				wmb();
			}
		}
		if (scratch)
			scratch_test(&smmu->dev, base + cb * 0x1000, cb);
		pm_runtime_put_sync(&smmu->dev);
		goto unmap;
	}
	if (!ret && hold) {
		/* as the driver core does before a GPU driver probe: the GPU joins the GX domain */
		int r = dev_pm_domain_attach(&gpu->dev, true);

		say("GPU dev_pm_domain_attach -> %d", r);
		pm_runtime_put_sync(&smmu->dev);
		say("SMMU put with the GPU holding GX; waiting %d ms", holdms);
		msleep(holdms);
		say("still alive");
		if (!r)
			dev_pm_domain_detach(&gpu->dev, true);
		say("GPU detached from GX");
		goto unmap;
	}
	say("resume -> %d", ret);
	if (ret)
		goto unmap;
	dump(base, 0);
	dump(base, 1);

	if (step >= 2) {
		ret = qcom_scm_restore_sec_cfg(sec_id, cb);
		say("restore_sec_cfg(%d, %d) -> %d", sec_id, cb, ret);
		dump(base, cb);
	}
	if (step >= 3) {
		writel_relaxed(0, b + SCTLR);
		wmb();
		say("SCTLR = 0");
	}
	if (step >= 4) {
		writel_relaxed(0, b + FAR);
		writel_relaxed(0x4000003e, b + FSR);
		wmb();
		say("FAR = 0, FSR cleared");
		dump(base, cb);
	}
	if (step >= 5) {
		wr64(b + TTBR0, 0x00000000d0000000ULL | ((u64)cb << 48));
		say("TTBR0 written (%s)", wide ? "64-bit" : "2 x 32-bit");
		dump(base, cb);
	}
	if (step >= 6) {
		wr64(b + TTBR1, 0);
		say("TTBR1 = 0");
	}
	if (step >= 7) {
		writel_relaxed(0, b + TCR2);
		writel_relaxed(0x80003520, b + TCR);	/* EAE, T0SZ 0, inner/outer WBWA, ISH */
		writel_relaxed(0x0004ff44, b + MAIR0);
		writel_relaxed(0, b + MAIR1);
		wmb();
		say("TCR2/TCR/MAIR0/MAIR1 written");
		dump(base, cb);
	}
	if (step >= 8) {
		/* CFIE CFRE AFE TRE M S1_ASIDPNE CFCFG */
		writel_relaxed(BIT(6) | BIT(5) | BIT(2) | BIT(1) | BIT(0) | BIT(12) | BIT(7),
			       b + SCTLR);
		wmb();
		say("SCTLR on");
		dump(base, cb);
		writel_relaxed(0, b + SCTLR);
		wmb();
		say("SCTLR off again");
	}

	pm_runtime_put_sync(&smmu->dev);
	say("put");

	if (attach) {
		struct iommu_domain *d;

		if (!device_iommu_mapped(&gpu->dev)) {
			/* what the driver core does before a driver's probe */
			ret = of_dma_configure(&gpu->dev, gpu->dev.of_node, true);
			say("of_dma_configure(%s) -> %d, mapped %d", dev_name(&gpu->dev), ret,
			    device_iommu_mapped(&gpu->dev));
		}
		d = iommu_paging_domain_alloc(&gpu->dev);

		if (IS_ERR(d)) {
			say("domain alloc -> %ld", PTR_ERR(d));
			goto unmap;
		}
		say("attaching %s", dev_name(&gpu->dev));
		ret = iommu_attach_device(d, &gpu->dev);
		say("attach -> %d", ret);
		if (!ret) {
			ret = pm_runtime_resume_and_get(&smmu->dev);
			if (!ret) {
				dump(base, 0);
				dump(base, 1);
				pm_runtime_put_sync(&smmu->dev);
			}
			iommu_detach_device(d, &gpu->dev);
			say("detached");
		}
		iommu_domain_free(d);
		say("freed");
	}
unmap:
	iounmap(base);
out:
	if (smmu)
		put_device(&smmu->dev);
	if (gpu)
		put_device(&gpu->dev);
	return 0;
}
module_init(smmu_probe_init);
static void __exit smmu_probe_exit(void) {}
module_exit(smmu_probe_exit);

MODULE_DESCRIPTION("cityman: program the GPU SMMU's context banks by hand");
MODULE_LICENSE("GPL");
