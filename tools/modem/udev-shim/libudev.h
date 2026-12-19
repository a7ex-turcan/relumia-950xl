/*
 * The five libudev calls rmtfs makes (sharedmem.c), and nothing more: our RAM-only Linux has no udev, and a
 * static libudev does not exist. A device is its sysfs directory, /sys/dev/char/<major>:<minor>, and a
 * sysattr is a file in it, read once and kept until the device is let go.
 */
#ifndef RELUMIA_LIBUDEV_SHIM_H
#define RELUMIA_LIBUDEV_SHIM_H

#include <sys/types.h>

struct udev;
struct udev_device;

struct udev *udev_new(void);
struct udev *udev_unref(struct udev *udev);
struct udev_device *udev_device_new_from_devnum(struct udev *udev, char type, dev_t devnum);
const char *udev_device_get_sysattr_value(struct udev_device *dev, const char *sysattr);
struct udev_device *udev_device_unref(struct udev_device *dev);

#endif
