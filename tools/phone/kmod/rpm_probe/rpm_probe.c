// SPDX-License-Identifier: GPL-2.0
/*
 * rpm_probe: send single RPM requests by hand and report the RPM's answer (#9).
 *
 * Diagnostic only, for the GPU bring-up: does the MSM8994 RPM accept a voltage ("uv")
 * and enable ("swen") request from the apps processor for PMI8994 S2 (VDD_GFX, resource
 * smpb 2), and a rate request for the OCMEM GX clock (clk2 id 2)? A rejected request
 * comes back as an error code here instead of failing a regulator or clock driver's
 * probe at boot. The PMI8994 S2 write itself is the RPM's; this module never touches
 * a PMIC register. The SPMI regulator's sysfs state (pmic@3 s2) shows the result.
 *
 * Params (each request is sent only if set, active set, in this order):
 *   s2_uv=<uV>     smpb2 "uv"      (16 Dec: the RPM resets the whole phone at once: S2 is
 *                                    corner-managed, never send this)
 *   s2_corn=<n>    smpb2 "corn"    (what rpmpd's MSM8994_VDDGFX sends; 1 retention ... 6)
 *   s2_en=0|1      smpb2 "swen"
 *   gfx_khz=<k>    clk2 id 1 "KHz" (gfx3d_clk_src, the GPU core clock the RPM runs)
 *   ocmem_khz=<k>  clk2 id 2 "KHz"
 * The module always fails to load (-ENODEV): nothing stays behind.
 */
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/soc/qcom/smd-rpm.h>

static int s2_uv = -1, s2_corn = -1, s2_en = -1, gfx_khz = -1, ocmem_khz = -1;
module_param(gfx_khz, int, 0444);
module_param(s2_uv, int, 0444);
module_param(s2_corn, int, 0444);
module_param(s2_en, int, 0444);
module_param(ocmem_khz, int, 0444);

#define KEY_UV		0x00007675	/* "uv" */
#define KEY_SWEN	0x6e657773	/* "swen" */
#define KEY_CORN	0x6e726f63	/* "corn" */
#define KEY_KHZ		0x007a484b	/* "KHz" */

struct req { __le32 key, nbytes, value; };

static int send(struct qcom_smd_rpm *rpm, u32 type, u32 id, u32 key, u32 val, const char *what)
{
	struct req r = { cpu_to_le32(key), cpu_to_le32(4), cpu_to_le32(val) };
	int ret = qcom_rpm_smd_write(rpm, QCOM_SMD_RPM_ACTIVE_STATE, type, id, &r, sizeof(r));

	pr_info("rpm_probe: %s = %u -> %d\n", what, val, ret);
	return ret;
}

static int __init rpm_probe_init(void)
{
	struct device_node *np;
	struct platform_device *pdev;
	struct qcom_smd_rpm *rpm;

	/* any child of rpm-requests: its parent's drvdata is the RPM handle */
	np = of_find_compatible_node(NULL, NULL, "qcom,rpm-pmi8994-regulators");
	if (!np)
		return -ENODEV;
	pdev = of_find_device_by_node(np);
	of_node_put(np);
	if (!pdev || !pdev->dev.parent)
		return -ENODEV;
	rpm = dev_get_drvdata(pdev->dev.parent);
	put_device(&pdev->dev);
	if (!rpm) {
		pr_err("rpm_probe: no RPM handle\n");
		return -ENODEV;
	}

	if (s2_uv >= 0)
		send(rpm, QCOM_SMD_RPM_SMPB, 2, KEY_UV, s2_uv, "smpb2 uv");
	if (s2_corn >= 0)
		send(rpm, QCOM_SMD_RPM_SMPB, 2, KEY_CORN, s2_corn, "smpb2 corn");
	if (s2_en >= 0)
		send(rpm, QCOM_SMD_RPM_SMPB, 2, KEY_SWEN, s2_en, "smpb2 swen");
	if (gfx_khz >= 0)
		send(rpm, QCOM_SMD_RPM_MEM_CLK, 1, KEY_KHZ, gfx_khz, "clk2 id1 (gfx3d) KHz");
	if (ocmem_khz >= 0)
		send(rpm, QCOM_SMD_RPM_MEM_CLK, 2, KEY_KHZ, ocmem_khz, "clk2 id2 (ocmemgx) KHz");
	return 0;
}
module_init(rpm_probe_init);
static void __exit rpm_probe_exit(void) {}
module_exit(rpm_probe_exit);
MODULE_DESCRIPTION("relumia-950xl: single RPM requests by hand (diagnostic)");
MODULE_LICENSE("GPL");
