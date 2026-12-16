// SPDX-License-Identifier: GPL-2.0-only
/*
 * hcitest: a tiny raw-HCI checker for bring-up, with no BlueZ userspace needed.
 *
 *   hcitest [dev] [seconds]     default hci0, 10 s
 *   hcitest [dev] setaddr       give an unconfigured controller a random test address
 *
 * Brings the adapter up (HCIDEVUP), reads the local version, then runs an LE scan
 * and a classic inquiry for the given time and prints how many distinct devices
 * answered and their RSSI range. Addresses are never printed (other people's
 * devices, and this unit's own BD address, stay out of logs): only counts.
 *
 * setaddr: the kernel keeps a controller "unconfigured" (HCIDEVUP refused) while it
 * reports the default address from its NVM file. This sets a random, locally
 * administered public address through the management interface (MGMT Set Public
 * Address), which the driver writes to the controller; the kernel then brings it up
 * as usual. Test only: a new address every time, not this unit's real one.
 *
 * Build (static, aarch64; needs libc6-dev-arm64-cross in the builder):
 *   aarch64-linux-gnu-gcc -O2 -static -o hcitest hcitest.c
 */
#include <errno.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#ifndef AF_BLUETOOTH
#define AF_BLUETOOTH	31
#endif
#define BTPROTO_HCI	1
#define SOL_HCI		0
#define HCI_FILTER	2
#define HCIDEVUP	_IOW('H', 201, int)
#define HCI_CHANNEL_RAW	0
#define HCI_CHANNEL_USER 1
#define HCI_CHANNEL_CONTROL 3
#define HCI_DEV_NONE	0xffff
#define MGMT_OP_SET_PUBLIC_ADDRESS 0x0039

#define HCI_COMMAND_PKT	0x01
#define HCI_EVENT_PKT	0x04
#define EVT_INQUIRY_COMPLETE	0x01
#define EVT_INQUIRY_RESULT	0x02
#define EVT_CMD_COMPLETE	0x0e
#define EVT_CMD_STATUS		0x0f
#define EVT_INQUIRY_RESULT_RSSI	0x22
#define EVT_EXT_INQUIRY_RESULT	0x2f
#define EVT_LE_META		0x3e

struct sockaddr_hci {
	unsigned short hci_family;
	unsigned short hci_dev;
	unsigned short hci_channel;
};

struct hci_filter {
	uint32_t type_mask;
	uint32_t event_mask[2];
	uint16_t opcode;
};

#define MAXDEV 256
static uint8_t seen[MAXDEV][6];
static int nseen, rssi_min = 127, rssi_max = -128;

static void note(const uint8_t *a, int rssi)
{
	int i;

	if (rssi != 127) {
		if (rssi < rssi_min)
			rssi_min = rssi;
		if (rssi > rssi_max)
			rssi_max = rssi;
	}
	for (i = 0; i < nseen; i++)
		if (!memcmp(seen[i], a, 6))
			return;
	if (nseen < MAXDEV)
		memcpy(seen[nseen++], a, 6);
}

static double now(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec + ts.tv_nsec / 1e9;
}

static int send_cmd(int fd, uint16_t opcode, const void *p, uint8_t len)
{
	uint8_t buf[260];

	buf[0] = HCI_COMMAND_PKT;
	buf[1] = opcode & 0xff;
	buf[2] = opcode >> 8;
	buf[3] = len;
	memcpy(buf + 4, p, len);
	return write(fd, buf, 4 + len) == 4 + len ? 0 : -1;
}

/* Read events until the command completes; copy its return parameters into rp. */
static int wait_cmd(int fd, uint16_t opcode, uint8_t *rp, int rpmax, double tmo)
{
	uint8_t buf[260];
	double end = now() + tmo;

	while (now() < end) {
		struct pollfd pfd = { fd, POLLIN, 0 };
		int n;

		if (poll(&pfd, 1, 200) <= 0)
			continue;
		n = read(fd, buf, sizeof(buf));
		if (n < 3 || buf[0] != HCI_EVENT_PKT)
			continue;
		if (buf[1] == EVT_CMD_COMPLETE && n >= 6 &&
		    (buf[4] | buf[5] << 8) == opcode) {
			int l = n - 6 < rpmax ? n - 6 : rpmax;

			memcpy(rp, buf + 6, l);
			return l;
		}
		if (buf[1] == EVT_CMD_STATUS && n >= 7 &&
		    (buf[5] | buf[6] << 8) == opcode) {
			rp[0] = buf[3];
			return 1;
		}
	}
	return -1;
}

