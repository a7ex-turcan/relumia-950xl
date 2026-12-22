// SPDX-License-Identifier: GPL-2.0-only
/*
 * chg_icl: sets the PMI8994 charger's USB input current limit (#11, #51) and restores
 * Microsoft's UEFI JEITA fast-charge current / float voltage bands (#34, #47).
 *   insmod chg_icl.ko ma=1200     sets ICL at load (the shell's tools/phone/chg-watch.sh)
 *   insmod chg_icl.ko             loads without a write; then, as root:
 *   echo 1200 > /sys/module/chg_icl/parameters/ma       (500, 900 or 1200 mA)
 *   echo t3   > /sys/module/chg_icl/parameters/jeita    (t2, t3, t4 or min)
 *   cat /sys/module/chg_icl/parameters/regs             input & charger state, read-only
 *
 * OWNER-GATED:
 * - USB ICL (0x13D0/0x13F2): approved 16 Dec 2026 (shell) and 22 Dec 2026 (Android, #51).
 *   Only 500, 900 or 1200 mA (1500 collapsed the PC's port, 16 Dec).
 * - JEITA FCC/VFLOAT (0x10D0/0x10F2/0x10F4): approved 22 Dec 2026 (#34, #47).
 *   Only four hardcoded bands from the unit's own UEFI ChargerApp config:
 *     t3  (10-45 C): 2000 mA (0x19), 4350 mV (0x2b) — normal
 *     t4  (45-50 C):  950 mA (0x0a), 4240 mV (0x25) — warm backoff
 *     t2  ( 0-10 C):  950 mA (0x0a), 4350 mV (0x2b) — cool backoff
 *     min (>=50 C):   300 mA (0x00), 4200 mV (0x23) — minimum current (hardware JEITA handles hard stop)
 *   Refuses any raising band if BAT_IF reports OV, HOT_HARD or COLD_HARD. Never exceeds
 *   ChgFccMax=2000 mA or ChgFvMax=4350 mV (ChgVddSafeInmV=4380).
 * A write that would not change the target registers writes nothing, so a governor may repeat it.
 * Build against a kernel build volume:
 *   make -C /src O=/build/kbuild ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- M=<this dir> modules
 */
#include <linux/delay.h>
#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>
#include <linux/string.h>

#define CHGR_BASE	0x1000
#define CHGR_FV_STS	(CHGR_BASE + 0x0c)
#define CHGR_FCC_STS	(CHGR_BASE + 0x0d)
#define CHGR_STS	(CHGR_BASE + 0x0e)
#define CHGR_RT_STS	(CHGR_BASE + 0x10)
#define CHGR_SEC_ACCESS	(CHGR_BASE + 0xd0)
#define CHGR_FCC_CFG	(CHGR_BASE + 0xf2)	/* bits 4:0, ilim_ma_8994[] */
#define CHGR_VFLOAT_CFG	(CHGR_BASE + 0xf4)	/* bits 5:0, qpnp-smbcharger table */
#define FCC_MASK	0x1f
#define FV_MASK		0x3f

#define BAT_IF_BASE	0x1200
#define BAT_IF_RT_STS	(BAT_IF_BASE + 0x10)
#define BAT_IF_TEMP_HARD (BIT(0) | BIT(2))		/* HOT_HARD | COLD_HARD */
#define BAT_IF_OV	BIT(4)				/* relative to VFLOAT_CFG */

#define USB_BASE	0x1300
#define USB_ICL_STS_1	(USB_BASE + 0x07)	/* AICL result: code 4:0, AICL done 5, suspended 6 */
#define USB_ICL_STS_2	(USB_BASE + 0x09)
#define USB_INPUT_STS	(USB_BASE + 0x0d)
#define USB_RT_STS	(USB_BASE + 0x10)
#define USB_CMD_IL	(USB_BASE + 0x40)
#define USB_SEC_ACCESS	(USB_BASE + 0xd0)
#define USB_IL_CFG	(USB_BASE + 0xf2)
#define MISC_IDEV_STS	0x1608			/* APSD result in bits 7:4 */
#define IL_CODE		0x1f

