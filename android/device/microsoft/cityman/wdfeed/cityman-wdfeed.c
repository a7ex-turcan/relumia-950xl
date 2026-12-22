// SPDX-FileCopyrightText: relumia-950xl contributors
// SPDX-License-Identifier: Apache-2.0
//
// cityman-wdfeed: feeds the PM8994's PON watchdog (pm8916_wdt, built into Android's kernel) from
// Android's userspace.
//
// The PMIC watchdog is the one that resets this phone reliably (the APSS watchdog that watchdogd
// feeds takes ~4 min to bite when idle). Before the jump into Android, the Linux shell's initramfs
// arms it; Android's kernel finds it running and feeds it itself until userspace opens it, for
// watchdog.open_timeout seconds (the kernel command line). This opens it from post-fs on, after
// the module load, so a boot that hangs before that point, or a kernel that hangs later, ends in a
// PMIC bite (POFF1 0x04), and the next boot is the Linux shell's (20 Dec 2026: a boot hung with no
// USB and a dark screen for 1.5 h, until the owner restarted the phone). Opening the device also
// starts the watchdog if nothing armed it before.
//
// Timeout 60 s, a keepalive every 10 s. On SIGTERM (Android's shutdown) it sets the timeout to the
// 127 s maximum and exits without the magic close, so the watchdog stays armed through the rest of
// the shutdown and a reset that hangs (the firmware's reset leaves it off). The device is found by its driver
// (pm8916-wdt), never by number: opening the wrong one would start it. Logs to the kernel log.

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/watchdog.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define TIMEOUT 60
#define INTERVAL 10
#define SHUTDOWN_TIMEOUT 127

static volatile sig_atomic_t stop;

static void on_term(int sig) {
    (void)sig;
    stop = 1;
}

static void klog(const char *msg) {
    int fd = open("/dev/kmsg", O_WRONLY | O_CLOEXEC);
    if (fd < 0) return;
    dprintf(fd, "cityman-wdfeed: %s\n", msg);
    close(fd);
}

// /dev/watchdogN of the pm8916-wdt driver, or -1
static int find_pmic_watchdog(char *dev, size_t len) {
    DIR *d = opendir("/sys/class/watchdog");
    struct dirent *e;
    int found = -1;
    if (!d) return -1;
    while ((e = readdir(d)) != NULL) {
        char link[256], target[256];
        ssize_t n;
        if (strncmp(e->d_name, "watchdog", 8) != 0) continue;
        snprintf(link, sizeof(link), "/sys/class/watchdog/%s/device/driver", e->d_name);
        n = readlink(link, target, sizeof(target) - 1);
        if (n <= 0) continue;
        target[n] = 0;
        const char *base = strrchr(target, '/');
        if (strcmp(base ? base + 1 : target, "pm8916-wdt") != 0) continue;
        snprintf(dev, len, "/dev/%s", e->d_name);
        found = 0;
        break;
    }
    closedir(d);
    return found;
}

int main(void) {
    char dev[64], msg[128];
    int fd, t = TIMEOUT;
    struct sigaction sa;

    if (find_pmic_watchdog(dev, sizeof(dev)) != 0) {
        klog("no pm8916-wdt watchdog: nothing to feed");
        for (;;) pause();
    }
    fd = open(dev, O_WRONLY | O_CLOEXEC);
    if (fd < 0) {
        snprintf(msg, sizeof(msg), "cannot open %s: %s", dev, strerror(errno));
        klog(msg);
        for (;;) pause();
    }
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_term;
    sigaction(SIGTERM, &sa, NULL);
    if (ioctl(fd, WDIOC_SETTIMEOUT, &t) != 0) t = -1;
    snprintf(msg, sizeof(msg), "feeding %s, timeout %d s, every %d s", dev, t, INTERVAL);
    klog(msg);
    while (!stop) {
        ioctl(fd, WDIOC_KEEPALIVE, 0);
        sleep(INTERVAL);
    }
    t = SHUTDOWN_TIMEOUT;
    ioctl(fd, WDIOC_SETTIMEOUT, &t);
    klog("SIGTERM: timeout 127 s, left armed for the shutdown");
    return 0;
}