static void parse_event(const uint8_t *b, int n, int *inq_done)
{
	int i, num;

	if (n < 3 || b[0] != HCI_EVENT_PKT)
		return;
	switch (b[1]) {
	case EVT_LE_META:
		if (b[3] == 0x02 && n >= 5) {	/* LE Advertising Report */
			const uint8_t *p = b + 5;

			num = b[4];
			for (i = 0; i < num && p + 9 <= b + n; i++) {
				int dl = p[8];

				if (p + 9 + dl + 1 > b + n)
					break;
				note(p + 2, (int8_t)p[9 + dl]);
				p += 10 + dl;
			}
		}
		break;
	case EVT_INQUIRY_RESULT:
		num = b[3];
		for (i = 0; i < num; i++)
			note(b + 4 + i * 6, 127);
		break;
	case EVT_INQUIRY_RESULT_RSSI:
		num = b[3];
		for (i = 0; i < num && 4 + i * 14 + 14 <= n; i++)
			note(b + 4 + i * 14, (int8_t)b[4 + i * 14 + 13]);
		break;
	case EVT_EXT_INQUIRY_RESULT:
		if (n >= 4 + 14)
			note(b + 4, (int8_t)b[4 + 13]);
		break;
	case EVT_INQUIRY_COMPLETE:
		*inq_done = 1;
		break;
	}
}

static int setaddr(int dev)
{
	struct sockaddr_hci a = { AF_BLUETOOTH, HCI_DEV_NONE, HCI_CHANNEL_CONTROL };
	uint8_t cmd[12], ev[64];
	FILE *ur = fopen("/dev/urandom", "rb");
	double end;
	int fd, n;

	cmd[0] = MGMT_OP_SET_PUBLIC_ADDRESS & 0xff;
	cmd[1] = MGMT_OP_SET_PUBLIC_ADDRESS >> 8;
	cmd[2] = dev & 0xff;
	cmd[3] = dev >> 8;
	cmd[4] = 6;
	cmd[5] = 0;
	if (!ur || fread(cmd + 6, 1, 6, ur) != 6) {
		perror("/dev/urandom");
		return 1;
	}
	fclose(ur);
	/* bdaddr_t is little-endian: byte 5 is the first octet of aa:bb:...;
	 * set its locally administered bit, clear the group bit */
	cmd[6 + 5] = (cmd[6 + 5] | 0x02) & ~0x01;
	fd = socket(AF_BLUETOOTH, SOCK_RAW | SOCK_CLOEXEC, BTPROTO_HCI);
	if (fd < 0 || bind(fd, (struct sockaddr *)&a, sizeof(a)) < 0) {
		perror("mgmt socket");
		return 1;
	}
	if (write(fd, cmd, sizeof(cmd)) != sizeof(cmd)) {
		perror("mgmt write");
		return 1;
	}
	end = now() + 5;
	while (now() < end) {
		struct pollfd pfd = { fd, POLLIN, 0 };

		if (poll(&pfd, 1, 200) <= 0)
			continue;
		n = read(fd, ev, sizeof(ev));
		/* Command Complete (1) or Command Status (2) for our opcode */
		if (n >= 9 && (ev[0] == 1 || ev[0] == 2) && ev[1] == 0 &&
		    (ev[6] | ev[7] << 8) == MGMT_OP_SET_PUBLIC_ADDRESS) {
			printf("set public address: status 0x%02x%s\n", ev[8],
			       ev[8] ? "" : " (random test address, not printed)");
			close(fd);
			return ev[8] != 0;
		}
	}
	printf("set public address: no reply\n");
	close(fd);
	return 1;
}

