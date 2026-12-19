// SPDX-License-Identifier: GPL-2.0-only
/*
 * pn54xtest: talks NCI to the PN547 through /dev/pn54x (the pn54x_i2c module,
 * tools/phone/kmod/pn54x_i2c), the way Android's NXP HAL does (#15).
 *
 *   pn54xtest            power on, CORE_RESET + CORE_INIT, print the answers, power off
 *   pn54xtest poll [s]   then poll for a tag or card for s seconds (default 15) and
 *                        print its technology and protocol (never its ID)
 *   pn54xtest conf       then read the NXP settings Android's HAL config would set
 *                        (clock A002-A004, and the example config's A0xx tags)
 *   pn54xtest route      then try listen-mode routing tables (RF_SET_LISTEN_MODE_ROUTING) to the
 *                        host, to find the entry the chip refuses (Android's stack got 0x09)
 *   pn54xtest setclk     then set the clock back to what Windows left (A003 = 0x11, PLL at
 *                        19.2 MHz; A004 = 0x01), the value NXP's pn8x HAL overwrote with 0x01
 *                        (19 Dec, docs/log.md), and read it back
 *
 * Build (static, aarch64; needs libc6-dev-arm64-cross in the builder):
 *   aarch64-linux-gnu-gcc -O2 -static -Wall -o pn54xtest pn54xtest.c
 */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#define PN544_SET_PWR _IOW(0xE9, 0x01, unsigned int)

static int fd = -1;

static double now(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec + ts.tv_nsec / 1e9;
}

static void hex(const char *tag, const uint8_t *b, int n)
{
	printf("%s", tag);
	for (int i = 0; i < n; i++)
		printf(" %02x", b[i]);
	printf("\n");
}

static int send(const uint8_t *b, int n)
{
	hex("  >", b, n);
	int r = write(fd, b, n);
	if (r != n) {
		printf("  write: %d (%s)\n", r, strerror(errno));
		return -1;
	}
	return 0;
}

/* one NCI frame: header, then payload, as the HAL reads it; 0 on timeout */
static int recv_frame(uint8_t *b, int ms, int quiet_id)
{
	struct pollfd p = { .fd = fd, .events = POLLIN };
	int r = poll(&p, 1, ms);

	if (r <= 0)
		return r;
	r = read(fd, b, 3);
	if (r != 3) {
		printf("  read header: %d (%s)\n", r, strerror(errno));
		return -1;
	}
	int len = b[2];
	if (len) {
		r = read(fd, b + 3, len);
		if (r != len) {
			printf("  read payload: %d of %d (%s)\n", r, len, strerror(errno));
			return -1;
		}
	}
	if (quiet_id)
		printf("  < %02x %02x %02x (%d bytes of payload not printed)\n", b[0], b[1], b[2], len);
	else
		hex("  <", b, 3 + len);
	return 3 + len;
}

/* send a command and wait for its response (GID/OID match), printing notifications */
static int cmd(const uint8_t *c, int n, uint8_t *rsp)
{
	if (send(c, n))
		return -1;
	double t0 = now();
	while (now() - t0 < 1.5) {
		int r = recv_frame(rsp, 1500, 0);
		if (r <= 0)
			break;
		if ((rsp[0] & 0xe0) == 0x40 && (rsp[0] & 0x0f) == (c[0] & 0x0f) && rsp[1] == c[1]) {
			printf("    status 0x%02x after %.0f ms\n", rsp[3], (now() - t0) * 1000);
			return rsp[3];
		}
	}
	printf("    no response\n");
	return -1;
}

static const char *tech(int m)
{
	switch (m) {
	case 0x00: return "NFC-A passive poll";
	case 0x01: return "NFC-B passive poll";
	case 0x02: return "NFC-F passive poll";
	case 0x06: return "NFC-V (ISO 15693) poll";
	default: return "other";
	}
}

static const char *proto(int p)
{
	switch (p) {
	case 0x01: return "T1T";
	case 0x02: return "T2T (e.g. NTAG / Ultralight)";
	case 0x03: return "T3T (FeliCa)";
	case 0x04: return "ISO-DEP (e.g. a bank or transit card)";
	case 0x05: return "NFC-DEP";
	case 0x06: return "T5T (ISO 15693)";
	case 0x80: return "MIFARE Classic (NXP)";
	default: return "other";
	}
}