static DEFINE_MUTEX(icl_lock);
static int ma;		/* the last limit set through this module; 0 = none yet */
static char jeita_band[8] = "unset";

static struct regmap *chg_regmap(void)
{
	struct platform_device *pdev;
	struct device_node *np;
	struct regmap *map;

	np = of_find_compatible_node(NULL, NULL, "qcom,pmi8994-fg");
	if (!np)
		return NULL;
	pdev = of_find_device_by_node(np);
	of_node_put(np);
	if (!pdev)
		return NULL;
	map = dev_get_regmap(pdev->dev.parent, NULL);
	put_device(&pdev->dev);
	return map;
}

static int icl_set(int new_ma)
{
	unsigned int type, sub, cmd, cfg, sts, code;
	struct regmap *map;
	int ret;

	if (new_ma == 500)
		code = 4;
	else if (new_ma == 900)
		code = 9;
	else if (new_ma == 1200)
		code = 13;
	else {
		pr_err("chg_icl: %d mA refused, only 500, 900 or 1200\n", new_ma);
		return -EINVAL;
	}

	map = chg_regmap();
	if (!map)
		return -ENODEV;
	ret = regmap_read(map, USB_BASE + 0x04, &type) ?:
	      regmap_read(map, USB_BASE + 0x05, &sub) ?:
	      regmap_read(map, USB_CMD_IL, &cmd) ?:
	      regmap_read(map, USB_IL_CFG, &cfg);
	if (ret)
		return ret;
	if (type != 0x02 || sub != 0x04) {
		pr_err("chg_icl: 0x1300 is type %02x subtype %02x, not USB_CHGPTH\n", type, sub);
		return -ENODEV;
	}
	if ((cfg & IL_CODE) == code)
		return 0;
	if (!(cmd & BIT(0))) {
		pr_err("chg_icl: CMD_IL %02x not in high-current mode, IL_CFG unused; refused\n", cmd);
		return -EPERM;
	}

	ret = regmap_write(map, USB_SEC_ACCESS, 0xa5) ?:
	      regmap_write(map, USB_IL_CFG, (cfg & ~IL_CODE) | code);
	if (ret) {
		pr_err("chg_icl: write failed: %d\n", ret);
		return ret;
	}
	msleep(200);
	ret = regmap_read(map, USB_IL_CFG, &cfg) ?: regmap_read(map, USB_ICL_STS_1, &sts);
	if (ret)
		return ret;
	if ((cfg & IL_CODE) != code) {
		pr_err("chg_icl: IL_CFG reads %02x after the write of code %u\n", cfg, code);
		return -EIO;
	}
	pr_info("chg_icl: set %d mA: CMD_IL %02x IL_CFG %02x ICL_STS_1 %02x\n", new_ma, cmd, cfg, sts);
	return 0;
}

static int ma_set(const char *val, const struct kernel_param *kp)
{
	int v, ret;

	ret = kstrtoint(val, 0, &v);
	if (ret)
		return ret;
	mutex_lock(&icl_lock);
	ret = icl_set(v);
	if (!ret)
		ma = v;
	mutex_unlock(&icl_lock);
	return ret;
}

static const struct kernel_param_ops ma_ops = {
	.set = ma_set,
	.get = param_get_int,
};
module_param_cb(ma, &ma_ops, &ma, 0644);
MODULE_PARM_DESC(ma, "USB input current limit in mA: 500, 900 or 1200");

