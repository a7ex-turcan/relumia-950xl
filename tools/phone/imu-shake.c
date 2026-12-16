/*
 * imu-shake: sample the accelerometer as fast as sysfs allows and print, per 50 ms window,
 * the sample count and the standard deviation of each axis in mg. Vibration shows up as a
 * jump in the deviation (#10: checks the vibration motor without anyone at the phone).
 *   imu-shake [seconds]          default 3
 * Uses the IIO device named "icm20x4x" (patch 0200); prints CLOCK_MONOTONIC times, the same
 * clock vibrate prints.
 * Build (static, aarch64; needs libc6-dev-arm64-cross in the builder):
 *   aarch64-linux-gnu-gcc -O2 -static -o imu-shake imu-shake.c -lm
 */
#include <dirent.h>
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static double now(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec + ts.tv_nsec / 1e9;
}

static int rd(int fd)
{
	char b[32];
	int n = pread(fd, b, sizeof(b) - 1, 0);

	if (n <= 0)
		return 0;
	b[n] = 0;
	return atoi(b);
}

int main(int argc, char **argv)
{
	double secs = argc > 1 ? atof(argv[1]) : 3, t0, tw, t;
	char dir[300] = "", p[340], name[64];
	const char *ax[3] = { "x", "y", "z" };
	double scale = 0, s[3], q[3];
	int fd[3], n, i;
	struct dirent *e;
	DIR *d = opendir("/sys/bus/iio/devices");
	FILE *f;

	while (d && (e = readdir(d))) {
		snprintf(p, sizeof(p), "/sys/bus/iio/devices/%s/name", e->d_name);
		f = fopen(p, "r");
		if (!f)
			continue;
		if (fgets(name, sizeof(name), f) && strstr(name, "icm20x4x"))
			snprintf(dir, sizeof(dir), "/sys/bus/iio/devices/%s", e->d_name);
		fclose(f);
	}
	if (!dir[0]) {
		fprintf(stderr, "no icm20x4x IIO device\n");
		return 1;
	}
	snprintf(p, sizeof(p), "%s/in_accel_scale", dir);
	f = fopen(p, "r");
	if (f) {
		if (fscanf(f, "%lf", &scale) != 1)
			scale = 0;
		fclose(f);
	}
	if (scale <= 0)
		scale = 0.000598550;
	for (i = 0; i < 3; i++) {
		snprintf(p, sizeof(p), "%s/in_accel_%s_raw", dir, ax[i]);
		fd[i] = open(p, O_RDONLY);
		if (fd[i] < 0) {
			perror(p);
			return 1;
		}
	}

	t0 = tw = now();
	n = 0;
	memset(s, 0, sizeof(s));
	memset(q, 0, sizeof(q));
	printf("# window_start n  std_x std_y std_z (mg)\n");
	do {
		for (i = 0; i < 3; i++) {
			double v = rd(fd[i]) * scale / 9.80665 * 1000;

			s[i] += v;
			q[i] += v * v;
		}
		n++;
		t = now();
		if (t - tw >= 0.05) {
			printf("%.3f %3d", tw, n);
			for (i = 0; i < 3; i++) {
				double m = s[i] / n, var = q[i] / n - m * m;

				printf(" %6.1f", var > 0 ? sqrt(var) : 0);
			}
			printf("\n");
			tw = t;
			n = 0;
			memset(s, 0, sizeof(s));
			memset(q, 0, sizeof(q));
		}
	} while (t - t0 < secs);
	return 0;
}
