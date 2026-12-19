// SPDX-License-Identifier: GPL-2.0-only
/*
 * qrtr-lookup: list the QRTR services the kernel's name server knows, for remoteproc bring-up
 * (#14, #18), with no qrtr userspace needed.
 *
 *   qrtr-lookup [seconds]     wait at most this long for the list (default 2)
 *
 * Sends the name server a NEW_LOOKUP for every service and prints each NEW_SERVER answer:
 * service (with a name for the common QMI ones), version, instance, node and port. An empty
 * answer ends the list.
 *
 * Build (static, aarch64; needs libc6-dev-arm64-cross in the builder):
 *   aarch64-linux-gnu-gcc -O2 -static -o qrtr-lookup qrtr-lookup.c
 */
#include <errno.h>
#include <linux/qrtr.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#ifndef AF_QIPCRTR
#define AF_QIPCRTR 42
#endif

static const char *svc_name(unsigned int s)
{
	switch (s) {
	case 0x01: return "WDS";
	case 0x02: return "DMS";
	case 0x03: return "NAS";
	case 0x05: return "WMS";
	case 0x09: return "VOICE";
	case 0x0b: return "UIM";
	case 0x0c: return "PBM";
	case 0x10: return "LOC";
	case 0x18: return "TMD";
	case 0x1a: return "WDA";
	case 0x2b: return "SSCTL";
	case 0x40: return "SERVREG_LOC";
	case 0x42: return "SERVREG_NOTIF";
	case 0x301: return "SLIMBUS";
	default: return "";
	}
}

int main(int argc, char **argv)
{
	struct sockaddr_qrtr sq;
	socklen_t sl = sizeof(sq);
	struct qrtr_ctrl_pkt pkt;
	struct timeval tv = { .tv_sec = argc > 1 ? atoi(argv[1]) : 2 };
	int s, n = 0;

	s = socket(AF_QIPCRTR, SOCK_DGRAM, 0);
	if (s < 0) {
		printf("socket(AF_QIPCRTR): %s (is qrtr.ko loaded?)\n", strerror(errno));
		return 1;
	}
	if (getsockname(s, (struct sockaddr *)&sq, &sl) < 0) {
		printf("getsockname: %s\n", strerror(errno));
		return 1;
	}
	setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

	memset(&pkt, 0, sizeof(pkt));
	pkt.cmd = QRTR_TYPE_NEW_LOOKUP;
	sq.sq_port = QRTR_PORT_CTRL;
	if (sendto(s, &pkt, sizeof(pkt), 0, (struct sockaddr *)&sq, sizeof(sq)) < 0) {
		printf("sendto(name server): %s\n", strerror(errno));
		return 1;
	}
	printf("local node %u\n", sq.sq_node);
	printf("%-8s %-14s %4s %8s %5s %6s\n", "service", "", "ver", "instance", "node", "port");
	for (;;) {
		ssize_t len = recv(s, &pkt, sizeof(pkt), 0);

		if (len < 0) {
			printf("(no end marker: %s)\n", strerror(errno));
			break;
		}
		if ((size_t)len < sizeof(pkt) || pkt.cmd != QRTR_TYPE_NEW_SERVER)
			continue;
		if (!pkt.server.service && !pkt.server.instance && !pkt.server.node && !pkt.server.port)
			break;
		printf("0x%-6x %-14s %4u %8u %5u %6u\n", pkt.server.service, svc_name(pkt.server.service),
		       pkt.server.instance & 0xff, pkt.server.instance >> 8, pkt.server.node,
		       pkt.server.port);
		n++;
	}
	printf("%d services\n", n);
	return 0;
}