int main(int argc, char **argv)
{
	uint8_t b[300];
	int poll_s = 0, conf = 0, setclk = 0, route = 0;

	if (argc > 1 && !strcmp(argv[1], "poll"))
		poll_s = argc > 2 ? atoi(argv[2]) : 15;
	if (argc > 1 && !strcmp(argv[1], "conf"))
		conf = 1;
	if (argc > 1 && !strcmp(argv[1], "setclk"))
		setclk = 1;
	if (argc > 1 && !strcmp(argv[1], "route"))
		route = 1;

	fd = open("/dev/pn54x", O_RDWR);
	if (fd < 0) {
		perror("/dev/pn54x");
		return 1;
	}
	printf("power cycle\n");
	if (ioctl(fd, PN544_SET_PWR, 0) || ioctl(fd, PN544_SET_PWR, 1)) {
		perror("PN544_SET_PWR");
		return 1;
	}

	static const uint8_t reset[] = { 0x20, 0x00, 0x01, 0x01 };	/* CORE_RESET, reset config */
	static const uint8_t init[] = { 0x20, 0x01, 0x00 };		/* CORE_INIT (NCI 1.0) */
	int ok = 0;

	printf("CORE_RESET\n");
	if (cmd(reset, sizeof(reset), b) == 0) {
		printf("    NCI version %d.%d\n", b[4] >> 4, b[4] & 0xf);
		printf("CORE_INIT\n");
		int r = cmd(init, sizeof(init), b);
		if (r == 0) {
			int len = b[2];
			/* the last bytes are the manufacturer info: HW, ROM, FW major, FW minor */
			if (len >= 4)
				printf("    manufacturer info (last 4): %02x %02x %02x %02x\n",
				       b[3 + len - 4], b[3 + len - 3], b[3 + len - 2], b[3 + len - 1]);
			ok = 1;
		}
	}

	if (ok && route) {
		/* entries to the host (route 0x00), power state 0x01 (switched on) */
		static const uint8_t t3t[] = { 0x01, 0x03, 0x00, 0x01, 0x03 };	/* protocol T3T */
		static const uint8_t isodep[] = { 0x01, 0x03, 0x00, 0x01, 0x04 };	/* protocol ISO-DEP */
		static const uint8_t ta[] = { 0x00, 0x03, 0x00, 0x01, 0x00 };	/* technology A */
		static const uint8_t tb[] = { 0x00, 0x03, 0x00, 0x01, 0x01 };	/* technology B */
		static const uint8_t tf[] = { 0x00, 0x03, 0x00, 0x01, 0x02 };	/* technology F */
		static const struct { const char *name; const uint8_t *e[5]; } v[] = {
			{ "Android's: T3T, ISO-DEP, A, F", { t3t, isodep, ta, tf } },
			{ "ISO-DEP, A, F", { isodep, ta, tf } },
			{ "T3T, ISO-DEP, A", { t3t, isodep, ta } },
			{ "ISO-DEP, A", { isodep, ta } },
			{ "ISO-DEP, A, B", { isodep, ta, tb } },
			{ "A, B, F", { ta, tb, tf } },
			{ "T3T", { t3t } },
			{ "ISO-DEP", { isodep } },
			{ "F", { tf } },
		};
		for (unsigned i = 0; i < sizeof(v) / sizeof(v[0]); i++) {
			uint8_t c[64] = { 0x21, 0x01, 0, 0x00, 0 };
			int n = 5;
			for (int k = 0; k < 5 && v[i].e[k]; k++) {
				memcpy(c + n, v[i].e[k], 5);
				n += 5;
				c[4]++;
			}
			c[2] = n - 3;
			printf("RF_SET_LISTEN_MODE_ROUTING %s\n", v[i].name);
			cmd(c, n, b);
		}
	}

	if (ok && setclk) {
		static const uint8_t prop[] = { 0x2f, 0x02, 0x00 };
		/* CORE_SET_CONFIG A003 = 0x11, A004 = 0x01: pn8x's own set_clock command, right value */
		static const uint8_t set[] = { 0x20, 0x02, 0x09, 0x02, 0xa0, 0x03, 0x01, 0x11,
			0xa0, 0x04, 0x01, 0x01 };
		static const uint8_t clk[] = { 0x20, 0x03, 0x07, 0x03, 0xa0, 0x02, 0xa0, 0x03, 0xa0, 0x04 };

		printf("NXP_ACT_PROP_EXTN\n");
		cmd(prop, sizeof(prop), b);
		printf("CORE_GET_CONFIG clock (before)\n");
		cmd(clk, sizeof(clk), b);
		printf("CORE_SET_CONFIG A003 = 0x11, A004 = 0x01\n");
		cmd(set, sizeof(set), b);
		printf("CORE_GET_CONFIG clock (after)\n");
		cmd(clk, sizeof(clk), b);
	}

	if (ok && conf) {
		static const uint8_t prop[] = { 0x2f, 0x02, 0x00 };	/* NXP proprietary extensions on */
		/* CORE_GET_CONFIG: clock source/frequency/timeout (A002-A004) */
		static const uint8_t clk[] = { 0x20, 0x03, 0x07, 0x03, 0xa0, 0x02, 0xa0, 0x03, 0xa0, 0x04 };
		/* the example config's tags: A0EC A0ED A05E A00D A044 A062 A007 A008 A040 A041 A043 */
		static const uint8_t ext[] = { 0x20, 0x03, 0x17, 0x0b, 0xa0, 0xec, 0xa0, 0xed, 0xa0, 0x5e,
			0xa0, 0x0d, 0xa0, 0x44, 0xa0, 0x62, 0xa0, 0x07, 0xa0, 0x08, 0xa0, 0x40, 0xa0, 0x41,
			0xa0, 0x43 };

		printf("NXP_ACT_PROP_EXTN\n");
		cmd(prop, sizeof(prop), b);
		printf("CORE_GET_CONFIG clock\n");
		cmd(clk, sizeof(clk), b);
		printf("CORE_GET_CONFIG example tags\n");
		cmd(ext, sizeof(ext), b);
	}

	if (ok && poll_s) {
		/* RF_DISCOVER_MAP: ISO-DEP -> ISO-DEP interface, NFC-DEP -> NFC-DEP, T1T/T2T/T3T -> frame */
		static const uint8_t map[] = { 0x21, 0x00, 0x10, 0x05,
			0x04, 0x01, 0x02, 0x05, 0x01, 0x03, 0x01, 0x01, 0x01,
			0x02, 0x01, 0x01, 0x03, 0x01, 0x01 };
		/* RF_DISCOVER: NFC-A, NFC-B, NFC-F, NFC-V passive poll, every cycle */
		static const uint8_t disc[] = { 0x21, 0x03, 0x09, 0x04,
			0x00, 0x01, 0x01, 0x01, 0x02, 0x01, 0x06, 0x01 };
		static const uint8_t idle[] = { 0x21, 0x06, 0x01, 0x00 };	/* RF_DEACTIVATE to idle */

		printf("RF_DISCOVER_MAP\n");
		if (cmd(map, sizeof(map), b) == 0) {
			printf("RF_DISCOVER for %d s: hold a tag or card to the back of the phone\n", poll_s);
			if (cmd(disc, sizeof(disc), b) == 0) {
				double t0 = now();
				int found = 0;
				while (now() - t0 < poll_s && !found) {
					int r = recv_frame(b, 500, 1);
					if (r < 0)
						break;
					/* RF_INTF_ACTIVATED_NTF (61 05) or RF_DISCOVER_NTF (61 03) */
					if (r > 6 && b[0] == 0x61 && (b[1] == 0x05 || b[1] == 0x03)) {
						int p = b[1] == 0x05 ? b[5] : b[4];
						int m = b[1] == 0x05 ? b[6] : b[5];
						printf("    FOUND after %.1f s: %s, protocol %s (0x%02x)\n",
						       now() - t0, tech(m), proto(p), p);
						found = 1;
					}
				}
				if (!found)
					printf("    nothing found in %d s\n", poll_s);
				printf("RF_DEACTIVATE\n");
				cmd(idle, sizeof(idle), b);
			}
		}
	}

	printf("power off\n");
	ioctl(fd, PN544_SET_PWR, 0);
	close(fd);
	return ok ? 0 : 2;
}
