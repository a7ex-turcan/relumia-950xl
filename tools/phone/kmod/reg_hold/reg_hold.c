// SPDX-License-Identifier: GPL-2.0
/*
 * reg_hold: keeps a regulator on for RAM-only tests, from a DT node an overlay adds (dtov):
 *
 *   cityman-cam-vio {
 *           compatible = "cityman,reg-hold";
 *           vdd-supply = <&vreg_lvs1a_1p8>;
 *   };
 *
 * Probe enables "vdd", remove (rmmod, or dtov taking the overlay away) disables it. A
 * regulator-fixed with vin-supply and regulator-always-on did not do it from an overlay (22 Dec:
 * LVS1 stayed off, its use count 0), and this kernel has no userspace-consumer driver.
 */
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/regulator/consumer.h>

struct reg_hold {
	struct regulator *vdd;
};

static int reg_hold_probe(struct platform_device *pdev)
{
	struct reg_hold *h;
	int ret;

	h = devm_kzalloc(&pdev->dev, sizeof(*h), GFP_KERNEL);
	if (!h)
		return -ENOMEM;
	h->vdd = devm_regulator_get(&pdev->dev, "vdd");
	if (IS_ERR(h->vdd))
		return dev_err_probe(&pdev->dev, PTR_ERR(h->vdd), "no vdd supply\n");
	ret = regulator_enable(h->vdd);
	if (ret)
		return dev_err_probe(&pdev->dev, ret, "enable failed\n");
	platform_set_drvdata(pdev, h);
	dev_info(&pdev->dev, "vdd on (%d uV)\n", regulator_get_voltage(h->vdd));
	return 0;
}

static void reg_hold_remove(struct platform_device *pdev)
{
	struct reg_hold *h = platform_get_drvdata(pdev);

	regulator_disable(h->vdd);
	dev_info(&pdev->dev, "vdd off\n");
}

static const struct of_device_id reg_hold_of_match[] = {
	{ .compatible = "cityman,reg-hold" },
	{ }
};
MODULE_DEVICE_TABLE(of, reg_hold_of_match);

static struct platform_driver reg_hold_driver = {
	.probe = reg_hold_probe,
	.remove_new = reg_hold_remove,
	.driver = {
		.name = "cityman-reg-hold",
		.of_match_table = reg_hold_of_match,
	},
};
module_platform_driver(reg_hold_driver);

MODULE_DESCRIPTION("Keeps a regulator on for RAM-only tests");
MODULE_LICENSE("GPL");
