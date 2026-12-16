// SPDX-License-Identifier: GPL-2.0-only
/*
 * wifiscan: a tiny nl80211 scan checker for bring-up, with no iw/libnl needed.
 *
 *   wifiscan [ifname] [seconds]     default wlan0, 8 s
 *   wifiscan [ifname] chans         self-checks: interface dump, and the wiphy's channel
 *                                   table (enabled / no-IR / disabled per band)
 *
 * Brings the interface up, triggers a scan, waits for nl80211's scan-done (or
 * scan-aborted) event, at most [seconds], then dumps the results and prints how
 * many BSSes answered per band and their signal range. Network names
 * and BSSIDs are never printed (other people's networks stay out of logs).
 *
 * Build (static, aarch64; needs libc6-dev-arm64-cross in the builder):
 *   aarch64-linux-gnu-gcc -O2 -static -o wifiscan wifiscan.c
 */
#include <errno.h>
#include <linux/genetlink.h>
#include <linux/netlink.h>
#include <linux/nl80211.h>
#include <net/if.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

#define BUFSZ 65536

static int nlfd, seq = 1;
static char buf[BUFSZ];

struct req {
	struct nlmsghdr n;
	struct genlmsghdr g;
	char attrs[256];
};

static void add_attr(struct req *r, int type, const void *data, int len)
{
	struct nlattr *a = (struct nlattr *)((char *)r + NLMSG_ALIGN(r->n.nlmsg_len));

	a->nla_type = type;
	a->nla_len = NLA_HDRLEN + len;
	memcpy((char *)a + NLA_HDRLEN, data, len);
	r->n.nlmsg_len = NLMSG_ALIGN(r->n.nlmsg_len) + NLA_ALIGN(a->nla_len);
}

static int send_req(struct req *r, int family, int cmd, int flags)
{
	r->n.nlmsg_len = NLMSG_LENGTH(GENL_HDRLEN);
	r->n.nlmsg_type = family;
	r->n.nlmsg_flags = NLM_F_REQUEST | flags;
	r->n.nlmsg_seq = seq++;
	r->g.cmd = cmd;
	r->g.version = 1;
	return 0;
}

static int xmit(struct req *r)
{
	return send(nlfd, r, r->n.nlmsg_len, 0) < 0 ? -errno : 0;
}

/* Walk a run of attributes; cb is called for each. */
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

static int family_id, scan_grp, nmsgs;

struct grp { const char *name; uint32_t id; };

static void grp_attr_cb(int type, const char *d, int len, void *ctx)
{
	struct grp *g = ctx;

	if (type == CTRL_ATTR_MCAST_GRP_NAME)
		g->name = d;
	else if (type == CTRL_ATTR_MCAST_GRP_ID)
		g->id = *(const uint32_t *)d;
}

static void grp_cb(int type, const char *d, int len, void *ctx)
{
	struct grp g = { 0 };

	walk(d, len, grp_attr_cb, &g);
	if (g.name && !strcmp(g.name, "scan"))
		scan_grp = g.id;
}

static void fam_cb(int type, const char *d, int len, void *ctx)
{
	if (type == CTRL_ATTR_FAMILY_ID)
		family_id = *(const uint16_t *)d;
	else if (type == CTRL_ATTR_MCAST_GROUPS)
		walk(d, len, grp_cb, NULL);
}

struct bss { uint32_t freq; int32_t mbm; int has_sig; };
static int n24, n5, n6, nother, sig_min = 1000, sig_max = -1000;

static void bss_cb(int type, const char *d, int len, void *ctx)
{
	struct bss *b = ctx;

	if (type == NL80211_BSS_FREQUENCY)
		b->freq = *(const uint32_t *)d;
	else if (type == NL80211_BSS_SIGNAL_MBM) {
		b->mbm = *(const int32_t *)d;
		b->has_sig = 1;
	}
}

static void top_cb(int type, const char *d, int len, void *ctx)
{
	struct bss b = { 0 };

	if (type != NL80211_ATTR_BSS)
		return;
	walk(d, len, bss_cb, &b);
	if (b.freq >= 2400 && b.freq < 2500)
		n24++;
	else if (b.freq >= 4900 && b.freq < 5900)
		n5++;
	else if (b.freq >= 5925)
		n6++;
	else
		nother++;
	if (b.has_sig) {
		int dbm = b.mbm / 100;

		if (dbm < sig_min)
			sig_min = dbm;
		if (dbm > sig_max)
			sig_max = dbm;
	}
}

