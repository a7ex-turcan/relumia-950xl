// SPDX-License-Identifier: GPL-2.0-only
/*
 * chg_icl: one-shot module that sets the PMI8994 charger's USB input current limit (#11).
 *   insmod chg_icl.ko ma=900     (only 500, 900, 1200 or 1500; the firmware's own value is 500)
 *
 * OWNER-GATED: the owner approved raising the limit on 16 Dec 2026 (900 mA attended, then
 * "whatever you decide ... squeeze the max"). Use it through tools/phone/chg-watch.sh, which
 * backs it off on heat and reverts it on anything abnormal. It writes exactly two registers of
 * the USB_CHGPTH peripheral (SID 2, 0x1300): the secure-access unlock (0x13D0 = 0xA5) and IL_CFG
 * (0x13F2, bits 4:0, the qpnp-smbcharger 8994 table: code 4 = 500 mA, 9 = 900 mA, 13 = 1200 mA,
 * 16 = 1500 mA, the most a BC1.2 charging downstream port (CDP) may supply). The limit applies in
 * high-current mode (CMD_IL 0x1340 bit 0, which the firmware sets) and AICL may still lower it.
 * Every boot the firmware programs 500 mA again. The regmap is found through the read-only
 * fuel-gauge node (patch 0203). The module stays loaded; rmmod does nothing.
 * Build against the kernel build volume (tools/linux/docker-build.sh's relumia-950xl-kbuild):
 *   make -C /src O=/build/kbuild ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- M=<this dir> modules
 */
#include <linux/delay.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>

#define USB_BASE	0x1300
#define USB_ICL_STS_1	(USB_BASE + 0x07)
#define USB_CMD_IL	(USB_BASE + 0x40)
#define USB_SEC_ACCESS	(USB_BASE + 0xd0)
#define USB_IL_CFG	(USB_BASE + 0xf2)
#define IL_CODE		0x1f

static int ma;
module_param(ma, int, 0444);
MODULE_PARM_DESC(ma, "USB input current limit in mA: 500, 900, 1200 or 1500");

static int __init chg_icl_init(void)
{
	unsigned int type, sub, cmd, cfg, sts, code;
	struct platform_device *pdev;
	struct device_node *np;
	struct regmap *map;
	int ret;

	if (ma == 500)
		code = 4;
	else if (ma == 900)
		code = 9;
	else if (ma == 1200)
		code = 13;
	else if (ma == 1500)
		code = 16;
	else {
		pr_err("chg_icl: ma=%d refused, only 500, 900, 1200 or 1500\n", ma);
		return -EINVAL;
	}

	np = of_find_compatible_node(NULL, NULL, "qcom,pmi8994-fg");
	if (!np)
		return -ENODEV;
	pdev = of_find_device_by_node(np);
	of_node_put(np);
	if (!pdev)
		return -ENODEV;
	map = dev_get_regmap(pdev->dev.parent, NULL);
	put_device(&pdev->dev);
	if (!map)
		return -ENODEV;

	ret = regmap_read(map, USB_BASE + 0x04, &type) ?:
	      regmap_read(map, USB_BASE + 0x05, &sub) ?:
	      regmap_read(map, USB_CMD_IL, &cmd) ?:
	      regmap_read(map, USB_IL_CFG, &cfg) ?:
	      regmap_read(map, USB_ICL_STS_1, &sts);
	if (ret)
		return ret;
	if (type != 0x02 || sub != 0x04) {
		pr_err("chg_icl: 0x1300 is type %02x subtype %02x, not USB_CHGPTH\n", type, sub);
		return -ENODEV;
	}
	if (!(cmd & BIT(0))) {
		pr_err("chg_icl: CMD_IL %02x not in high-current mode, IL_CFG unused; refused\n", cmd);
		return -EPERM;
	}
	pr_info("chg_icl: before: CMD_IL %02x IL_CFG %02x ICL_STS_1 %02x\n", cmd, cfg, sts);

	ret = regmap_write(map, USB_SEC_ACCESS, 0xa5) ?:
	      regmap_write(map, USB_IL_CFG, (cfg & ~IL_CODE) | code);
	if (ret) {
		pr_err("chg_icl: write failed: %d\n", ret);
		return ret;
	}

	msleep(500);
	regmap_read(map, USB_IL_CFG, &cfg);
	regmap_read(map, USB_ICL_STS_1, &sts);
	pr_info("chg_icl: set %d mA: IL_CFG %02x ICL_STS_1 %02x\n", ma, cfg, sts);
	return 0;
}

static void __exit chg_icl_exit(void)
{
}

module_init(chg_icl_init);
module_exit(chg_icl_exit);
MODULE_DESCRIPTION("Set the PMI8994 USB input current limit once (owner-gated)");
MODULE_LICENSE("GPL");
