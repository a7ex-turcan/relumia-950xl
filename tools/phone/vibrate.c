/*
 * vibrate: play a force-feedback rumble on the phone's vibration motor (#10).
 *   vibrate [ms] [strength 1-100]       default 500 ms at 100
 * Finds the input device named "pmi8994-haptics" (patch 0202), uploads an FF_RUMBLE
 * effect of that length and magnitude, plays it once and waits for it to end.
 * Build (static, aarch64; needs libc6-dev-arm64-cross in the builder):
 *   aarch64-linux-gnu-gcc -O2 -static -o vibrate vibrate.c
 */
#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

static int find_dev(char *path, size_t len)
{
	DIR *d = opendir("/sys/class/input");
	struct dirent *e;
	char p[300], name[128];

	if (!d)
		return -1;
	while ((e = readdir(d))) {
		FILE *f;

		if (strncmp(e->d_name, "event", 5))
			continue;
		snprintf(p, sizeof(p), "/sys/class/input/%s/device/name", e->d_name);
		f = fopen(p, "r");
		if (!f)
			continue;
		if (fgets(name, sizeof(name), f) && !strncmp(name, "pmi8994-haptics", 15)) {
			fclose(f);
			snprintf(path, len, "/dev/input/%s", e->d_name);
			closedir(d);
			return 0;
		}
		fclose(f);
	}
	closedir(d);
	return -1;
}

int main(int argc, char **argv)
{
	int ms = argc > 1 ? atoi(argv[1]) : 500;
	int strength = argc > 2 ? atoi(argv[2]) : 100;
	struct ff_effect eff;
	struct input_event ev;
	struct timespec ts;
	char path[64];
	int fd;

	if (ms < 1 || ms > 5000 || strength < 1 || strength > 100) {
		fprintf(stderr, "usage: vibrate [ms 1-5000] [strength 1-100]\n");
		return 2;
	}
	if (find_dev(path, sizeof(path))) {
		fprintf(stderr, "no pmi8994-haptics input device\n");
		return 1;
	}
	fd = open(path, O_RDWR);
	if (fd < 0) {
		perror(path);
		return 1;
	}

	memset(&eff, 0, sizeof(eff));
	eff.type = FF_RUMBLE;
	eff.id = -1;
	eff.replay.length = ms;
	eff.u.rumble.strong_magnitude = (unsigned)strength * 0xffff / 100;
	if (ioctl(fd, EVIOCSFF, &eff) < 0) {
		perror("EVIOCSFF");
		return 1;
	}

	memset(&ev, 0, sizeof(ev));
	ev.type = EV_FF;
	ev.code = eff.id;
	ev.value = 1;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	if (write(fd, &ev, sizeof(ev)) != sizeof(ev)) {
		perror("play");
		return 1;
	}
	printf("%s: playing %d ms at %d%% from %ld.%03ld\n", path, ms, strength,
	       (long)ts.tv_sec, ts.tv_nsec / 1000000);
	usleep((ms + 100) * 1000);

	ioctl(fd, EVIOCRMFF, eff.id);
	close(fd);
	return 0;
}