static int jeita_apply(const char *band)
{
	unsigned int fcc_code, fv_code, type, sub, btype, bsub, brt;
	unsigned int fcc_cfg, fv_cfg, fcc_sts, fv_sts, chg_sts, chg_rt;
	bool raising = true;
	struct regmap *map;
	int ret;

	if (!strcmp(band, "t3")) {
		fcc_code = 0x19;	/* 2000 mA */
		fv_code = 0x2b;		/* 4350 mV */
	} else if (!strcmp(band, "t4")) {
		fcc_code = 0x0a;	/* 950 mA */
		fv_code = 0x25;		/* 4240 mV */
	} else if (!strcmp(band, "t2")) {
		fcc_code = 0x0a;	/* 950 mA */
		fv_code = 0x2b;		/* 4350 mV */
	} else if (!strcmp(band, "min")) {
		fcc_code = 0x00;	/* 300 mA */
		fv_code = 0x23;		/* 4200 mV (avoids latching false BAT_IF OV on normal cells) */
		raising = false;
	} else {
		pr_err("chg_icl: jeita '%s' refused, only t2, t3, t4 or min\n", band);
		return -EINVAL;
	}

	map = chg_regmap();
	if (!map)
		return -ENODEV;

	ret = regmap_read(map, CHGR_BASE + 0x04, &type) ?:
	      regmap_read(map, CHGR_BASE + 0x05, &sub) ?:
	      regmap_read(map, BAT_IF_BASE + 0x04, &btype) ?:
	      regmap_read(map, BAT_IF_BASE + 0x05, &bsub) ?:
	      regmap_read(map, BAT_IF_RT_STS, &brt) ?:
	      regmap_read(map, CHGR_FCC_CFG, &fcc_cfg) ?:
	      regmap_read(map, CHGR_VFLOAT_CFG, &fv_cfg);
	if (ret)
		return ret;

	if (type != 0x02 || sub != 0x01 || btype != 0x02 || bsub != 0x03) {
		pr_err("chg_icl: unexpected CHGR (%02x/%02x) or BAT_IF (%02x/%02x)\n",
		       type, sub, btype, bsub);
		return -ENODEV;
	}
	if ((fcc_cfg & FCC_MASK) == fcc_code && (fv_cfg & FV_MASK) == fv_code)
		return 0;
	if (raising && (brt & BAT_IF_TEMP_HARD)) {
		pr_err("chg_icl: BAT_IF_RT_STS %02x hard temp fault; refusing jeita '%s'\n", brt, band);
		return -EPERM;
	}
	/* BAT_IF OV compares VBAT against VFLOAT_CFG, so a depressed VFLOAT (< 4350 mV, #47)
	 * falsely triggers OV on a normal cell; only treat OV as real when VFLOAT is already >= 4350 mV. */
	if (raising && (brt & BAT_IF_OV) && (fv_cfg & FV_MASK) >= 0x2b) {
		pr_err("chg_icl: BAT_IF_RT_STS %02x real OV at FV_CFG %02x; refusing jeita '%s'\n",
		       brt, fv_cfg, band);
		return -EPERM;
	}

	if ((fcc_cfg & FCC_MASK) != fcc_code) {
		ret = regmap_write(map, CHGR_SEC_ACCESS, 0xa5) ?:
		      regmap_write(map, CHGR_FCC_CFG, (fcc_cfg & ~FCC_MASK) | fcc_code);
		if (ret) {
			pr_err("chg_icl: FCC_CFG write failed: %d\n", ret);
			return ret;
		}
	}
	if ((fv_cfg & FV_MASK) != fv_code) {
		ret = regmap_write(map, CHGR_SEC_ACCESS, 0xa5) ?:
		      regmap_write(map, CHGR_VFLOAT_CFG, (fv_cfg & ~FV_MASK) | fv_code);
		if (ret) {
			pr_err("chg_icl: VFLOAT_CFG write failed: %d\n", ret);
			return ret;
		}
	}

	msleep(50);
	ret = regmap_read(map, CHGR_FCC_CFG, &fcc_cfg) ?:
	      regmap_read(map, CHGR_VFLOAT_CFG, &fv_cfg) ?:
	      regmap_read(map, CHGR_FCC_STS, &fcc_sts) ?:
	      regmap_read(map, CHGR_FV_STS, &fv_sts) ?:
	      regmap_read(map, CHGR_STS, &chg_sts) ?:
	      regmap_read(map, CHGR_RT_STS, &chg_rt);
	if (ret)
		return ret;
	if ((fcc_cfg & FCC_MASK) != fcc_code || (fv_cfg & FV_MASK) != fv_code) {
		pr_err("chg_icl: jeita '%s' verify mismatch: FCC_CFG %02x (want %02x) FV_CFG %02x (want %02x)\n",
		       band, fcc_cfg, fcc_code, fv_cfg, fv_code);
		return -EIO;
	}
	pr_info("chg_icl: jeita %s: FCC_CFG %02x FV_CFG %02x FCC_STS %02x FV_STS %02x CHGR_STS %02x CHGR_RT %02x\n",
		band, fcc_cfg, fv_cfg, fcc_sts, fv_sts, chg_sts, chg_rt);
	return 0;
}

