// SPDX-License-Identifier: GPL-2.0
/*
 * dtov: apply device-tree overlays to the running kernel, for RAM-only tests of new DT nodes.
 *
 * kexec_file_load on arm64 always hands the running DT on, so a new DT block could only be
 * tried by writing EFIESP. With this module (and CONFIG_OF_OVERLAY=y) a node is added to the
 * live tree instead, and its driver (a module) binds to it; a reboot forgets it all.
 *
 *   insmod dtov.ko
 *   echo cityman/cityman-symbols.dtbo > /sys/module/dtov/parameters/apply   (once per boot)
 *   echo cityman/cityman-adsp.dtbo    > /sys/module/dtov/parameters/apply
 *   echo /soc/cityman-ce1-vote        > /sys/module/dtov/parameters/clk_on
 *   rmmod dtov                        (removes every overlay it applied, turns its clocks off)
 *
 * The overlays come through request_firmware (so /lib/firmware/<name>). The DTB on EFIESP is
 * built without __symbols__, which an overlay needs to resolve its &label references:
 * cityman-symbols.dtbo (made by build-day1-efi.sh from the same source with dtc -@) adds the
 * /__symbols__ node as a plain node, and has to go first. That DTB also gives a phandle only to
 * nodes something references (not /soc@0, the smp2p entries or adsp_mem, 19 Dec), and the
 * resolver would put 0 in their place: before each apply, every node the overlay's __fixups__
 * name that has none gets a new one, above the live tree's highest.
 *
 * clk_on takes a node path and turns on every clock in its "clocks", at clk_rate (Hz) first
 * when that is not 0 (an RPM clock sends no vote before its rate is set).
 *
 * populate takes a node path and makes a platform device of that node, for nodes the kernel only
 * makes devices of at boot (a reserved-memory region an overlay turned into "qcom,rmtfs-mem"):
 *   echo /reserved-memory/memory@6e80000 > /sys/module/dtov/parameters/populate
 * rmmod takes those devices away first.
 */
#include <linux/clk.h>
#include <linux/firmware.h>
#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/of_fdt.h>
#include <linux/of_platform.h>
#include <linux/slab.h>
#include <linux/platform_device.h>

#define MAX_OV 16
#define MAX_CLK 8
#define MAX_DEV 8

static struct platform_device *pdev;
static DEFINE_MUTEX(lock);
static int ov_ids[MAX_OV];
static int n_ov;
static struct clk *clks[MAX_CLK];
static int n_clk;
static struct platform_device *devs[MAX_DEV];
static int n_dev;
static unsigned long clk_rate;
module_param(clk_rate, ulong, 0644);
MODULE_PARM_DESC(clk_rate, "rate (Hz) clk_on sets before it enables a clock, 0 for none");

/* the live tree's nodes named by the overlay's __fixups__, without a phandle, get one */
static void give_phandles(const void *fdt)
{
	struct device_node *ov = NULL, *fix, *np, *sym;
	struct property *p;
	phandle max = 0;
	void *mem;

	mem = of_fdt_unflatten_tree(fdt, NULL, &ov);
	if (!mem || !ov)
		return;
	/* the unflattened copy is not attached: walk it by hand, no refcounting */
	for (fix = ov->child; fix; fix = fix->sibling)
		if (of_node_name_eq(fix, "__fixups__"))
			break;
	sym = of_find_node_by_path("/__symbols__");
	if (!fix || !sym)
		goto out;
	for (np = of_find_all_nodes(NULL); np; np = of_find_all_nodes(np))
		if (np->phandle > max)
			max = np->phandle;
	for (p = fix->properties; p; p = p->next) {
		const char *path = of_get_property(sym, p->name, NULL);

		if (!path || !strcmp(p->name, "name"))
			continue;
		np = of_find_node_by_path(path);
		if (np && !np->phandle) {
			np->phandle = ++max;
			pr_info("dtov: %s (%pOF) gets phandle %u\n", p->name, np, np->phandle);
		}
		of_node_put(np);
	}
out:
	of_node_put(sym);
	kfree(mem);
}