/* Channel table: per band (0 = 2.4 GHz, 1 = 5 GHz, 2 = 60 GHz, 3 = 6 GHz). */
static int ch_total[6], ch_dis[6], ch_noir[6], cur_band;
struct chan { uint32_t freq; int dis, noir; };

static void freq_attr_cb(int type, const char *d, int len, void *ctx)
{
	struct chan *c = ctx;

	if (type == NL80211_FREQUENCY_ATTR_FREQ)
		c->freq = *(const uint32_t *)d;
	else if (type == NL80211_FREQUENCY_ATTR_DISABLED)
		c->dis = 1;
	else if (type == NL80211_FREQUENCY_ATTR_NO_IR)
		c->noir = 1;
}

static void freq_cb(int type, const char *d, int len, void *ctx)
{
	struct chan c = { 0 };

	walk(d, len, freq_attr_cb, &c);
	if (!c.freq || cur_band < 0 || cur_band > 5)
		return;
	ch_total[cur_band]++;
	ch_dis[cur_band] += c.dis;
	ch_noir[cur_band] += c.noir && !c.dis;
}

static void band_attr_cb(int type, const char *d, int len, void *ctx)
{
	if (type == NL80211_BAND_ATTR_FREQS)
		walk(d, len, freq_cb, NULL);
}

static void band_cb(int type, const char *d, int len, void *ctx)
{
	cur_band = type;
	walk(d, len, band_attr_cb, NULL);
}

static void wiphy_cb(int type, const char *d, int len, void *ctx)
{
	if (type == NL80211_ATTR_WIPHY_BANDS)
		walk(d, len, band_cb, NULL);
}

/*
 * Read the replies to the last request (matched by sequence number, so a stray
 * ACK of an earlier request is skipped) until NLMSG_DONE or an ACK/error;
 * returns the error code of the ACK, 0 for a plain or finished dump reply.
 */
static int recv_all(void (*cb)(int, const char *, int, void *), void *ctx)
{
	unsigned int want = seq - 1;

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
			if (h->nlmsg_type == NLMSG_ERROR) {
				struct nlmsgerr *e = NLMSG_DATA(h);

				return e->error;
			}
			nmsgs++;
			if (cb) {
				struct genlmsghdr *g = NLMSG_DATA(h);
				int alen = h->nlmsg_len - NLMSG_LENGTH(GENL_HDRLEN);

				walk((const char *)g + GENL_HDRLEN, alen, cb, ctx);
			}
			if (!(h->nlmsg_flags & NLM_F_MULTI))
				return 0;
		}
	}
}

