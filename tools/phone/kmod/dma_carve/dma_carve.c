// SPDX-License-Identifier: GPL-2.0
/*
 * dma_carve: a test-only per-device DMA pool (#14). It gives one device (the first one bound to
 * the DT compatible `compat`, by default q6asm-dai) a coherent DMA pool at a physical range outside
 * System RAM (`phys`, `size`), so that its dma_alloc_coherent() buffers come from there: as a
 * "shared-dma-pool" memory-region would, but without a new DT, which kexec cannot hand on.
 * dma_declare_coherent_memory() is not exported: pass its address from /proc/kallsyms as `declare`
 * (and dma_release_coherent_memory()'s as `release`, used at rmmod). Load it while the device has
 * no buffers (q6asm-dai: before the sound card instantiates).
 */
#include <linux/device.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>

static char *compat = "qcom,q6asm-dais";
module_param(compat, charp, 0444);
static unsigned long phys;
module_param(phys, ulong, 0444);
static unsigned long size = 0x400000;
module_param(size, ulong, 0444);
static unsigned long declare;
module_param(declare, ulong, 0444);
static unsigned long release;
module_param(release, ulong, 0444);

static struct device *carve_dev;

static int __init dma_carve_init(void)
{
	int (*declare_fn)(struct device *, phys_addr_t, dma_addr_t, size_t) = (void *)declare;
	struct platform_device *pdev;
	struct device_node *np;
	int ret;

	if (!phys || !size || !declare)
		return -EINVAL;

	np = of_find_compatible_node(NULL, NULL, compat);
	if (!np)
		return -ENODEV;
	pdev = of_find_device_by_node(np);
	of_node_put(np);
	if (!pdev)
		return -EPROBE_DEFER;

	ret = declare_fn(&pdev->dev, phys, phys, size);
	if (ret) {
		dev_err(&pdev->dev, "dma_carve: pool at %#lx (%#lx bytes): %d\n", phys, size, ret);
		put_device(&pdev->dev);
		return ret;
	}
	carve_dev = &pdev->dev;
	dev_info(carve_dev, "dma_carve: coherent pool at %#lx, %#lx bytes\n", phys, size);
	return 0;
}

static void __exit dma_carve_exit(void)
{
	void (*release_fn)(struct device *) = (void *)release;

	if (release_fn)
		release_fn(carve_dev);
	else
		dev_warn(carve_dev, "dma_carve: no release address, the pool stays\n");
	put_device(carve_dev);
}

module_init(dma_carve_init);
module_exit(dma_carve_exit);
MODULE_DESCRIPTION("Test-only per-device coherent DMA pool outside System RAM");
MODULE_LICENSE("GPL");
