// SPDX-License-Identifier: GPL-2.0
/*
 * mdp_ats: why the display's SMMU bank (ACPI MMU0, bank 0 at 0xfd9d4000) faults every MDP
 * fetch (cityman, #9). With the SMMU held resumed through runtime PM (so powered and
 * restored by TrustZone, patch 0035): dump the bank, walk its LPAE table for iova and print
 * every level's descriptor, then translate iova in hardware (ATS1PR privileged read, ATS1UR
 * user read) with SCTLR as found and with each value in sctlr=..., SCTLR put back after;
 * with ap=..., also with the leaf's AP set to each value (put back after).
 * Needs the display up (msm's domain attached). Never reads ACTLR, TCR2 or CONTEXTIDR (SError
 * on these SMMUs). Example: insmod mdp_ats.ko iova=0x3000 ap=0,2,3
 * Found (16 Dec): a privileged read passes only AP 00/10, a user read only AP 01/11 (patch
 * 0036). Always returns -ENODEV.
 */
#include <linux/delay.h>
#include <linux/dma-mapping.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>

#define CB_PHYS		0xfd9d4000
#define SCTLR		0x00
#define TTBR0		0x20
#define TCR		0x30
#define MAIR0		0x38
#define MAIR1		0x3c
#define PAR		0x50
#define FSR		0x58
#define FAR		0x60
#define FSYNR0		0x68
#define ATS1PR		0x800
#define ATS1UR		0x810
#define ATSR		0x8f0
#define TLBIALL		0x618
#define TLBSYNC		0x7f0
#define TLBSTATUS	0x7f4

static unsigned long iova = 0x3000;
static unsigned int sctlr[8];
static int nsctlr;
static unsigned int ap[4];
static int nap;
module_param(iova, ulong, 0444);
module_param_array(sctlr, uint, &nsctlr, 0444);
module_param_array(ap, uint, &nap, 0444);

static int runs;

static void tlb_flush(void __iomem *c)
{
	int t = 1000;

	writel_relaxed(0, c + TLBIALL);
	writel(0, c + TLBSYNC);
	while ((readl(c + TLBSTATUS) & 1) && --t)
		udelay(1);
}

static u64 translate(void __iomem *c, unsigned int op, u64 va)
{
	int t = 1000;

	writel_relaxed(lower_32_bits(va) & ~0xfffU, c + op);
	writel(upper_32_bits(va), c + op + 4);
	while ((readl(c + ATSR) & 1) && --t)
		udelay(1);
	return (u64)readl(c + PAR + 4) << 32 | readl(c + PAR);
}

static void ats_all(void __iomem *c, const char *what)
{
	u64 pr = translate(c, ATS1PR, iova), ur = translate(c, ATS1UR, iova);

	pr_info("mdp_ats: %s SCTLR %08x: priv read PAR %016llx, user read PAR %016llx, FSR %08x\n",
		what, readl(c + SCTLR), pr, ur, readl(c + FSR));
	writel(readl(c + FSR), c + FSR);
}

/* the LPAE walk (32-bit input, 4 KB granule): level 1 (1 GB), 2 (2 MB), 3 (4 KB) */
static u64 *leafp;

static void walk(u64 ttbr)
{
	u64 table = ttbr & GENMASK_ULL(39, 5), d = 0;
	int lvl, shift[] = { 30, 21, 12 };

	for (lvl = 0; lvl < 3; lvl++) {
		u64 *t = phys_to_virt(table);
		unsigned int idx = (iova >> shift[lvl]) & (lvl ? 0x1ff : 0x3);

		d = READ_ONCE(t[idx]);
		pr_info("mdp_ats: level %d [%u] @%llx = %016llx\n", lvl + 1, idx,
			table + idx * 8, d);
		if (!(d & 1) || (lvl < 2 && !(d & 2)))
			return;
		if (lvl == 2)
			leafp = &t[idx];
		table = d & GENMASK_ULL(39, 12);
	}
	pr_info("mdp_ats: leaf: AttrIndx %llu NS %llu AP %llu SH %llu AF %llu nG %llu XN %llu PXN %llu\n",
		(d >> 2) & 7, (d >> 5) & 1, (d >> 6) & 3, (d >> 8) & 3, (d >> 10) & 1,
		(d >> 11) & 1, (d >> 54) & 1, (d >> 53) & 1);
}

static int __init mdp_ats_init(void)
{
	struct device_node *np = NULL;
	struct platform_device *pdev = NULL;
	void __iomem *c;
	u32 orig;
	int i, r;

	if (runs++)
		return -ENODEV;

	for_each_compatible_node(np, NULL, "qcom,msm8994-iommu")
		if (of_node_name_eq(np, "iommu") && strstr(np->full_name, "fd9d4000"))
			break;
	if (np)
		pdev = of_find_device_by_node(np);
	of_node_put(np);
	if (!pdev) {
		pr_err("mdp_ats: no display SMMU device\n");
		return -ENODEV;
	}

	r = pm_runtime_resume_and_get(&pdev->dev);
	pr_info("mdp_ats: SMMU %s resume -> %d\n", dev_name(&pdev->dev), r);
	if (r < 0)
		goto out_dev;

	c = ioremap(CB_PHYS, 0x1000);
	if (!c)
		goto out_put;

	orig = readl(c + SCTLR);
	pr_info("mdp_ats: SCTLR %08x TCR %08x TTBR0 %08x_%08x MAIR %08x %08x FSR %08x FAR %08x_%08x FSYNR0 %08x\n",
		orig, readl(c + TCR), readl(c + TTBR0 + 4), readl(c + TTBR0),
		readl(c + MAIR0), readl(c + MAIR1), readl(c + FSR), readl(c + FAR + 4),
		readl(c + FAR), readl(c + FSYNR0));
	walk((u64)readl(c + TTBR0 + 4) << 32 | readl(c + TTBR0));

	writel(readl(c + FSR), c + FSR);
	ats_all(c, "as found");
	for (i = 0; i < nsctlr; i++) {
		writel(sctlr[i], c + SCTLR);
		tlb_flush(c);
		ats_all(c, "set");
	}
	writel(orig, c + SCTLR);
	tlb_flush(c);
	pr_info("mdp_ats: SCTLR back to %08x\n", readl(c + SCTLR));

	/* the leaf with other AP values, put back after (the walker is not coherent) */
	if (leafp && nap) {
		u64 old = READ_ONCE(*leafp);

		for (i = 0; i <= nap; i++) {
			u64 v = i < nap ? (old & ~(3ULL << 6)) | ((u64)(ap[i] & 3) << 6) : old;
			dma_addr_t a;

			WRITE_ONCE(*leafp, v);
			a = dma_map_single(&pdev->dev, leafp, 8, DMA_TO_DEVICE);
			if (!dma_mapping_error(&pdev->dev, a))
				dma_unmap_single(&pdev->dev, a, 8, DMA_TO_DEVICE);
			tlb_flush(c);
			pr_info("mdp_ats: leaf %016llx (AP %llu)%s\n", v, (v >> 6) & 3,
				i < nap ? "" : ", put back");
			ats_all(c, "leaf");
		}
	}

	iounmap(c);
out_put:
	pm_runtime_put(&pdev->dev);
out_dev:
	put_device(&pdev->dev);
	return 0;
}
module_init(mdp_ats_init);
static void __exit mdp_ats_exit(void) {}
module_exit(mdp_ats_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("cityman: translate through the display SMMU's bank 0 by hand");
