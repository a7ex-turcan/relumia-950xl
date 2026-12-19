/* See libudev.h: the five calls rmtfs makes, read straight from sysfs. */
#include "libudev.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/sysmacros.h>

struct udev {
	int unused;
};

struct udev_device {
	char path[96];		/* /sys/dev/char/<major>:<minor> */
	char value[256];	/* the last sysattr read */
};

struct udev *udev_new(void)
{
	return calloc(1, sizeof(struct udev));
}

struct udev *udev_unref(struct udev *udev)
{
	free(udev);
	return NULL;
}

struct udev_device *udev_device_new_from_devnum(struct udev *udev, char type, dev_t devnum)
{
	struct udev_device *dev;

	(void)udev;
	dev = calloc(1, sizeof(*dev));
	if (!dev)
		return NULL;
	snprintf(dev->path, sizeof(dev->path), "/sys/dev/%s/%u:%u", type == 'b' ? "block" : "char",
		 major(devnum), minor(devnum));
	return dev;
}

const char *udev_device_get_sysattr_value(struct udev_device *dev, const char *sysattr)
{
	char file[160];
	FILE *f;
	size_t n;

	snprintf(file, sizeof(file), "%s/%s", dev->path, sysattr);
	f = fopen(file, "r");
	if (!f)
		return NULL;
	n = fread(dev->value, 1, sizeof(dev->value) - 1, f);
	fclose(f);
	while (n && (dev->value[n - 1] == '\n' || dev->value[n - 1] == ' '))
		n--;
	dev->value[n] = '\0';
	return dev->value;
}

struct udev_device *udev_device_unref(struct udev_device *dev)
{
	free(dev);
	return NULL;
}
