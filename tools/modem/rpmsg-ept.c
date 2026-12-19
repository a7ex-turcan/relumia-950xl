/*
 * rpmsg-ept: open an endpoint on a named rpmsg channel through an rpmsg control device, so that a channel
 * no kernel driver claims (an SMD control channel such as DATA40_CNTL) gets a character device of its own
 * (/dev/rpmsgN) that qmi-peek -d can talk QMUX on (#36).
 *
 *   rpmsg-ept /dev/rpmsg_ctrl0 DATA40_CNTL     creates the endpoint; prints the /dev/rpmsgN it became
 *
 * The endpoint stays until /dev/rpmsgN is told to destroy it (RPMSG_DESTROY_EPT_IOCTL) or the edge goes away.
 */
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <linux/rpmsg.h>

int main(int argc, char **argv)
{
	struct rpmsg_endpoint_info info;
	struct dirent *d;
	DIR *dir;
	int fd;

	if (argc != 3 || strlen(argv[2]) >= sizeof(info.name)) {
		fprintf(stderr, "usage: rpmsg-ept /dev/rpmsg_ctrlN CHANNEL\n");
		return 2;
	}
	fd = open(argv[1], O_RDWR);
	if (fd < 0) {
		perror(argv[1]);
		return 1;
	}
	memset(&info, 0, sizeof(info));
	strcpy(info.name, argv[2]);
	info.src = 0xffffffff;	/* RPMSG_ADDR_ANY */
	info.dst = 0xffffffff;
	if (ioctl(fd, RPMSG_CREATE_EPT_IOCTL, &info)) {
		perror("RPMSG_CREATE_EPT_IOCTL");
		return 1;
	}
	close(fd);
	/* the new endpoint's device: the rpmsg class device whose name is the channel's */
	dir = opendir("/sys/class/rpmsg");
	while (dir && (d = readdir(dir))) {
		char p[300], n[64] = "";
		FILE *f;

		if (strncmp(d->d_name, "rpmsg", 5) || !strncmp(d->d_name, "rpmsg_ctrl", 10))
			continue;
		snprintf(p, sizeof(p), "/sys/class/rpmsg/%s/name", d->d_name);
		f = fopen(p, "r");
		if (!f)
			continue;
		if (fgets(n, sizeof(n), f))
			n[strcspn(n, "\n")] = 0;
		fclose(f);
		if (!strcmp(n, argv[2]))
			printf("/dev/%s\n", d->d_name);
	}
	return 0;
}
