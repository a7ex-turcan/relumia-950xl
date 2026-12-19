// SPDX-License-Identifier: GPL-2.0
/*
 * imem_dump: copy a window of shared IMEM to debugfs, read-only (#44).
 *
 * ACPI's CDI device (QCOM245B, Windows' crash-dump info) lists shared IMEM at 0xfe87f000
 * (0x1000), TrustZone's log at 0xfe87f720 and the hypervisor's log at 0xfe87fb30. IMEM is on-chip
 * SRAM, so what TrustZone or the hypervisor wrote before a reset may still be there after it.
 * The module copies [base, base + size) with 32-bit reads once, at load, into
 * /sys/kernel/debug/imem_dump/blob; strings(1) on that shows the logs' text.
 *
 *   insmod imem_dump.ko [base=0xfe87f000] [size=0x1000]
 */
#include <linux/debugfs.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/slab.h>

static unsigned long base = 0xfe87f000;
module_param(base, ulong, 0444);
static unsigned int size = 0x1000;
module_param(size, uint, 0444);

static struct debugfs_blob_wrapper blob;
static struct dentry *dir;

static int __init imem_dump_init(void)
{
	void __iomem *p;
	u32 *buf;
	unsigned int i;

	if (!size || size > SZ_64K || (size & 3) || (base & 3))
		return -EINVAL;
	buf = kzalloc(size, GFP_KERNEL);
	if (!buf)
		return -ENOMEM;
	p = ioremap(base, size);
	if (!p) {
		kfree(buf);
		return -ENOMEM;
	}
	for (i = 0; i < size / 4; i++)
		buf[i] = readl_relaxed(p + 4 * i);
	iounmap(p);

	blob.data = buf;
	blob.size = size;
	dir = debugfs_create_dir("imem_dump", NULL);
	debugfs_create_blob("blob", 0400, dir, &blob);
	pr_info("imem_dump: %u bytes from %#lx\n", size, base);
	return 0;
}

static void __exit imem_dump_exit(void)
{
	debugfs_remove_recursive(dir);
	kfree(blob.data);
}

module_init(imem_dump_init);
module_exit(imem_dump_exit);
MODULE_DESCRIPTION("Copy a window of shared IMEM to debugfs (relumia-950xl #44)");
MODULE_LICENSE("GPL");
