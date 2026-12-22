// SPDX-License-Identifier: GPL-2.0
/*
 * hill_led: the Lumia 950 XL's rear flash IC as a torch LED (#17), tested as a module first.
 *
 * The IC is Microsoft's "Hill" (register 0x00 = 0x16, 0x01 = 0x02 on this unit), three LEDs, on
 * the camera's I2C (CCI master 0) at 0x30 (Windows' 8-bit 0x60). Its IO side is on LVS1, the
 * cameras' 1.8 V rail (the bus's pull-ups too): held only while the torch is on and during probe.
 *
 * The torch is Windows' own (qccamflash8994.sys, Hill_SetAssistLight): registers 2, 3, 4 (one per
 * LED) = 0xc0, 5 = 0x19, 6 = 0, 7 = 0, written in that order, then 8 = 0x06; off is 8 = 0x03.
 * Register 9 is a status byte, 0x0c a fault byte. Live, 22 Dec (by hand): ~157 mA from the
 * battery while on, no fault. Never written here: 8 = 0x05 and 0x0a/0x0b/0x0d, Windows' access to
 * the LED module's one-wire NVM (its calibration).
 *
 *   flash-led@30 {
 *           compatible = "microsoft,hill";
 *           reg = <0x30>;
 *           vio-supply = <&vreg_lvs1a_1p8>;
 *   };
 *
 * max_on_ms (module parameter, 0 = no limit) turns a torch off by itself after that long.
 *
 * The torch: an LED class device "white:torch" when the kernel has the LED class, otherwise (our
 * kernels until now: CONFIG_NEW_LEDS unset) a "torch" attribute (0/1) on the I2C device.
 */
#include <linux/delay.h>
#include <linux/i2c.h>
#include <linux/leds.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/regulator/consumer.h>
#include <linux/workqueue.h>

#define HILL_ID			0x00
#define HILL_ID_HILL		0x16
#define HILL_REV		0x01
#define HILL_CMD		0x08
#define HILL_CMD_TORCH		0x06
#define HILL_CMD_OFF		0x03
#define HILL_STATUS		0x09
#define HILL_FAULT		0x0c

static unsigned int max_on_ms;
module_param(max_on_ms, uint, 0644);
MODULE_PARM_DESC(max_on_ms, "turn the torch off by itself after this long (ms, 0 = never)");

struct hill {
	struct i2c_client *client;
	struct regulator *vio;
#if IS_ENABLED(CONFIG_LEDS_CLASS)
	struct led_classdev torch;
#endif
	struct delayed_work off_work;
	struct mutex lock;
	bool vio_on;
	bool on;
};

static const u8 hill_torch_seq[][2] = {
	{ 0x02, 0xc0 }, { 0x03, 0xc0 }, { 0x04, 0xc0 }, { 0x05, 0x19 },
	{ 0x06, 0x00 }, { 0x07, 0x00 }, { HILL_CMD, HILL_CMD_TORCH },
};

static int hill_vio(struct hill *h, bool on)
{
	int ret;

	if (on == h->vio_on)
		return 0;
	ret = on ? regulator_enable(h->vio) : regulator_disable(h->vio);
	if (ret)
		return ret;
	h->vio_on = on;
	if (on)
		usleep_range(1000, 2000);
	return 0;
}

static int hill_write(struct hill *h, u8 reg, u8 val)
{
	int ret = i2c_smbus_write_byte_data(h->client, reg, val);

	if (ret)
		dev_err(&h->client->dev, "write %02x <- %02x: %d\n", reg, val, ret);
	return ret;
}

/* with h->lock held */
static int hill_off_locked(struct hill *h)
{
	int ret = 0;

	if (h->on || h->vio_on)
		ret = hill_write(h, HILL_CMD, HILL_CMD_OFF);
	h->on = false;
	hill_vio(h, false);
	return ret;
}

static int hill_set(struct hill *h, bool b)
{
	int i, ret = 0;

	mutex_lock(&h->lock);
	if (!b) {
		ret = hill_off_locked(h);
		goto out;
	}
	if (h->on)
		goto out;
	ret = hill_vio(h, true);
	for (i = 0; !ret && i < ARRAY_SIZE(hill_torch_seq); i++)
		ret = hill_write(h, hill_torch_seq[i][0], hill_torch_seq[i][1]);
	if (ret) {
		/* whatever got written: the off command, then the rail */
		if (h->vio_on)
			i2c_smbus_write_byte_data(h->client, HILL_CMD, HILL_CMD_OFF);
		hill_vio(h, false);
		goto out;
	}
	h->on = true;
	ret = i2c_smbus_read_byte_data(h->client, HILL_FAULT);
	if (ret > 0)
		dev_warn(&h->client->dev, "fault byte %02x after torch on\n", ret);
	ret = 0;
	if (max_on_ms)
		mod_delayed_work(system_wq, &h->off_work, msecs_to_jiffies(max_on_ms));
out:
	mutex_unlock(&h->lock);
	return ret;
}

