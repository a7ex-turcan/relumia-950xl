// SPDX-License-Identifier: GPL-2.0
/*
 * slim_id: a test driver for the WCD9330's two SLIMbus devices (#14), until a codec driver exists.
 * The SLIMbus core asks for a device's logical address after its driver's probe and then calls
 * device_status: this logs the address, and for the codec itself (device index 1) releases its
 * reset line (TLMM gpio68, from the DT) and reads its chip ID and version registers (0x04 to 0x08,
 * page 0, at value element 0x800 + the register, as tools/phone/slimprobe.c reads them).
 * Writes nothing to the codec.
 */
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/slimbus.h>

static int slim_id_probe(struct slim_device *sdev)
{
	struct gpio_desc *reset;

	dev_info(&sdev->dev, "probe: %04x:%04x device %u instance %u\n", sdev->e_addr.manf_id,
		 sdev->e_addr.prod_code, sdev->e_addr.dev_index, sdev->e_addr.instance);
	if (sdev->e_addr.dev_index != 1)
		return 0;
	/* reset: low 20 ms, then held high (released) while bound */
	reset = devm_gpiod_get_optional(&sdev->dev, "reset", GPIOD_OUT_HIGH);
	if (IS_ERR(reset))
		return PTR_ERR(reset);
	if (reset) {
		msleep(20);
		gpiod_set_value_cansleep(reset, 0);
		/* the codec has to sync to the bus and report present before the core's address query */
		msleep(100);
	}
	return 0;
}

static int slim_id_status(struct slim_device *sdev, enum slim_device_status status)
{
	u8 v[5];
	int i, ret;

	dev_info(&sdev->dev, "status %s, logical address 0x%x\n",
		 status == SLIM_DEVICE_STATUS_UP ? "up" : "down", sdev->laddr);
	if (status != SLIM_DEVICE_STATUS_UP || sdev->e_addr.dev_index != 1)
		return 0;
	for (i = 0; i < 5; i++) {
		ret = slim_readb(sdev, 0x800 + 0x04 + i);
		if (ret < 0) {
			dev_err(&sdev->dev, "register 0x%02x: %d\n", 0x04 + i, ret);
			return 0;
		}
		v[i] = ret;
	}
	dev_info(&sdev->dev, "chip ID %02x %02x %02x %02x, version %02x\n",
		 v[0], v[1], v[2], v[3], v[4]);
	return 0;
}

static const struct of_device_id slim_id_of_match[] = {
	{ .compatible = "slim217,130" },
	{ }
};
MODULE_DEVICE_TABLE(of, slim_id_of_match);

static struct slim_driver slim_id_driver = {
	.driver = {
		.name = "slim_id",
		.of_match_table = slim_id_of_match,
	},
	.probe = slim_id_probe,
	.device_status = slim_id_status,
};
module_slim_driver(slim_id_driver);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Log the WCD9330's SLIMbus addresses and chip ID (test)");
