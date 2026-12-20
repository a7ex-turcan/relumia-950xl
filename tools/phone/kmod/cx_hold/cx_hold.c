// SPDX-License-Identifier: GPL-2.0
/*
 * cx_hold: hold an apps-side vote on one of the RPM's MSM8994 power domains (default VDD_CX,
 * PM8994 S1), for tests (#44).
 *
 * Nothing on the apps side votes CX before the ADSP's PAS proxy vote, so UEFI's apps-side CX
 * request stands until the PAS handover: its rpmpd power-off then sends CX enable=0 and the
 * apps' CX requirement is gone, while the bus, USB, SDCC, MDSS and the rest still run. This
 * module adds a consumer of rpmpd's domain at corner `corner` (1 ret, 2 svs_krait, 3 svs_soc,
 * 4 nom, 5 turbo, 6 super turbo), so the domain stays on through the handover.
 *
 *   insmod cx_hold.ko [corner=4] [domain=0]     (domain: MSM8994_VDDCX 0, VDDCX_AO 1)
 */
#include <linux/err.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/pm_domain.h>
#include <linux/pm_runtime.h>
#include <dt-bindings/power/qcom-rpmpd.h>

static int corner = 4;
module_param(corner, int, 0444);
MODULE_PARM_DESC(corner, "corner to hold, 1..6 (default 4, nominal)");
static int domain = MSM8994_VDDCX;
module_param(domain, int, 0444);
MODULE_PARM_DESC(domain, "rpmpd domain index (default MSM8994_VDDCX)");

static struct platform_device *pdev;

static int __init cx_hold_init(void)
{
	struct of_phandle_args args = { .args_count = 1 };
	int ret;

	if (corner < 1 || corner > 6)
		return -EINVAL;

	args.np = of_find_compatible_node(NULL, NULL, "qcom,msm8994-rpmpd");
	if (!args.np)
		return -ENODEV;
	args.args[0] = domain;

	pdev = platform_device_register_simple("cx_hold", -1, NULL, 0);
	if (IS_ERR(pdev)) {
		of_node_put(args.np);
		return PTR_ERR(pdev);
	}

	ret = of_genpd_add_device(&args, &pdev->dev);
	of_node_put(args.np);
	if (ret) {
		pr_err("cx_hold: of_genpd_add_device: %d\n", ret);
		goto err_unreg;
	}

	pm_runtime_enable(&pdev->dev);
	ret = dev_pm_genpd_set_performance_state(&pdev->dev, corner);
	if (ret) {
		pr_err("cx_hold: set_performance_state %d: %d\n", corner, ret);
		goto err_remove;
	}
	ret = pm_runtime_resume_and_get(&pdev->dev);
	if (ret) {
		pr_err("cx_hold: runtime resume: %d\n", ret);
		goto err_state;
	}

	pr_info("cx_hold: holding rpmpd domain %d at corner %d\n", domain, corner);
	return 0;

err_state:
	dev_pm_genpd_set_performance_state(&pdev->dev, 0);
err_remove:
	pm_runtime_disable(&pdev->dev);
	pm_genpd_remove_device(&pdev->dev);
err_unreg:
	platform_device_unregister(pdev);
	return ret;
}

static void __exit cx_hold_exit(void)
{
	pm_runtime_put_sync(&pdev->dev);
	dev_pm_genpd_set_performance_state(&pdev->dev, 0);
	pm_runtime_disable(&pdev->dev);
	pm_genpd_remove_device(&pdev->dev);
	platform_device_unregister(pdev);
	pr_info("cx_hold: released\n");
}

module_init(cx_hold_init);
module_exit(cx_hold_exit);
MODULE_DESCRIPTION("Hold an apps-side RPM power-domain vote (MSM8994 VDD_CX by default), for tests");
MODULE_LICENSE("GPL");
