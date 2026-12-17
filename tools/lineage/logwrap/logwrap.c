// logwrap: an /init wrapper for debugging Android's boot on the 950 XL (RAM-only, by kexec; #8).
// Android's ramdisk gets this as /cityman/init (tools/lineage/logwrap/make-ramdisk.sh), and the
// kernel command line gets rdinit=/cityman/init. Android's /init stays PID 1 (exec); a forked logger
// copies the whole kernel log into xbootldr at 128 MiB (past its FAT32, which ends at 120 MiB) every
// 0.25 s for 60 s, then every 1 s up to ~280 s, so the log survives the reset that ends a failed
// boot. Nothing it mounts is left when /init starts: first stage moves every mount at switch-root.
// Read it back from the Linux shell with tools/phone/logwrap-read.sh.
// Build (static arm64; the builder image lacks arm64 libc, so a throwaway container adds it), from
// the repo root in Git Bash, as one line:
//   MSYS_NO_PATHCONV=1 docker run --rm --cpus=2 --memory=2g -v "$(pwd -W)/tools/lineage/logwrap:/w"
//   -v "$(pwd -W)/out:/o" relumia-950xl-builder:latest sh -c 'apt-get update -qq &&
//   apt-get install -y -qq libc6-dev-arm64-cross && aarch64-linux-gnu-gcc -static -O2 -Wall
//   -o /o/logwrap /w/logwrap.c && aarch64-linux-gnu-strip /o/logwrap'
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/klog.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <time.h>
#include <unistd.h>

#define LOGMAX (4 << 20)
static char buf[LOGMAX + 8192];

static int readfile(const char *p, char *out, int max)
{
	int fd = open(p, O_RDONLY), n;
	if (fd < 0)
		return -1;
	n = read(fd, out, max - 1);
	close(fd);
	if (n < 0)
		return -1;
	out[n] = 0;
	return n;
}

// xbootldr = mmcblk1p41, 524288 sectors
static int open_xbootldr(void)
{
	char s[512];
	unsigned ma, mi;
	if (readfile("/cityman/sys/class/block/mmcblk1p41/uevent", s, sizeof(s)) < 0 ||
	    !strstr(s, "PARTNAME=xbootldr\n"))
		return -1;
	if (readfile("/cityman/sys/class/block/mmcblk1p41/size", s, sizeof(s)) < 0 ||
	    strcmp(s, "524288\n"))
		return -1;
	if (readfile("/cityman/sys/class/block/mmcblk1p41/dev", s, sizeof(s)) < 0 ||
	    sscanf(s, "%u:%u", &ma, &mi) != 2)
		return -1;
	unlink("/cityman/xb");
	if (mknod("/cityman/xb", S_IFBLK | 0600, makedev(ma, mi)))
		return -1;
	return open("/cityman/xb", O_WRONLY | O_SYNC | O_CLOEXEC);
}

static void snap(int fd, int i)
{
	struct timespec t;
	int len, n;
	clock_gettime(CLOCK_BOOTTIME, &t);
	len = snprintf(buf, 256, "=== cityman-logwrap i=%d up=%ld.%03ld\n", i, (long)t.tv_sec,
		       t.tv_nsec / 1000000);
	n = klogctl(3, buf + len, LOGMAX); // SYSLOG_ACTION_READ_ALL
	if (n > 0)
		len += n;
	len += snprintf(buf + len, 256, "\n=== cityman-logwrap END i=%d\n", i);
	memset(buf + len, 0, 4096);
	if (pwrite(fd, buf, len + 4096, 128LL << 20) > 0)
		fsync(fd);
}

int main(void)
{
	char *argv[] = { "/init", NULL };
	int fd = -1, i;

	mkdir("/cityman/sys", 0755);
	mount("sysfs", "/cityman/sys", "sysfs", 0, NULL);
	for (i = 0; i < 50 && fd < 0; i++) {	// the eMMC is usually up before /init runs
		fd = open_xbootldr();
		if (fd < 0)
			usleep(100000);
	}
	umount("/cityman/sys");
	if (fd >= 0 && fork() == 0) {
		signal(SIGTERM, SIG_IGN);
		signal(SIGHUP, SIG_IGN);
		signal(SIGINT, SIG_IGN);
		setsid();
		for (i = 0; i < 240 + 220; i++) {
			snap(fd, i);
			usleep(i < 240 ? 250000 : 1000000);
		}
		_exit(0);
	}
	if (fd >= 0)
		close(fd);
	execv("/init", argv);
	for (;;)
		pause();
}
