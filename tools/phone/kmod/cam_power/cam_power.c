// SPDX-License-Identifier: GPL-2.0
/*
 * Power a camera module up the way Windows' PEP does (#16), so that its sensor can be identified
 * over the CCI: the supplies in the DT's order (supply-names), then the master clock at its
 * assigned rate on its pin, then the optional enable (reset) line high, then a settle delay. Probe powers it up and holds it; remove (rmmod)
 * powers it down in reverse. A test tool for the bring-up, nothing more: no streaming, no
 * register access of its own.
 *
 * The rear camera, from Windows' PEP (ACPI \_SB.CAMS, D0): LDO23 2.85 V, LDO29 2.85 V, LDO25
 * 1.15 V, LVS1 1.8 V, the CSI0 clocks, camss_mclk0 at 9.6 MHz on GPIO 13, 25 ms. The front camera
 * (\_SB.CAMF): LDO17 2.8 V, LVS1, the CSI2 clocks, camss_mclk2 at 9.6 MHz on GPIO 15, GPIO 104
 * high, 3 ms; off: GPIO 104 low first.
 */
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/regulator/consumer.h>

#define CAM_MAX_SUPPLIES 6

struct cam_power {
	struct device *dev;
	struct regulator_bulk_data supplies[CAM_MAX_SUPPLIES];
	int num_supplies;
	struct clk_bulk_data *clks;
	int num_clks;
	struct gpio_desc *enable;
	u32 settle_ms;
};

static int cam_power_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct cam_power *cp;
	const char *name;
	int i, ret;

	cp = devm_kzalloc(dev, sizeof(*cp), GFP_KERNEL);
	if (!cp)
		return -ENOMEM;
	cp->dev = dev;
	platform_set_drvdata(pdev, cp);

	cp->num_supplies = of_property_count_strings(dev->of_node, "supply-names");
	if (cp->num_supplies < 0 || cp->num_supplies > CAM_MAX_SUPPLIES)
		return dev_err_probe(dev, -EINVAL, "supply-names: %d\n", cp->num_supplies);
	for (i = 0; i < cp->num_supplies; i++) {
		of_property_read_string_index(dev->of_node, "supply-names", i, &name);
		cp->supplies[i].supply = name;
	}
	ret = devm_regulator_bulk_get(dev, cp->num_supplies, cp->supplies);
	if (ret)
		return dev_err_probe(dev, ret, "supplies\n");

	cp->num_clks = devm_clk_bulk_get_all(dev, &cp->clks);
	if (cp->num_clks < 0)
		return dev_err_probe(dev, cp->num_clks, "clocks\n");
	of_property_read_u32(dev->of_node, "settle-ms", &cp->settle_ms);
	cp->enable = devm_gpiod_get_optional(dev, "enable", GPIOD_OUT_LOW);
	if (IS_ERR(cp->enable))
		return dev_err_probe(dev, PTR_ERR(cp->enable), "enable gpio\n");

	/* the CAMSS_TOP GDSC, for the camss clocks */
	pm_runtime_enable(dev);
	ret = pm_runtime_resume_and_get(dev);
	if (ret) {
		dev_err(dev, "power domain: %d\n", ret);
		goto err_rpm;
	}

	/* one at a time, in order, as the PEP does */
	for (i = 0; i < cp->num_supplies; i++) {
		ret = regulator_enable(cp->supplies[i].consumer);
		if (ret) {
			dev_err(dev, "%s: %d\n", cp->supplies[i].supply, ret);
			goto err_supplies;
		}
		dev_info(dev, "%s on (%d uV)\n", cp->supplies[i].supply,
			 regulator_get_voltage(cp->supplies[i].consumer));
		usleep_range(1000, 1500);
	}

	ret = clk_bulk_prepare_enable(cp->num_clks, cp->clks);
	if (ret) {
		dev_err(dev, "clocks: %d\n", ret);
		goto err_supplies;
	}
	for (i = 0; i < cp->num_clks; i++)
		dev_info(dev, "clock %s at %lu Hz\n", cp->clks[i].id, clk_get_rate(cp->clks[i].clk));

	if (cp->enable) {
		usleep_range(1000, 1500);
		gpiod_set_value_cansleep(cp->enable, 1);
		dev_info(dev, "enable line high\n");
	}
	msleep(cp->settle_ms);
	dev_info(dev, "powered up\n");
	return 0;

err_supplies:
	while (--i >= 0)
		regulator_disable(cp->supplies[i].consumer);
	pm_runtime_put_sync(dev);
err_rpm:
	pm_runtime_disable(dev);
	return ret;
}

static void cam_power_remove(struct platform_device *pdev)
{
	struct cam_power *cp = platform_get_drvdata(pdev);
	int i;

	if (cp->enable) {
		gpiod_set_value_cansleep(cp->enable, 0);
		usleep_range(1000, 1500);
	}
	clk_bulk_disable_unprepare(cp->num_clks, cp->clks);
	for (i = cp->num_supplies - 1; i >= 0; i--)
		regulator_disable(cp->supplies[i].consumer);
	pm_runtime_put_sync(cp->dev);
	pm_runtime_disable(cp->dev);
	dev_info(cp->dev, "powered down\n");
}

static const struct of_device_id cam_power_of_match[] = {
	{ .compatible = "cityman,cam-power" },
	{ }
};
MODULE_DEVICE_TABLE(of, cam_power_of_match);

static struct platform_driver cam_power_driver = {
	.probe = cam_power_probe,
	.remove = cam_power_remove,
	.driver = {
		.name = "cam-power",
		.of_match_table = cam_power_of_match,
	},
};
module_platform_driver(cam_power_driver);

MODULE_DESCRIPTION("Power a camera module up as Windows does, for its identification (cityman)");
MODULE_LICENSE("GPL");