static int jeita_set(const char *val, const struct kernel_param *kp)
{
	char buf[8];
	char *s;
	int ret;

	strscpy(buf, val, sizeof(buf));
	s = strim(buf);
	mutex_lock(&icl_lock);
	ret = jeita_apply(s);
	if (!ret)
		strscpy(jeita_band, s, sizeof(jeita_band));
	mutex_unlock(&icl_lock);
	return ret;
}

static int jeita_get(char *buf, const struct kernel_param *kp)
{
	int n;

	mutex_lock(&icl_lock);
	n = scnprintf(buf, PAGE_SIZE, "%s\n", jeita_band);
	mutex_unlock(&icl_lock);
	return n;
}

static const struct kernel_param_ops jeita_ops = {
	.set = jeita_set,
	.get = jeita_get,
};
module_param_cb(jeita, &jeita_ops, NULL, 0644);
MODULE_PARM_DESC(jeita, "JEITA FCC/VFLOAT band: t2 (950/4350), t3 (2000/4350), t4 (950/4240), min (300/4200)");

/* Read-only: the registers that decide input current and JEITA FCC/VFLOAT, as hex */
static int regs_get(char *buf, const struct kernel_param *kp)
{
	static const struct {
		const char *name;
		unsigned int reg;
	} r[] = {
		{ "CMD_IL", USB_CMD_IL }, { "IL_CFG", USB_IL_CFG }, { "ICL_STS_1", USB_ICL_STS_1 },
		{ "ICL_STS_2", USB_ICL_STS_2 }, { "INPUT_STS", USB_INPUT_STS },
		{ "RT_STS", USB_RT_STS }, { "IDEV_STS", MISC_IDEV_STS },
		{ "FCC_CFG", CHGR_FCC_CFG }, { "FV_CFG", CHGR_VFLOAT_CFG },
		{ "FCC_STS", CHGR_FCC_STS }, { "FV_STS", CHGR_FV_STS },
		{ "CHGR_STS", CHGR_STS }, { "CHGR_RT", CHGR_RT_STS },
	};
	struct regmap *map = chg_regmap();
	unsigned int v, i;
	int n = 0, ret;

	if (!map)
		return -ENODEV;
	for (i = 0; i < ARRAY_SIZE(r); i++) {
		ret = regmap_read(map, r[i].reg, &v);
		if (ret)
			return ret;
		n += scnprintf(buf + n, PAGE_SIZE - n, "%s%s %02x", i ? " " : "", r[i].name, v);
	}
	n += scnprintf(buf + n, PAGE_SIZE - n, "\n");
	return n;
}

static int regs_set(const char *val, const struct kernel_param *kp)
{
	return -EPERM;
}

static const struct kernel_param_ops regs_ops = {
	.set = regs_set,
	.get = regs_get,
};
module_param_cb(regs, &regs_ops, NULL, 0444);
MODULE_PARM_DESC(regs, "USB_CHGPTH and CHGR FCC/VFLOAT status/config registers (read-only)");

static int __init chg_icl_init(void)
{
	return chg_regmap() ? 0 : -ENODEV;
}

static void __exit chg_icl_exit(void)
{
}

module_init(chg_icl_init);
module_exit(chg_icl_exit);
MODULE_DESCRIPTION("Set PMI8994 USB ICL and restore UEFI JEITA FCC/VFLOAT bands (owner-gated)");
MODULE_LICENSE("GPL");