int main(int argc, char **argv)
{
	int dev = argc > 1 ? atoi(argv[1] + (strncmp(argv[1], "hci", 3) ? 0 : 3)) : 0;
	int secs = argc > 2 ? atoi(argv[2]) : 10;
	struct sockaddr_hci a = { AF_BLUETOOTH, dev, HCI_CHANNEL_RAW };
	struct hci_filter f = { 0 };
	uint8_t rp[260], scan_par[7] = { 0x01, 0x10, 0x00, 0x10, 0x00, 0x00, 0x00 };
	uint8_t on[2] = { 0x01, 0x00 }, off[2] = { 0x00, 0x00 };
	uint8_t inq[5] = { 0x33, 0x8b, 0x9e, 0x08, 0x00 };	/* GIAC, 8 x 1.28 s */
	uint8_t mode = 0x01;					/* inquiry with RSSI */
	uint8_t evmask[8] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0x1f, 0x00, 0x20 };
	int fd, r, le_n, inq_done = 0, le_count;
	double end;

	if (argc > 2 && !strcmp(argv[2], "setaddr"))
		return setaddr(dev);
	fd = socket(AF_BLUETOOTH, SOCK_RAW | SOCK_CLOEXEC, BTPROTO_HCI);
	if (fd < 0) {
		perror("socket(AF_BLUETOOTH)");
		return 1;
	}
	if (ioctl(fd, HCIDEVUP, dev) < 0 && errno != EALREADY) {
		/*
		 * An unconfigured controller (no valid BD address, e.g. an NVM
		 * whose address is a zero placeholder) cannot be brought up for
		 * the kernel's own use, but the user channel still opens it: the
		 * kernel runs the driver setup (firmware download) and then
		 * hands the raw controller to us.
		 */
		printf("HCIDEVUP: %s; trying the user channel\n", strerror(errno));
		a.hci_channel = HCI_CHANNEL_USER;
		if (bind(fd, (struct sockaddr *)&a, sizeof(a)) < 0) {
			perror("bind(HCI_CHANNEL_USER)");
			return 1;
		}
		printf("hci%d open (user channel)\n", dev);
		send_cmd(fd, 0x0c03, NULL, 0);			/* HCI_Reset */
		r = wait_cmd(fd, 0x0c03, rp, sizeof(rp), 3);
		printf("reset: %s\n", r > 0 && rp[0] == 0 ? "ok" : "failed");
		/* default events plus Inquiry Result with RSSI, Ext Inquiry, LE Meta */
		send_cmd(fd, 0x0c01, evmask, sizeof(evmask));
		wait_cmd(fd, 0x0c01, rp, sizeof(rp), 2);
	} else {
		printf("hci%d up\n", dev);
		if (bind(fd, (struct sockaddr *)&a, sizeof(a)) < 0) {
			perror("bind");
			return 1;
		}
		f.type_mask = 1u << HCI_EVENT_PKT;
		f.event_mask[0] = f.event_mask[1] = 0xffffffff;
		if (setsockopt(fd, SOL_HCI, HCI_FILTER, &f, sizeof(f)) < 0) {
			perror("HCI_FILTER");
			return 1;
		}
	}

	/* Read Local Version Information */
	send_cmd(fd, 0x1001, NULL, 0);
	r = wait_cmd(fd, 0x1001, rp, sizeof(rp), 2);
	if (r >= 9 && rp[0] == 0)
		printf("version: HCI %u rev 0x%04x, LMP %u subver 0x%04x, manufacturer %u\n",
		       rp[1], rp[2] | rp[3] << 8, rp[4], rp[7] | rp[8] << 8, rp[5] | rp[6] << 8);
	else
		printf("read local version failed (%d, status 0x%02x)\n", r, r > 0 ? rp[0] : 0xff);

	/* Read BD_ADDR: only say whether it looks programmed, never print it. */
	send_cmd(fd, 0x1009, NULL, 0);
	r = wait_cmd(fd, 0x1009, rp, sizeof(rp), 2);
	if (r >= 7 && rp[0] == 0) {
		static const uint8_t zero[6];

		printf("bd_addr: read ok (%s; kept out of logs)\n",
		       memcmp(rp + 1, zero, 6) ? "non-zero" : "all zero");
	}

	/* LE scan: passive, 10 ms interval/window, public address, accept all */
	send_cmd(fd, 0x200c, off, 2);
	wait_cmd(fd, 0x200c, rp, sizeof(rp), 1);
	send_cmd(fd, 0x200b, scan_par, sizeof(scan_par));
	r = wait_cmd(fd, 0x200b, rp, sizeof(rp), 2);
	send_cmd(fd, 0x200c, on, 2);
	r = wait_cmd(fd, 0x200c, rp, sizeof(rp), 2);
	printf("LE scan start: %s\n", r > 0 && rp[0] == 0 ? "ok" : "failed");
	end = now() + secs;
	while (now() < end) {
		struct pollfd pfd = { fd, POLLIN, 0 };
		uint8_t b[260];

		if (poll(&pfd, 1, 200) > 0 && (r = read(fd, b, sizeof(b))) > 0)
			parse_event(b, r, &inq_done);
	}
	send_cmd(fd, 0x200c, off, 2);
	wait_cmd(fd, 0x200c, rp, sizeof(rp), 2);
	le_count = nseen;
	le_n = nseen;
	printf("LE scan %d s: %d distinct advertisers, RSSI %d..%d dBm\n",
	       secs, le_count, le_n ? rssi_min : 0, le_n ? rssi_max : 0);

	/* Classic inquiry (BR/EDR), about 10 s */
	nseen = 0;
	rssi_min = 127;
	rssi_max = -128;
	send_cmd(fd, 0x0c45, &mode, 1);
	wait_cmd(fd, 0x0c45, rp, sizeof(rp), 2);
	send_cmd(fd, 0x0401, inq, sizeof(inq));
	r = wait_cmd(fd, 0x0401, rp, sizeof(rp), 2);
	printf("inquiry start: %s\n", r > 0 && rp[0] == 0 ? "ok" : "failed");
	end = now() + 12;
	while (now() < end && !inq_done) {
		struct pollfd pfd = { fd, POLLIN, 0 };
		uint8_t b[260];

		if (poll(&pfd, 1, 200) > 0 && (r = read(fd, b, sizeof(b))) > 0)
			parse_event(b, r, &inq_done);
	}
	printf("inquiry: %d distinct devices%s", nseen, inq_done ? "" : " (no complete event)");
	if (nseen && rssi_max > -128)
		printf(", RSSI %d..%d dBm", rssi_min, rssi_max);
	printf("\n");
	close(fd);
	return 0;
}