int main(int argc, char **argv)
{
	const char *ifn = argc > 1 ? argv[1] : "wlan0";
	int secs = argc > 2 ? atoi(argv[2]) : 8;
	struct sockaddr_nl sa = { .nl_family = AF_NETLINK };
	struct ifreq ifr = { 0 };
	struct req r;
	uint32_t ifindex;
	int s, ev, err, got = 0;

	ifindex = if_nametoindex(ifn);
	if (!ifindex) {
		fprintf(stderr, "%s: no such interface\n", ifn);
		return 1;
	}
	s = socket(AF_INET, SOCK_DGRAM, 0);
	strncpy(ifr.ifr_name, ifn, IFNAMSIZ - 1);
	if (s >= 0 && ioctl(s, SIOCGIFFLAGS, &ifr) == 0) {
		ifr.ifr_flags |= IFF_UP;
		if (ioctl(s, SIOCSIFFLAGS, &ifr) < 0)
			perror("SIOCSIFFLAGS up");
		else
			printf("%s up\n", ifn);
	}

	nlfd = socket(AF_NETLINK, SOCK_RAW, NETLINK_GENERIC);
	if (nlfd < 0 || bind(nlfd, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
		perror("netlink");
		return 1;
	}

	memset(&r, 0, sizeof(r));
	send_req(&r, GENL_ID_CTRL, CTRL_CMD_GETFAMILY, NLM_F_ACK);
	add_attr(&r, CTRL_ATTR_FAMILY_NAME, "nl80211", 8);
	xmit(&r);
	recv_all(fam_cb, NULL);
	if (!family_id) {
		fprintf(stderr, "nl80211 family not found (cfg80211 loaded?)\n");
		return 1;
	}

	if (argc > 2 && !strcmp(argv[2], "chans")) {
		static const char *bn[] = { "2.4 GHz", "5 GHz", "60 GHz", "6 GHz", "S1G", "LC" };

		memset(&r, 0, sizeof(r));
		send_req(&r, family_id, NL80211_CMD_GET_INTERFACE, NLM_F_DUMP);
		xmit(&r);
		nmsgs = 0;
		err = recv_all(NULL, NULL);
		printf("interface dump: %d messages%s%s\n", nmsgs, err ? ", error " : "",
		       err ? strerror(-err) : "");

		memset(&r, 0, sizeof(r));
		send_req(&r, family_id, NL80211_CMD_GET_WIPHY, NLM_F_DUMP);
		add_attr(&r, NL80211_ATTR_SPLIT_WIPHY_DUMP, NULL, 0);
		xmit(&r);
		nmsgs = 0;
		err = recv_all(wiphy_cb, NULL);
		printf("wiphy dump: %d messages%s%s\n", nmsgs, err ? ", error " : "",
		       err ? strerror(-err) : "");
		for (int b = 0; b < 6; b++)
			if (ch_total[b])
				printf("%s: %d channels, %d disabled, %d no-IR (passive)\n",
				       bn[b], ch_total[b], ch_dis[b], ch_noir[b]);
		return 0;
	}

	/* A second socket listens to the "scan" multicast group for the outcome. */
	ev = socket(AF_NETLINK, SOCK_RAW, NETLINK_GENERIC);
	if (ev < 0 || bind(ev, (struct sockaddr *)&sa, sizeof(sa)) < 0 || !scan_grp ||
	    setsockopt(ev, 270 /* SOL_NETLINK */, NETLINK_ADD_MEMBERSHIP, &scan_grp, 4) < 0)
		printf("scan events: not available\n");

	memset(&r, 0, sizeof(r));
	send_req(&r, family_id, NL80211_CMD_TRIGGER_SCAN, NLM_F_ACK);
	add_attr(&r, NL80211_ATTR_IFINDEX, &ifindex, 4);
	xmit(&r);
	err = recv_all(NULL, NULL);
	printf("trigger scan: %s\n", err ? strerror(-err) : "ok");

	for (int left = secs * 1000; left > 0 && !got; left -= 100) {
		struct pollfd pf = { .fd = ev, .events = POLLIN };

		if (poll(&pf, 1, 100) <= 0)
			continue;
		int n = recv(ev, buf, BUFSZ, MSG_DONTWAIT);
		for (struct nlmsghdr *h = (struct nlmsghdr *)buf; n > 0 && NLMSG_OK(h, n);
		     h = NLMSG_NEXT(h, n)) {
			struct genlmsghdr *g = NLMSG_DATA(h);

			if (h->nlmsg_type != family_id)
				continue;
			if (g->cmd == NL80211_CMD_NEW_SCAN_RESULTS) {
				printf("scan done after %d ms\n", secs * 1000 - left);
				got = 1;
			} else if (g->cmd == NL80211_CMD_SCAN_ABORTED) {
				printf("scan ABORTED after %d ms\n", secs * 1000 - left);
				got = 1;
			}
		}
	}
	if (!got)
		printf("no scan-done event within %d s\n", secs);

	memset(&r, 0, sizeof(r));
	send_req(&r, family_id, NL80211_CMD_GET_SCAN, NLM_F_DUMP);
	add_attr(&r, NL80211_ATTR_IFINDEX, &ifindex, 4);
	xmit(&r);
	nmsgs = 0;
	err = recv_all(top_cb, NULL);
	if (err)
		printf("get scan: %s\n", strerror(-err));
	printf("dump: %d messages\n", nmsgs);
	printf("scan: %d BSS (2.4 GHz %d, 5 GHz %d, 6 GHz %d, other %d)",
	       n24 + n5 + n6 + nother, n24, n5, n6, nother);
	if (sig_max > -1000)
		printf(", signal %d..%d dBm", sig_min, sig_max);
	printf("\n");
	return 0;
}
