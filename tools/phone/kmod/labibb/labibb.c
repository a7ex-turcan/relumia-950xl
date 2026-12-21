// SPDX-License-Identifier: GPL-2.0-only
/*
 * cityman: read the PMI8994 LAB/IBB (the AMOLED panel's ELVDD/ELVSS supplies, SID 3) and put
 * them in Windows' Glance or normal state, for #49 (the panel's low-power mode).
 *
 *   insmod labibb.ko                   dump both blocks
 *   insmod labibb.ko state=glance      Windows' Glance state, then dump
 *   insmod labibb.ko state=normal      Windows' normal state, then dump
 *   insmod labibb.ko writes=0xdc46:0xc0:0x40/0xdc60:0x3f:0x00   raw masked writes (addr:mask:val)
 *
 * Windows' panel driver (oempanel.sys PmSetPmicConfig) asks qcpmic8994.sys for three changes,
 * in this order (docs/aod.md), each a masked write; SPARE_CTL is secured (A5 to +0xD0 first):
 *   IBB SPARE_CTL  0xdc60 bits 5:0  normal 0x00, Glance 0x01  ("IBB short-circuit protection")
 *   LAB SPARE_CTL  0xde60 bits 3:0  normal 0x00, Glance 0x01  ("LAB short-circuit protection")
 *   IBB ENABLE_CTL 0xdc46 bits 7:6  normal 0x40 (SWIRE ready: the panel's SWIRE line switches
 *                                   the IBB), Glance 0x00 (the IBB off)
 * Writes outside 0xdc00-0xdcff and 0xde00-0xdeff are refused: the owner's OK (21 Dec) covers
 * LAB/IBB only. The regmap is SID 3's, found through the haptics node (cityman-haptics.dtsi),
 * whose platform device exists whether or not its driver is loaded. It does its work at load
 * and stays loaded: rmmod labibb before the next insmod. (Refusing to load, -ENODEV, made
 * busybox insmod retry with init_module() and run the writes twice.)
 * Build: make -C /src O=/build/kbuild ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- M=<this dir> modules
 */
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>
#include <linux/string.h>

#define IBB		0xdc00
#define LAB		0xde00
#define SEC_ACCESS	0xd0
#define SPARE_CTL	0x60
#define ENABLE_CTL	0x46

static char *state = "";
static char *writes = "";
module_param(state, charp, 0444);
module_param(writes, charp, 0444);

static const u8 dump_regs[] = { 0x04, 0x05, 0x08, 0x09, 0x10, 0x40, 0x41, 0x44, 0x45, 0x46, 0x47,
				0x4b, 0x50, 0x5a, 0x5d, 0x5f, 0x60, 0x62 };

static void dump(struct regmap *map, u16 base, const char *name)
{
	char line[256];
	unsigned int v;
	int i, n = 0;

	for (i = 0; i < ARRAY_SIZE(dump_regs); i++) {
		if (regmap_read(map, base + dump_regs[i], &v))
			n += scnprintf(line + n, sizeof(line) - n, " %02x=??", dump_regs[i]);
		else
			n += scnprintf(line + n, sizeof(line) - n, " %02x=%02x", dump_regs[i], v);
	}
	pr_info("labibb: %s %04x:%s\n", name, base, line);
}

static int masked_write(struct regmap *map, u16 addr, u8 mask, u8 val)
{
	unsigned int old;
	u8 new;
	int ret;

	if ((addr & 0xff00) != IBB && (addr & 0xff00) != LAB) {
		pr_err("labibb: %04x is outside LAB/IBB, refused\n", addr);
		return -EPERM;
	}
	ret = regmap_read(map, addr, &old);
	if (ret)
		return ret;
	new = (old & ~mask) | (val & mask);
	if ((addr & 0xff) == SPARE_CTL) {
		ret = regmap_write(map, (addr & 0xff00) | SEC_ACCESS, 0xa5);
		if (ret)
			return ret;
	}
	ret = regmap_write(map, addr, new);
	pr_info("labibb: %04x %02x -> %02x (mask %02x): %d\n", addr, old, new, mask, ret);
	return ret;
}

static int run_writes(struct regmap *map, const char *list)
{
	char *s, *b, *tok;
	unsigned int a, m, v;
	int ret = 0;

	s = kstrdup(list, GFP_KERNEL);
	if (!s)
		return -ENOMEM;
	b = s;
	while (!ret && (tok = strsep(&b, "/")) != NULL) {
		if (!*tok)
			continue;
		if (sscanf(tok, "%x:%x:%x", &a, &m, &v) != 3 || a > 0xffff || m > 0xff || v > 0xff) {
			pr_err("labibb: bad write '%s'\n", tok);
			ret = -EINVAL;
			break;
		}
		ret = masked_write(map, a, m, v);
	}
	kfree(s);
	return ret;
}

static int __init labibb_init(void)
{
	struct platform_device *pdev;
	struct device_node *np;
	struct regmap *map;
	unsigned int type;
	int ret = 0;

	np = of_find_compatible_node(NULL, NULL, "qcom,pmi8994-haptics");
	if (!np)
		return -ENODEV;
	pdev = of_find_device_by_node(np);
	of_node_put(np);
	if (!pdev)
		return -ENODEV;
	map = dev_get_regmap(pdev->dev.parent, NULL);
	if (!map) {
		pr_err("labibb: no SID 3 regmap\n");
		goto out;
	}
	dump(map, IBB, "IBB");
	dump(map, LAB, "LAB");

	/* No writes unless both blocks are what we think: PERPH_TYPE 0x20 (IBB) and 0x24 (LAB) */
	if (regmap_read(map, IBB + 0x04, &type) || type != 0x20 ||
	    regmap_read(map, LAB + 0x04, &type) || type != 0x24) {
		if (*state || *writes)
			pr_err("labibb: unexpected peripheral types, no writes\n");
		goto out;
	}

	if (!strcmp(state, "glance"))
		ret = masked_write(map, IBB + SPARE_CTL, 0x3f, 0x01) ?:
		      masked_write(map, LAB + SPARE_CTL, 0x0f, 0x01) ?:
		      masked_write(map, IBB + ENABLE_CTL, 0xc0, 0x00);
	else if (!strcmp(state, "normal"))
		ret = masked_write(map, IBB + SPARE_CTL, 0x3f, 0x00) ?:
		      masked_write(map, LAB + SPARE_CTL, 0x0f, 0x00) ?:
		      masked_write(map, IBB + ENABLE_CTL, 0xc0, 0x40);
	else if (*state)
		ret = -EINVAL;
	if (!ret && *writes)
		ret = run_writes(map, writes);
	if (ret)
		pr_err("labibb: failed: %d\n", ret);

	if (*state || *writes) {
		dump(map, IBB, "IBB");
		dump(map, LAB, "LAB");
	}
out:
	put_device(&pdev->dev);
	return 0;
}
module_init(labibb_init);

static void __exit labibb_exit(void)
{
}
module_exit(labibb_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("cityman: PMI8994 LAB/IBB in Windows' Glance or normal state");