static void hill_off_work(struct work_struct *work)
{
	struct hill *h = container_of(to_delayed_work(work), struct hill, off_work);

	dev_info(&h->client->dev, "torch on for max_on_ms, turning it off\n");
	hill_set(h, false);
#if IS_ENABLED(CONFIG_LEDS_CLASS)
	h->torch.brightness = LED_OFF;
#endif
}

#if IS_ENABLED(CONFIG_LEDS_CLASS)
static int hill_torch_set(struct led_classdev *cdev, enum led_brightness b)
{
	return hill_set(container_of(cdev, struct hill, torch), b != LED_OFF);
}
#endif

static ssize_t torch_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct hill *h = dev_get_drvdata(dev);

	return sysfs_emit(buf, "%d\n", h->on);
}

static ssize_t torch_store(struct device *dev, struct device_attribute *attr,
			   const char *buf, size_t count)
{
	struct hill *h = dev_get_drvdata(dev);
	bool on;
	int ret = kstrtobool(buf, &on);

	if (ret)
		return ret;
	ret = hill_set(h, on);
	return ret ? ret : count;
}
static DEVICE_ATTR_RW(torch);

static int hill_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct hill *h;
	int id = -ENODEV, rev, i, ret;

	h = devm_kzalloc(dev, sizeof(*h), GFP_KERNEL);
	if (!h)
		return -ENOMEM;
	h->client = client;
	mutex_init(&h->lock);
	INIT_DELAYED_WORK(&h->off_work, hill_off_work);
	h->vio = devm_regulator_get(dev, "vio");
	if (IS_ERR(h->vio))
		return dev_err_probe(dev, PTR_ERR(h->vio), "no vio supply\n");

	ret = hill_vio(h, true);
	if (ret)
		return dev_err_probe(dev, ret, "vio on\n");
	for (i = 0; i < 2 && id < 0; i++)	/* Windows tries twice too */
		id = i2c_smbus_read_byte_data(client, HILL_ID);
	rev = i2c_smbus_read_byte_data(client, HILL_REV);
	hill_vio(h, false);
	if (id < 0)
		return dev_err_probe(dev, id, "no answer\n");
	if (id != HILL_ID_HILL)
		return dev_err_probe(dev, -ENODEV, "ID %02x, not Hill's %02x\n", id, HILL_ID_HILL);

	i2c_set_clientdata(client, h);
#if IS_ENABLED(CONFIG_LEDS_CLASS)
	h->torch.name = "white:torch";
	h->torch.max_brightness = 1;
	h->torch.brightness_set_blocking = hill_torch_set;
	h->torch.flags = LED_CORE_SUSPENDRESUME;
	ret = devm_led_classdev_register(dev, &h->torch);
	if (ret)
		return dev_err_probe(dev, ret, "LED class\n");
#endif
	ret = device_create_file(dev, &dev_attr_torch);
	if (ret)
		return ret;
	dev_info(dev, "Hill flash, ID %02x rev %02x: torch (%s)\n", id, rev,
		 IS_ENABLED(CONFIG_LEDS_CLASS) ? "white:torch" : "the torch attribute");
	return 0;
}

static void hill_remove(struct i2c_client *client)
{
	struct hill *h = i2c_get_clientdata(client);

	device_remove_file(&client->dev, &dev_attr_torch);
	cancel_delayed_work_sync(&h->off_work);
	mutex_lock(&h->lock);
	hill_off_locked(h);
	mutex_unlock(&h->lock);
}

static void hill_shutdown(struct i2c_client *client)
{
	hill_remove(client);
}

static const struct of_device_id hill_of_match[] = {
	{ .compatible = "microsoft,hill" },
	{ }
};
MODULE_DEVICE_TABLE(of, hill_of_match);

static struct i2c_driver hill_driver = {
	.driver = {
		.name = "hill-led",
		.of_match_table = hill_of_match,
	},
	.probe = hill_probe,
	.remove = hill_remove,
	.shutdown = hill_shutdown,
};
module_i2c_driver(hill_driver);

MODULE_DESCRIPTION("Lumia 950 XL rear flash (Microsoft Hill) as a torch");
MODULE_LICENSE("GPL");