static int apply_set(const char *val, const struct kernel_param *kp)
{
	const struct firmware *fw;
	char name[128];
	int ret, id = 0;

	strscpy(name, val, sizeof(name));
	strim(name);
	mutex_lock(&lock);
	if (n_ov == MAX_OV) {
		ret = -ENOSPC;
		goto out;
	}
	ret = request_firmware(&fw, name, &pdev->dev);
	if (ret) {
		pr_err("dtov: %s: request_firmware: %d\n", name, ret);
		goto out;
	}
	give_phandles(fw->data);
	ret = of_overlay_fdt_apply(fw->data, fw->size, &id, NULL);
	release_firmware(fw);
	if (ret) {
		/* a failed apply can leave a partial changeset: it stays recorded to be removed */
		pr_err("dtov: %s: apply: %d (changeset %d)\n", name, ret, id);
		if (id > 0)
			ov_ids[n_ov++] = id;
		goto out;
	}
	ov_ids[n_ov++] = id;
	pr_info("dtov: %s applied as changeset %d\n", name, id);
out:
	mutex_unlock(&lock);
	return ret;
}

static const struct kernel_param_ops apply_ops = { .set = apply_set };
module_param_cb(apply, &apply_ops, NULL, 0200);
MODULE_PARM_DESC(apply, "write an overlay's firmware name to apply it");

static int clk_on_set(const char *val, const struct kernel_param *kp)
{
	struct device_node *np;
	char path[128];
	int i, ret = 0;

	strscpy(path, val, sizeof(path));
	strim(path);
	np = of_find_node_by_path(path);
	if (!np)
		return -ENOENT;
	mutex_lock(&lock);
	for (i = 0; n_clk < MAX_CLK; i++) {
		struct clk *c = of_clk_get(np, i);

		if (IS_ERR(c)) {
			if (PTR_ERR(c) != -ENOENT && PTR_ERR(c) != -EINVAL)
				ret = PTR_ERR(c);
			break;
		}
		if (clk_rate) {
			ret = clk_set_rate(c, clk_rate);
			if (ret) {
				pr_err("dtov: %s clock %d: set_rate %lu: %d\n", path, i, clk_rate, ret);
				clk_put(c);
				break;
			}
		}
		ret = clk_prepare_enable(c);
		if (ret) {
			pr_err("dtov: %s clock %d: enable: %d\n", path, i, ret);
			clk_put(c);
			break;
		}
		clks[n_clk++] = c;
		pr_info("dtov: %s clock %d on at %lu Hz\n", path, i, clk_get_rate(c));
	}
	mutex_unlock(&lock);
	of_node_put(np);
	return ret;
}

static const struct kernel_param_ops clk_on_ops = { .set = clk_on_set };
module_param_cb(clk_on, &clk_on_ops, NULL, 0200);
MODULE_PARM_DESC(clk_on, "write a node path to turn on the clocks in its \"clocks\"");

static int populate_set(const char *val, const struct kernel_param *kp)
{
	struct platform_device *d;
	struct device_node *np;
	char path[128];
	int ret = 0;

	strscpy(path, val, sizeof(path));
	strim(path);
	np = of_find_node_by_path(path);
	if (!np)
		return -ENOENT;
	mutex_lock(&lock);
	if (n_dev == MAX_DEV) {
		ret = -ENOSPC;
	} else if (of_node_check_flag(np, OF_POPULATED)) {
		ret = -EEXIST;
	} else {
		d = of_platform_device_create(np, NULL, NULL);
		if (d) {
			devs[n_dev++] = d;
			pr_info("dtov: %s is device %s\n", path, dev_name(&d->dev));
		} else {
			ret = -ENODEV;
		}
	}
	mutex_unlock(&lock);
	of_node_put(np);
	return ret;
}

static const struct kernel_param_ops populate_ops = { .set = populate_set };
module_param_cb(populate, &populate_ops, NULL, 0200);
MODULE_PARM_DESC(populate, "write a node path to make a platform device of it");

static int __init dtov_init(void)
{
	pdev = platform_device_register_simple("dtov", -1, NULL, 0);
	return PTR_ERR_OR_ZERO(pdev);
}

static void __exit dtov_exit(void)
{
	while (n_dev) {
		struct platform_device *d = devs[--n_dev];
		struct device_node *np = of_node_get(d->dev.of_node);

		platform_device_unregister(d);
		of_node_clear_flag(np, OF_POPULATED);
		of_node_put(np);
	}
	while (n_clk) {
		clk_disable_unprepare(clks[--n_clk]);
		clk_put(clks[n_clk]);
	}
	while (n_ov) {
		int id = ov_ids[--n_ov];
		int ret = of_overlay_remove(&id);

		pr_info("dtov: changeset %d removed: %d\n", ov_ids[n_ov], ret);
	}
	platform_device_unregister(pdev);
}

module_init(dtov_init);
module_exit(dtov_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Apply DT overlays from /lib/firmware to the running kernel (RAM-only tests)");
