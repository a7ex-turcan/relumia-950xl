// SPDX-License-Identifier: GPL-2.0-only
/*
 * pn54x_i2c: the Lumia 950 XL's PN547 NFC controller as the /dev/pn54x
 * character device Android's NXP NFC HAL (hardware/nxp/nfc) expects (#15).
 *
 * Not a test module: this is Android's NFC driver. Mainline's nxp-nci binds the
 * same DT node for the Linux shell, where the kernel's NCI core talks to the
 * chip; Android's NFC stack speaks NCI from userspace through the HAL instead,
 * which reads and writes raw NCI frames here. Load one of the two, never both.
 *
 * The interface is the downstream pn544/pn5xx one the HAL was written for:
 *  - read():  waits for the controller's IRQ, then reads the requested number of
 *             bytes over I2C (the HAL reads a frame's header, then its payload)
 *  - write(): one NCI (or firmware download) frame over I2C
 *  - poll():  readable while the IRQ is asserted
 *  - ioctl PN544_SET_PWR: 0 off, 1 on, 2 on in firmware download mode
 *  - the eSE ioctls are accepted and do nothing (no eSE on this phone)
 *
 * Wiring (the DT's pn547 node, cityman-nfc.dtsi): I2C6 0x28, IRQ TLMM 29
 * (active high, held until the frame is read), VEN TLMM 30 (enable-gpios),
 * FW_DL TLMM 94 (firmware-gpios), and the PMIC's BB_CLK2 in pin-control mode as
 * the reference clock (patch 0201 has nxp-nci take the same clock).
 *
 * The IRQ is taken level-high: the handler masks it and flags data, and every
 * read unmasks it again, so a frame read in two parts (header, payload) finds
 * the line still high and the flag set again for the second part.
 */
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/fs.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/interrupt.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/poll.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/uaccess.h>
#include <linux/wait.h>

#define PN54X_MAGIC			0xE9
#define PN544_SET_PWR			_IOW(PN54X_MAGIC, 0x01, unsigned int)
#define P61_SET_SPI_PWR			_IOW(PN54X_MAGIC, 0x02, unsigned int)
#define P61_GET_PWR_STATUS		_IOR(PN54X_MAGIC, 0x03, unsigned int)
#define P61_SET_WIRED_ACCESS		_IOW(PN54X_MAGIC, 0x04, unsigned int)
#define P544_SET_NFC_SERVICE_PID	_IOW(PN54X_MAGIC, 0x05, unsigned int)
#define P544_GET_ESE_ACCESS		_IOW(PN54X_MAGIC, 0x06, unsigned int)
#define P544_SET_POWER_SCHEME		_IOW(PN54X_MAGIC, 0x07, unsigned int)
#define P544_REL_SVDD_WAIT		_IOW(PN54X_MAGIC, 0x08, unsigned int)
#define PN544_SET_DWNLD_STATUS		_IOW(PN54X_MAGIC, 0x09, unsigned int)
#define P544_REL_DWPONOFF_WAIT		_IOW(PN54X_MAGIC, 0x0A, unsigned int)

/* An NCI frame is at most 3 + 255 bytes, a firmware download frame 2 + 1023 + 2 */
#define PN54X_MAX_BUF			1100

struct pn54x {
	struct i2c_client *client;
	struct miscdevice misc;
	struct gpio_desc *ven;
	struct gpio_desc *fw;
	struct mutex read_lock;
	struct mutex write_lock;
	wait_queue_head_t wq;
	spinlock_t irq_lock;
	bool irq_enabled;	/* masked from the IRQ until the next read */
	bool pending;		/* the controller has data */
	u8 rbuf[PN54X_MAX_BUF];
	u8 wbuf[PN54X_MAX_BUF];
};

static struct pn54x *to_pn54x(struct file *f)
{
	return container_of(f->private_data, struct pn54x, misc);
}

static irqreturn_t pn54x_irq(int irq, void *data)
{
	struct pn54x *pn = data;
	unsigned long flags;

	spin_lock_irqsave(&pn->irq_lock, flags);
	if (pn->irq_enabled) {
		disable_irq_nosync(irq);
		pn->irq_enabled = false;
	}
	pn->pending = true;
	spin_unlock_irqrestore(&pn->irq_lock, flags);
	wake_up_interruptible(&pn->wq);
	return IRQ_HANDLED;
}

