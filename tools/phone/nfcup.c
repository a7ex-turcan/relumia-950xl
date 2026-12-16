// SPDX-License-Identifier: GPL-2.0-only
/*
 * nfcup: a tiny NFC generic-netlink checker for bring-up, with no neard/libnl.
 *
 *   nfcup              list NFC devices, power the first one up (NFC_CMD_DEV_UP), list again
 *   nfcup down         power it down again
 *
 * DEV_UP makes the kernel's NCI core reset and initialise the controller
 * (CORE_RESET + CORE_INIT): it returning 0 means the controller answered.
 *
 * Build (static, aarch64; needs libc6-dev-arm64-cross in the builder):
 *   aarch64-linux-gnu-gcc -O2 -static -o nfcup nfcup.c
 */
#include <errno.h>
#include <linux/genetlink.h>
#include <linux/netlink.h>
#include <linux/nfc.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define BUFSZ 16384

static int nlfd, seq = 1, family_id, nmsgs;
static char buf[BUFSZ];

struct req {
	struct nlmsghdr n;
	struct genlmsghdr g;
	char attrs[128];
};

static void add_attr(struct req *r, int type, const void *data, int len)
{
	struct nlattr *a = (struct nlattr *)((char *)r + NLMSG_ALIGN(r->n.nlmsg_len));

	a->nla_type = type;
	a->nla_len = NLA_HDRLEN + len;
	memcpy((char *)a + NLA_HDRLEN, data, len);
	r->n.nlmsg_len = NLMSG_ALIGN(r->n.nlmsg_len) + NLA_ALIGN(a->nla_len);
}

static void init_req(struct req *r, int family, int cmd, int flags)
{
	memset(r, 0, sizeof(*r));
	r->n.nlmsg_len = NLMSG_LENGTH(GENL_HDRLEN);
	r->n.nlmsg_type = family;
	r->n.nlmsg_flags = NLM_F_REQUEST | flags;
	r->n.nlmsg_seq = seq++;
	r->g.cmd = cmd;
	r->g.version = 1;
}

static void walk(const char *p, int len, void (*cb)(int, const char *, int, void *), void *ctx)
{
	while (len >= NLA_HDRLEN) {
		const struct nlattr *a = (const struct nlattr *)p;
		int al = a->nla_len;

		if (al < NLA_HDRLEN || al > len)
			break;
		cb(a->nla_type & NLA_TYPE_MASK, p + NLA_HDRLEN, al - NLA_HDRLEN, ctx);
		p += NLA_ALIGN(al);
		len -= NLA_ALIGN(al);
	}
}

/* Replies to the last request only (matched by sequence number). */
static int xfer(struct req *r, void (*cb)(int, const char *, int, void *), void *ctx)
{
	unsigned int want = r->n.nlmsg_seq;

	if (send(nlfd, r, r->n.nlmsg_len, 0) < 0)
		return -errno;
	for (;;) {
		int n = recv(nlfd, buf, BUFSZ, 0);
		struct nlmsghdr *h;

		if (n < 0)
			return -errno;
		for (h = (struct nlmsghdr *)buf; NLMSG_OK(h, n); h = NLMSG_NEXT(h, n)) {
			if (h->nlmsg_seq != want)
				continue;
			if (h->nlmsg_type == NLMSG_DONE)
				return 0;
			if (h->nlmsg_type == NLMSG_ERROR)
				return ((struct nlmsgerr *)NLMSG_DATA(h))->error;
			nmsgs++;
			if (cb)
				walk((const char *)NLMSG_DATA(h) + GENL_HDRLEN,
				     h->nlmsg_len - NLMSG_LENGTH(GENL_HDRLEN), cb, ctx);
			if (!(h->nlmsg_flags & NLM_F_MULTI))
				return 0;
		}
	}
}

static void fam_cb(int type, const char *d, int len, void *ctx)
{
	if (type == CTRL_ATTR_FAMILY_ID)
		family_id = *(const uint16_t *)d;
}