/* Forget the flag and unmask: a line still high raises it again at once */
static void pn54x_rearm(struct pn54x *pn)
{
	unsigned long flags;

	spin_lock_irqsave(&pn->irq_lock, flags);
	pn->pending = false;
	if (!pn->irq_enabled) {
		pn->irq_enabled = true;
		enable_irq(pn->client->irq);
	}
	spin_unlock_irqrestore(&pn->irq_lock, flags);
}

static int pn54x_set_power(struct pn54x *pn, unsigned long level)
{
	struct device *dev = &pn->client->dev;

	switch (level) {
	case 0:		/* off */
		gpiod_set_value_cansleep(pn->fw, 0);
		gpiod_set_value_cansleep(pn->ven, 0);
		msleep(20);
		break;
	case 1:		/* on */
		gpiod_set_value_cansleep(pn->fw, 0);
		gpiod_set_value_cansleep(pn->ven, 1);
		msleep(20);
		break;
	case 2:		/* on, in firmware download mode: needs a reset with FW_DL high */
		if (!pn->fw)
			return -EOPNOTSUPP;
		gpiod_set_value_cansleep(pn->ven, 1);
		gpiod_set_value_cansleep(pn->fw, 1);
		msleep(20);
		gpiod_set_value_cansleep(pn->ven, 0);
		msleep(50);
		gpiod_set_value_cansleep(pn->ven, 1);
		msleep(20);
		break;
	default:
		return -EINVAL;
	}
	dev_dbg(dev, "power %lu\n", level);
	/* whatever the controller had to say before is gone */
	pn54x_rearm(pn);
	return 0;
}

static ssize_t pn54x_read(struct file *f, char __user *ubuf, size_t count,
			  loff_t *off)
{
	struct pn54x *pn = to_pn54x(f);
	int ret;

	if (count > PN54X_MAX_BUF)
		count = PN54X_MAX_BUF;
	if (!count)
		return 0;

	if (mutex_lock_interruptible(&pn->read_lock))
		return -ERESTARTSYS;

	if (!READ_ONCE(pn->pending)) {
		if (f->f_flags & O_NONBLOCK) {
			ret = -EAGAIN;
			goto out;
		}
		ret = wait_event_interruptible(pn->wq, READ_ONCE(pn->pending));
		if (ret)
			goto out;
	}

	ret = i2c_master_recv(pn->client, pn->rbuf, count);
	pn54x_rearm(pn);
	if (ret < 0)
		goto out;
	if (copy_to_user(ubuf, pn->rbuf, ret))
		ret = -EFAULT;
out:
	mutex_unlock(&pn->read_lock);
	return ret;
}

static ssize_t pn54x_write(struct file *f, const char __user *ubuf,
			   size_t count, loff_t *off)
{
	struct pn54x *pn = to_pn54x(f);
	int ret;

	if (count > PN54X_MAX_BUF)
		return -EINVAL;
	if (!count)
		return 0;

	if (mutex_lock_interruptible(&pn->write_lock))
		return -ERESTARTSYS;

	if (copy_from_user(pn->wbuf, ubuf, count)) {
		ret = -EFAULT;
		goto out;
	}
	ret = i2c_master_send(pn->client, pn->wbuf, count);
	if (ret < 0) {
		/* the first access wakes a controller in standby, which NACKs it */
		usleep_range(10000, 12000);
		ret = i2c_master_send(pn->client, pn->wbuf, count);
	}
	if (ret >= 0 && ret != count)
		ret = -EIO;
out:
	mutex_unlock(&pn->write_lock);
	return ret;
}

static __poll_t pn54x_poll(struct file *f, poll_table *wait)
{
	struct pn54x *pn = to_pn54x(f);
	__poll_t mask = EPOLLOUT | EPOLLWRNORM;

	poll_wait(f, &pn->wq, wait);
	if (READ_ONCE(pn->pending))
		mask |= EPOLLIN | EPOLLRDNORM;
	return mask;
}