struct dev { uint32_t idx, protocols; int has_idx, powered; char name[32]; };
static struct dev devs[4];
static int ndevs;

static void dev_cb(int type, const char *d, int len, void *ctx)
{
	struct dev *v = ctx;

	if (type == NFC_ATTR_DEVICE_INDEX) {
		v->idx = *(const uint32_t *)d;
		v->has_idx = 1;
	} else if (type == NFC_ATTR_DEVICE_NAME) {
		snprintf(v->name, sizeof(v->name), "%.*s", len, d);
	} else if (type == NFC_ATTR_PROTOCOLS) {
		v->protocols = *(const uint32_t *)d;
	} else if (type == NFC_ATTR_DEVICE_POWERED) {
		v->powered = *(const uint8_t *)d;
	}
}

/* One GET_DEVICE dump; each message is one device. */
static int dump_devices(void)
{
	struct req r;
	unsigned int want;

	memset(devs, 0, sizeof(devs));
	ndevs = 0;
	init_req(&r, family_id, NFC_CMD_GET_DEVICE, NLM_F_DUMP);
	want = r.n.nlmsg_seq;
	if (send(nlfd, &r, r.n.nlmsg_len, 0) < 0)
		return -errno;
	for (;;) {
		int n = recv(nlfd, buf, BUFSZ, 0);
		struct nlmsghdr *h;

		if (n < 0)
			return -errno;
		for (h = (struct nlmsghdr *)buf; NLMSG_OK(h, n); h = NLMSG_NEXT(h, n)) {
			if (h->nlmsg_seq != want)
				continue;
			if (h->nlmsg_type == NLMSG_DONE)
				return 0;
			if (h->nlmsg_type == NLMSG_ERROR)
				return ((struct nlmsgerr *)NLMSG_DATA(h))->error;
			if (ndevs < 4)
				walk((const char *)NLMSG_DATA(h) + GENL_HDRLEN,
				     h->nlmsg_len - NLMSG_LENGTH(GENL_HDRLEN), dev_cb, &devs[ndevs++]);
		}
	}
}

static void print_devices(const char *when)
{
	int err = dump_devices();

	if (err)
		printf("%s: device dump failed: %s\n", when, strerror(-err));
	printf("%s: %d NFC device(s)\n", when, ndevs);
	for (int i = 0; i < ndevs; i++)
		printf("  index %u name %s powered %d protocols 0x%x\n", devs[i].idx,
		       devs[i].name, devs[i].powered, devs[i].protocols);
}

int main(int argc, char **argv)
{
	struct sockaddr_nl sa = { .nl_family = AF_NETLINK };
	int down = argc > 1 && !strcmp(argv[1], "down");
	struct req r;
	uint32_t idx;
	int err;

	nlfd = socket(AF_NETLINK, SOCK_RAW, NETLINK_GENERIC);
	if (nlfd < 0 || bind(nlfd, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
		perror("netlink");
		return 1;
	}
	init_req(&r, GENL_ID_CTRL, CTRL_CMD_GETFAMILY, 0);
	add_attr(&r, CTRL_ATTR_FAMILY_NAME, NFC_GENL_NAME, sizeof(NFC_GENL_NAME));
	err = xfer(&r, fam_cb, NULL);
	if (err || !family_id) {
		fprintf(stderr, "nfc family not found (nfc module loaded?)\n");
		return 1;
	}

	print_devices("before");
	if (!ndevs)
		return 1;
	idx = devs[0].idx;

	init_req(&r, family_id, down ? NFC_CMD_DEV_DOWN : NFC_CMD_DEV_UP, NLM_F_ACK);
	add_attr(&r, NFC_ATTR_DEVICE_INDEX, &idx, sizeof(idx));
	err = xfer(&r, NULL, NULL);
	printf("%s nfc%u: %s\n", down ? "DEV_DOWN" : "DEV_UP", idx, err ? strerror(-err) : "ok");

	print_devices("after");
	return err ? 1 : 0;
}