static long pn54x_ioctl(struct file *f, unsigned int cmd, unsigned long arg)
{
	struct pn54x *pn = to_pn54x(f);

	switch (cmd) {
	case PN544_SET_PWR:
		return pn54x_set_power(pn, arg);
	case P61_GET_PWR_STATUS:
		return 0;	/* no eSE, never powered */
	case P61_SET_SPI_PWR:
	case P61_SET_WIRED_ACCESS:
	case P544_SET_NFC_SERVICE_PID:
	case P544_GET_ESE_ACCESS:
	case P544_SET_POWER_SCHEME:
	case P544_REL_SVDD_WAIT:
	case PN544_SET_DWNLD_STATUS:
	case P544_REL_DWPONOFF_WAIT:
		return 0;	/* eSE bookkeeping: nothing to do without one */
	default:
		return -ENOTTY;
	}
}

static const struct file_operations pn54x_fops = {
	.owner		= THIS_MODULE,
	.read		= pn54x_read,
	.write		= pn54x_write,
	.poll		= pn54x_poll,
	.unlocked_ioctl	= pn54x_ioctl,
	.compat_ioctl	= pn54x_ioctl,	/* every argument is a plain value */
};

static int pn54x_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct clk *clk;
	struct pn54x *pn;
	int ret;

	if (!client->irq)
		return dev_err_probe(dev, -ENXIO, "no IRQ\n");

	pn = devm_kzalloc(dev, sizeof(*pn), GFP_KERNEL);
	if (!pn)
		return -ENOMEM;
	pn->client = client;
	mutex_init(&pn->read_lock);
	mutex_init(&pn->write_lock);
	init_waitqueue_head(&pn->wq);
	spin_lock_init(&pn->irq_lock);
	pn->irq_enabled = true;

	/* BB_CLK2, pin-controlled: it only runs while the controller asks for it */
	clk = devm_clk_get_optional_enabled(dev, NULL);
	if (IS_ERR(clk))
		return dev_err_probe(dev, PTR_ERR(clk), "clock\n");

	pn->ven = devm_gpiod_get(dev, "enable", GPIOD_OUT_LOW);
	if (IS_ERR(pn->ven))
		return dev_err_probe(dev, PTR_ERR(pn->ven), "enable GPIO\n");
	pn->fw = devm_gpiod_get_optional(dev, "firmware", GPIOD_OUT_LOW);
	if (IS_ERR(pn->fw))
		return dev_err_probe(dev, PTR_ERR(pn->fw), "firmware GPIO\n");

	ret = devm_request_irq(dev, client->irq, pn54x_irq, IRQF_TRIGGER_HIGH,
			       "pn54x", pn);
	if (ret)
		return dev_err_probe(dev, ret, "IRQ %d\n", client->irq);

	pn->misc.minor = MISC_DYNAMIC_MINOR;
	pn->misc.name = "pn54x";
	pn->misc.fops = &pn54x_fops;
	pn->misc.parent = dev;
	ret = misc_register(&pn->misc);
	if (ret)
		return dev_err_probe(dev, ret, "misc device\n");

	i2c_set_clientdata(client, pn);
	dev_info(dev, "PN54x as /dev/pn54x for the NXP NFC HAL\n");
	return 0;
}

static void pn54x_remove(struct i2c_client *client)
{
	struct pn54x *pn = i2c_get_clientdata(client);

	misc_deregister(&pn->misc);
	gpiod_set_value_cansleep(pn->fw, 0);
	gpiod_set_value_cansleep(pn->ven, 0);
}

/*
 * The same compatible as nxp-nci on purpose, and no MODULE_DEVICE_TABLE: the
 * module is only ever loaded by name (Android's modules.load), never by alias.
 */
static const struct of_device_id pn54x_of_match[] = {
	{ .compatible = "nxp,nxp-nci-i2c" },
	{ }
};

static struct i2c_driver pn54x_driver = {
	.driver = {
		.name = "pn54x_i2c",
		.of_match_table = pn54x_of_match,
	},
	.probe = pn54x_probe,
	.remove = pn54x_remove,
};
module_i2c_driver(pn54x_driver);

MODULE_DESCRIPTION("PN54x NFC controller as /dev/pn54x for Android's NXP HAL");
MODULE_LICENSE("GPL");
