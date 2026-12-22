/*
 * qmi-peek: ask the modem a few questions over QMI and print the answers (#36).
 *
 *   qmi-peek [-d /dev/wwan0qmi0] dms|nas|uim|all   the modem's maker, model, revision and operating mode; the
 *                                                  network (registration, radio, operator, signal); the SIM
 *                                                  (card and application state, PIN state)
 *   qmi-peek [-d ...] online|lowpower              the modem's operating mode (the radio on or off)
 *   qmi-peek [-d ...] subok                        UIM Subscription OK (0x0040): the halted subscription released
 *   qmi-peek [-d ...] uimconfig                    UIM's configuration: automatic selection, halt subscription
 *   qmi-peek [-d ...] provision                    the SIM's primary provisioning session activated (UIM 0x0038)
 *   qmi-peek [-d ...] attach                       online, provision, subscription OK, then wait for registration
 *   qmi-peek [-d ...] profiles                     the modem's stored 3GPP profiles: name, APN, PDP type (WDS)
 *   qmi-peek [-d ...] format                       the data format of the control channel's data port (WDA)
 *   qmi-peek [-d ...] smscount                     the stored messages counted, per storage and tag (never read)
 *   qmi-peek [-d ...] smswait <seconds>            new messages waited for, read and decoded as they come: time,
 *                                                  text; the sender only as "a number" or "a name"
 *   qmi-peek [-d ...] smsself <seconds>            one SMS to the phone's own number (the SIM's, never printed),
 *                                                  then waited for as smswait does
 *   qmi-peek dpm <port> [type] [interface]          (QRTR only, 950 XL) Data Port Mapper "Open Port" (0x0020)
 *                                                  with one control port: an SMD channel name such as
 *                                                  DATA5_CNTL, the endpoint type (default 4, embedded) and
 *                                                  interface number (default 1); an IPA-era modem opens its
 *                                                  QMUX control channels only when asked
 *   qmi-peek [-d ...] data <seconds> [apn]         a data session (WDS Start Network Interface, IPv4, embedded), the port
 *                                                  set to raw IP first; the address, gateway, DNS servers and
 *                                                  MTU written to /tmp/wwan.env for the shell (printed only as
 *                                                  the address's first octet); the session held for <seconds>,
 *                                                  or until SIGTERM, then stopped. The client that started a
 *                                                  session must stay: when it goes, the modem ends the session.
 *
 * Two transports. Without -d: QRTR, a service found through the kernel's name service. With -d: QMUX on the
 * modem's QMI control channel (DATA5_CNTL, /dev/wwan0qmi0 from rpmsg_wwan_ctrl), where this modem has its
 * device management, network and SIM services: a client id is asked of the control service (CTL) for each
 * service used and given back at the end.
 *
 * Only these requests: none returns the IMEI, the SIM's numbers (ICCID, IMSI) or the phone's number, and no
 * other request can be sent from the command line. The answers are printed decoded, never raw.
 */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include <linux/qrtr.h>

#ifndef AF_QIPCRTR
#define AF_QIPCRTR 42
#endif

enum { SVC_CTL = 0, SVC_WDS = 1, SVC_DMS = 2, SVC_NAS = 3, SVC_WMS = 5, SVC_VOICE = 9, SVC_UIM = 11,
       SVC_LOC = 0x10, SVC_WDA = 0x1a, SVC_DPM = 0x2f };

struct ctrl_pkt {
	uint32_t cmd;
	union {
		struct {
			uint32_t service, instance, node, port;
		} server;
		struct {
			uint32_t node, port;
		} client;
	};
} __attribute__((packed));

static int sock = -1;		/* QRTR */
static int qfd = -1;		/* QMUX */
static uint8_t client[256];	/* QMUX client ids, 0: none */
static uint16_t txn = 1;
static uint8_t ctl_txn = 1;
static int wait_ms = 3000;	/* how long an answer is waited for */
static volatile sig_atomic_t stopping;

static void put16(uint8_t *p, unsigned int v)
{
	p[0] = v & 0xff;
	p[1] = v >> 8;
}

static unsigned int get16(const uint8_t *p)
{
	return p[0] | p[1] << 8;
}

/* --- QRTR --- */

/* Find a service: the node and port of its first server. Returns 0 when found. */
static int lookup(uint32_t service, uint32_t *node, uint32_t *port)
{
	struct sockaddr_qrtr sq;
	socklen_t sl = sizeof(sq);
	struct ctrl_pkt pkt;
	int found = -1;

	if (getsockname(sock, (struct sockaddr *)&sq, &sl))
		return -1;
	sq.sq_port = QRTR_PORT_CTRL;
	memset(&pkt, 0, sizeof(pkt));
	pkt.cmd = QRTR_TYPE_NEW_LOOKUP;
	pkt.server.service = service;
	if (sendto(sock, &pkt, sizeof(pkt), 0, (struct sockaddr *)&sq, sizeof(sq)) < 0)
		return -1;
	for (;;) {
		ssize_t n = recv(sock, &pkt, sizeof(pkt), 0);

		if (n < (ssize_t)sizeof(pkt) || pkt.cmd != QRTR_TYPE_NEW_SERVER)
			break;
		if (!pkt.server.service && !pkt.server.node && !pkt.server.port)
			break; /* the end of the list */
		if (found) {
			*node = pkt.server.node;
			*port = pkt.server.port;
			found = 0;
		}
	}
	return found;
}

static int ask_qrtr(uint32_t service, const uint8_t *req, int rlen, uint16_t t, uint8_t *ans, int asz)
{
	struct sockaddr_qrtr sq = { .sq_family = AF_QIPCRTR };
	uint32_t node = 0, port = 0;

	if (lookup(service, &node, &port)) {
		printf("  service %u: not on the bus\n", service);
		return -1;
	}
	sq.sq_node = node;
	sq.sq_port = port;
	if (sendto(sock, req, rlen, 0, (struct sockaddr *)&sq, sizeof(sq)) < 0) {
		printf("  service %u: send: %s\n", service, strerror(errno));
		return -1;
	}
	for (;;) {
		ssize_t n = recv(sock, ans, asz, 0);

		if (n < 0) {
			printf("  service %u: no answer (%s)\n", service, strerror(errno));
			return -1;
		}
		if (n >= 7 && ans[0] == 2 && get16(ans + 1) == t)
			return n;
	}
}

/* --- QMUX --- */

static int qmux_send(uint8_t service, uint8_t cid, const uint8_t *sdu, int len)
{
	uint8_t b[1024];

	if (len + 6 > (int)sizeof(b))
		return -1;
	b[0] = 1;			/* the QMUX marker */
	put16(b + 1, len + 5);		/* the length without the marker */
	b[3] = 0;			/* from the control point */
	b[4] = service;
	b[5] = cid;
	memcpy(b + 6, sdu, len);
	return write(qfd, b, len + 6) == len + 6 ? 0 : -1;
}

/* The next response of this service, client and transaction: its SDU into ans. Returns its length or -1. */
static int qmux_recv(uint8_t service, uint8_t cid, unsigned int t, uint8_t *ans, int asz)
{
	uint8_t b[4096];

	for (;;) {
		struct pollfd p = { .fd = qfd, .events = POLLIN };
		const uint8_t *sdu;
		ssize_t n;
		int slen;

		if (poll(&p, 1, wait_ms) <= 0) {
			printf("  service %u: no answer\n", service);
			return -1;
		}
		n = read(qfd, b, sizeof(b));
		if (n < 6 || b[0] != 1 || (ssize_t)get16(b + 1) + 1 > n)
			continue;
		if (b[4] != service || (service != SVC_CTL && b[5] != cid))
			continue;
		sdu = b + 6;
		slen = get16(b + 1) - 5;
		if (service == SVC_CTL) {
			if (slen < 6 || sdu[0] != 1 || sdu[1] != t)
				continue; /* not a response, or another one */
		} else {
			if (slen < 7 || sdu[0] != 2 || get16(sdu + 1) != t)
				continue;
		}
		if (slen > asz)
			return -1;
		memcpy(ans, sdu, slen);
		return slen;
	}
}

static const uint8_t *field(const uint8_t *b, int n, uint8_t type, int *len);
static uint32_t get32(const uint8_t *p);

/* A client id for a service, asked of CTL once. */
static int qmux_client(uint8_t service)
{
	uint8_t sdu[10], ans[256];
	const uint8_t *v, *r;
	int n, l;

	if (client[service])
		return client[service];
	sdu[0] = 0;			/* request */
	sdu[1] = ctl_txn;
	put16(sdu + 2, 0x0022);		/* Get Client ID */
	put16(sdu + 4, 4);
	sdu[6] = 0x01;			/* TLV 1: the service */
	put16(sdu + 7, 1);
	sdu[9] = service;
	if (qmux_send(SVC_CTL, 0, sdu, sizeof(sdu)))
		return -1;
	n = qmux_recv(SVC_CTL, 0, ctl_txn++, ans, sizeof(ans));
	if (n < 0)
		return -1;
	r = field(ans + 6, n - 6, 0x02, &l);
	if (!r || l < 4 || get16(r)) {
		printf("  service %u: no client id (error 0x%04x)\n", service, r && l >= 4 ? get16(r + 2) : 0xffff);
		return -1;
	}
	v = field(ans + 6, n - 6, 0x01, &l);
	if (!v || l < 2 || v[0] != service)
		return -1;
	client[service] = v[1];
	return v[1];
}

static void qmux_release(void)
{
	uint8_t sdu[11], ans[256];
	int s;

	for (s = 1; s < 256; s++) {
		if (!client[s])
			continue;
		sdu[0] = 0;
		sdu[1] = ctl_txn;
		put16(sdu + 2, 0x0023);	/* Release Client ID */
		put16(sdu + 4, 5);
		sdu[6] = 0x01;
		put16(sdu + 7, 2);
		sdu[9] = s;
		sdu[10] = client[s];
		if (!qmux_send(SVC_CTL, 0, sdu, sizeof(sdu)))
			qmux_recv(SVC_CTL, 0, ctl_txn++, ans, sizeof(ans));
		client[s] = 0;
	}
}

static int ask_qmux(uint8_t service, const uint8_t *req, int rlen, uint16_t t, uint8_t *ans, int asz)
{
	int cid = qmux_client(service);

	if (cid < 0)
		return -1;
	if (qmux_send(service, cid, req, rlen)) {
		printf("  service %u: write: %s\n", service, strerror(errno));
		return -1;
	}
	return qmux_recv(service, cid, t, ans, asz);
}

/* --- requests --- */

/* One request with the given fields; the answer's fields into buf. Returns their length, or -1. */
static int ask(uint8_t service, uint16_t msg, const uint8_t *tlv, int tlen, uint8_t *buf, int bsz)
{
	uint8_t req[192], ans[4096];
	uint16_t t = txn++;
	int n, len;

	if (tlen > (int)sizeof(req) - 7)
		return -1;
	req[0] = 0;
	put16(req + 1, t);
	put16(req + 3, msg);
	put16(req + 5, tlen);
	memcpy(req + 7, tlv, tlen);
	n = qfd >= 0 ? ask_qmux(service, req, 7 + tlen, t, ans, sizeof(ans))
		     : ask_qrtr(service, req, 7 + tlen, t, ans, sizeof(ans));
	if (n < 7)
		return -1;
	len = get16(ans + 5);
	if (len > n - 7 || len > bsz)
		return -1;
	memcpy(buf, ans + 7, len);
	return len;
}

/* A field of an answer: its value and length, or NULL. */
static const uint8_t *field(const uint8_t *b, int n, uint8_t type, int *len)
{
	int i = 0;

	while (i + 3 <= n) {
		int l = get16(b + i + 1);

		if (i + 3 + l > n)
			break;
		if (b[i] == type) {
			*len = l;
			return b + i + 3;
		}
		i += 3 + l;
	}
	return NULL;
}

/* The result field; prints it when it is not a success. Returns 0 on success. */
static int result(const char *what, const uint8_t *b, int n)
{
	int l;
	const uint8_t *r = field(b, n, 0x02, &l);

	if (!r || l < 4) {
		printf("  %s: no result field\n", what);
		return -1;
	}
	if (get16(r)) {
		printf("  %s: failed, error 0x%04x\n", what, get16(r + 2));
		return -1;
	}
	return 0;
}

static void string_answer(const char *what, uint8_t service, uint16_t msg)
{
	uint8_t b[1024];
	int n = ask(service, msg, NULL, 0, b, sizeof(b)), l;
	const uint8_t *s;

	if (n < 0 || result(what, b, n))
		return;
	s = field(b, n, 0x01, &l);
	printf("  %s: %.*s\n", what, s ? l : 0, s ? (const char *)s : "");
}

static const char *modes[] = { "online", "low power", "factory test", "offline", "resetting", "shutting down",
			       "persistent low power", "mode-only low power" };

static void dms(void)
{
	uint8_t b[256];
	const uint8_t *v;
	int n, l;

	printf("DMS (device management)\n");
	string_answer("manufacturer", SVC_DMS, 0x0021);
	string_answer("model", SVC_DMS, 0x0022);
	string_answer("revision", SVC_DMS, 0x0023);
	n = ask(SVC_DMS, 0x002d, NULL, 0, b, sizeof(b));
	if (n >= 0 && !result("operating mode", b, n) && (v = field(b, n, 0x01, &l)) && l >= 1)
		printf("  operating mode: %u (%s)\n", v[0], v[0] < 8 ? modes[v[0]] : "?");
}

static void set_mode(uint8_t mode)
{
	uint8_t tlv[4] = { 0x01, 1, 0, mode }, b[256];
	int n;

	printf("DMS: operating mode to %u (%s)\n", mode, modes[mode]);
	n = ask(SVC_DMS, 0x002e, tlv, sizeof(tlv), b, sizeof(b));
	if (n >= 0 && !result("set operating mode", b, n))
		printf("  done\n");
}

static const char *rat(uint8_t r)
{
	static const char *n[] = { "none", "cdma 1x", "cdma 1xEV-DO", "AMPS", "GSM", "UMTS", "?", "?", "LTE",
				   "TD-SCDMA" };

	return r < 10 ? n[r] : "?";
}

static void nas(void)
{
	static const char *reg[] = { "not registered, not searching", "registered", "not registered, searching",
				     "registration denied", "unknown" };
	uint8_t b[1024];
	const uint8_t *v;
	int n, l, i;

	printf("NAS (network access)\n");
	n = ask(SVC_NAS, 0x0024, NULL, 0, b, sizeof(b));
	if (n >= 0 && !result("serving system", b, n)) {
		v = field(b, n, 0x01, &l);
		if (v && l >= 5) {
			printf("  registration: %u (%s), circuit attach %u, packet attach %u, network %u, radios:",
			       v[0], v[0] < 5 ? reg[v[0]] : "?", v[1], v[2], v[3]);
			for (i = 0; i < v[4] && 5 + i < l; i++)
				printf(" %s", rat(v[5 + i]));
			printf("\n");
		}
		v = field(b, n, 0x12, &l);
		if (v && l >= 5)
			printf("  operator: MCC %u MNC %u, %.*s\n", get16(v), get16(v + 2),
			       l - 5 < v[4] ? l - 5 : v[4], (const char *)v + 5);
		v = field(b, n, 0x11, &l);
		if (v && l >= 1)
			printf("  roaming indicator: %u\n", v[0]);
	}
	n = ask(SVC_NAS, 0x0020, NULL, 0, b, sizeof(b));
	if (n >= 0 && !result("signal", b, n) && (v = field(b, n, 0x01, &l)) && l >= 2)
		printf("  signal: %d dBm on %s\n", (int8_t)v[0], rat(v[1]));
}

/* the first SIM or USIM application seen by uim(): its slot, AID and state, for provision() */
static uint8_t prov_aid[32];
static int prov_aid_len = -1, prov_slot, prov_state, prov_pin1, uim_quiet;

#define UP(...) do { if (!uim_quiet) printf(__VA_ARGS__); } while (0)
static void uim(void)
{
	static const char *card[] = { "absent", "present", "error" };
	static const char *app[] = { "unknown", "SIM", "USIM", "RUIM", "CSIM", "ISIM" };
	static const char *astate[] = { "unknown", "detected", "PIN1 or UPIN required", "PUK1 or PUK for UPIN required",
					"personalization check", "PIN1 blocked", "illegal", "ready" };
	static const char *pin[] = { "unknown", "enabled, not verified", "enabled, verified", "disabled", "blocked",
				     "permanently blocked" };
	static const char *perso[] = { "unknown", "in progress", "ready", "code required", "PUK required",
				       "permanently blocked" };
	static const char *feature[] = { "GW network", "GW network subset", "GW service provider", "GW corporate",
					 "GW UIM", "1X network type 1", "1X network type 2", "1X HRPD", "1X service provider",
					 "1X corporate", "1X RUIM", "unknown" };
	uint8_t b[1024];
	const uint8_t *v, *e;
	int n, l, s, a, ns, na;

	UP("UIM (the SIM)\n");
	n = ask(SVC_UIM, 0x002f, NULL, 0, b, sizeof(b));
	if (n < 0 || result("card status", b, n))
		return;
	/* field 0x10: four 16-bit indexes, the number of slots; per slot: card state, UPIN state, UPIN retries,
	 * UPUK retries, error, the number of applications; per application: type, state, personalization state,
	 * feature, two retry counts, AID length and AID, UPIN in use, PIN1 state, PIN1 and PUK1 retries, PIN2
	 * state, PIN2 and PUK2 retries. The AID names the application (a standard value), not the card. */
	v = field(b, n, 0x10, &l);
	if (!v || l < 9) {
		UP("  card status: no slot field\n");
		return;
	}
	e = v + l;
	ns = v[8];
	v += 9;
	for (s = 0; s < ns && v + 6 <= e; s++) {
		UP("  slot %d: card %u (%s), error %u, applications %u\n", s + 1, v[0], v[0] < 3 ? card[v[0]] : "?",
		       v[4], v[5]);
		na = v[5];
		v += 6;
		for (a = 0; a < na && v + 7 <= e; a++) {
			int aid = v[6];

			if (v + 7 + aid + 7 > e)
				return;
			if (prov_aid_len < 0 && (v[0] == 1 || v[0] == 2) && aid <= (int)sizeof(prov_aid)) {
				prov_slot = s + 1;
				prov_state = v[1];
				prov_pin1 = v[7 + aid + 1];
				prov_aid_len = aid;
				memcpy(prov_aid, v + 7, aid);
			}
			UP("    application %d: %s, %s; PIN1 %s, %u tries left\n", a + 1, v[0] < 6 ? app[v[0]] : "?",
			       v[1] < 8 ? astate[v[1]] : "?", v[7 + aid + 1] < 6 ? pin[v[7 + aid + 1]] : "?",
			       v[7 + aid + 2]);
			UP("      personalization (network lock): %s, feature %u (%s), %u tries, %u unblock tries\n",
			       v[2] < 6 ? perso[v[2]] : "?", v[3], v[3] < 12 ? feature[v[3]] : "?", v[4], v[5]);
			v += 7 + aid + 7;
		}
	}
}

#undef UP

/* UIM Get Configuration: whether the modem provisions SIM applications by itself, the personalization
 * features, and whether it holds the subscription back ("halt subscription") until the host releases it. */
static void uimconfig(void)
{
	uint8_t tlv[7] = { 0x10, 4, 0, 0x07, 0, 0, 0 }, b[256];
	const uint8_t *v;
	int n, l, i;

	printf("UIM configuration\n");
	n = ask(SVC_UIM, 0x003a, tlv, sizeof(tlv), b, sizeof(b));
	if (n < 0 || result("get configuration", b, n))
		return;
	if ((v = field(b, n, 0x10, &l)) && l >= 1)
		printf("  automatic selection (provisioning by the modem): %u\n", v[0]);
	if ((v = field(b, n, 0x11, &l)) && l >= 1) {
		printf("  personalization features: %u", v[0]);
		for (i = 0; i < v[0] && 1 + 3 * i + 2 < l; i++)
			printf(" [feature %u, %u verify, %u unblock]", v[1 + 3 * i], v[2 + 3 * i], v[3 + 3 * i]);
		printf("\n");
	}
	if ((v = field(b, n, 0x12, &l)) && l >= 1)
		printf("  halt subscription: %u\n", v[0]);
}

/* UIM Subscription OK: where the modem halts the subscription ("halt subscription" 1), the host releases it
 * for the primary GW provisioning session once the SIM has been provisioned, as Qualcomm's RIL does. */
static void subok(void)
{
	uint8_t tlv[] = { 0x01, 2, 0, 0, 0,	/* session: primary GW provisioning, no AID */
			  0x02, 1, 0, 1 },	/* ok for subscription */
		b[256];
	int n, tries;

	printf("UIM: subscription OK for the primary GW session\n");
	n = ask(SVC_UIM, 0x0040, tlv, sizeof(tlv), b, sizeof(b));
	if (n >= 0 && !result("subscription ok", b, n))
		printf("  done\n");
	for (tries = 0; tries < 5; tries++) {
		sleep(2);
		prov_aid_len = -1;
		uim();
		if (prov_state == 7)
			break;
	}
}

/* UIM Change Provisioning Session: the primary GW session activated on the card's SIM or USIM application,
 * as Windows' RIL and ModemManager do where the modem does not do it by itself (the application stays
 * "detected"). The AID is sent back to the modem as it came, never printed. */
static void provision(void)
{
	uint8_t tlv[48], b[256];
	int n, k = 0, tries;

	prov_aid_len = -1;
	uim();
	if (prov_aid_len < 0) {
		printf("  no SIM or USIM application to provision\n");
		return;
	}
	tlv[k++] = 0x01;		/* session change: primary GW provisioning, activate */
	put16(tlv + k, 2);
	k += 2;
	tlv[k++] = 0;
	tlv[k++] = 1;
	tlv[k++] = 0x10;		/* application: slot, AID */
	put16(tlv + k, 2 + prov_aid_len);
	k += 2;
	tlv[k++] = prov_slot;
	tlv[k++] = prov_aid_len;
	memcpy(tlv + k, prov_aid, prov_aid_len);
	k += prov_aid_len;
	printf("UIM: activate the primary GW provisioning session on slot %d\n", prov_slot);
	n = ask(SVC_UIM, 0x0038, tlv, k, b, sizeof(b));
	if (n >= 0 && !result("change provisioning session", b, n))
		printf("  done\n");
	for (tries = 0; tries < 5; tries++) {
		sleep(2);
		prov_aid_len = -1;
		uim();
		if (prov_state == 7)
			break;
	}
}

/* --- SMS --- */

/* The next indication of a service with the given message id before the deadline: its fields into buf.
 * Returns their length, or -1. */
static int qmux_ind(uint8_t service, uint16_t msg, time_t deadline, uint8_t *buf, int bsz)
{
	uint8_t b[4096];

	while (!stopping && time(NULL) < deadline) {
		struct pollfd p = { .fd = qfd, .events = POLLIN };
		const uint8_t *sdu;
		ssize_t n;
		int slen, len;

		if (poll(&p, 1, 1000) <= 0)
			continue;
		n = read(qfd, b, sizeof(b));
		if (n < 13 || b[0] != 1 || (ssize_t)get16(b + 1) + 1 > n)
			continue;
		if (b[4] != service || (b[5] != client[service] && b[5] != 0xff))
			continue;
		sdu = b + 6;
		slen = get16(b + 1) - 5;
		if (slen < 7 || sdu[0] != 4 || get16(sdu + 3) != msg)
			continue;
		len = get16(sdu + 5);
		if (len > slen - 7 || len > bsz)
			continue;
		memcpy(buf, sdu + 7, len);
		return len;
	}
	return -1;
}

/* GSM 03.38's default alphabet, and its extension table after 0x1b */
static const char *gsm7[128] = {
	"@", "£", "$", "¥", "è", "é", "ù", "ì", "ò", "Ç", "\n", "Ø", "ø", "\r", "Å", "å",
	"Δ", "_", "Φ", "Γ", "Λ", "Ω", "Π", "Ψ", "Σ", "Θ", "Ξ", "", "Æ", "æ", "ß", "É",
	" ", "!", "\"", "#", "¤", "%", "&", "'", "(", ")", "*", "+", ",", "-", ".", "/",
	"0", "1", "2", "3", "4", "5", "6", "7", "8", "9", ":", ";", "<", "=", ">", "?",
	"¡", "A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M", "N", "O",
	"P", "Q", "R", "S", "T", "U", "V", "W", "X", "Y", "Z", "Ä", "Ö", "Ñ", "Ü", "§",
	"¿", "a", "b", "c", "d", "e", "f", "g", "h", "i", "j", "k", "l", "m", "n", "o",
	"p", "q", "r", "s", "t", "u", "v", "w", "x", "y", "z", "ä", "ö", "ñ", "ü", "à" };

static const char *gsm7ext(int c)
{
	switch (c) {
	case 0x0a: return "\f";
	case 0x14: return "^";
	case 0x28: return "{";
	case 0x29: return "}";
	case 0x2f: return "\\";
	case 0x3c: return "[";
	case 0x3d: return "~";
	case 0x3e: return "]";
	case 0x40: return "|";
	case 0x65: return "€";
	default: return "?";
	}
}

static void utf8(uint32_t c)
{
	if (c < 0x80)
		putchar(c);
	else if (c < 0x800)
		printf("%c%c", 0xc0 | c >> 6, 0x80 | (c & 0x3f));
	else if (c < 0x10000)
		printf("%c%c%c", 0xe0 | c >> 12, 0x80 | ((c >> 6) & 0x3f), 0x80 | (c & 0x3f));
	else
		printf("%c%c%c%c", 0xf0 | c >> 18, 0x80 | ((c >> 12) & 0x3f), 0x80 | ((c >> 6) & 0x3f), 0x80 | (c & 0x3f));
}

/* An SMS-DELIVER as 27.005's PDU (the service centre's address first): its time, alphabet and text. The
 * sender is not printed, only whether it is a number or a name. */
static void sms_pdu(const uint8_t *p, int n)
{
	int i = 0, fo, oal, toa, dcs, udl, alpha = 0, udhl = 0, k;
	const uint8_t *ud;

	if (n < 1 || (i = 1 + p[0]) >= n)
		goto bad;
	fo = p[i++];
	if ((fo & 3) != 0) {
		printf("  not a delivered message (type %d)\n", fo & 3);
		return;
	}
	if (i + 2 > n)
		goto bad;
	oal = p[i++];
	toa = p[i++];
	i += (oal + 1) / 2;
	if (i + 2 + 7 + 1 > n)
		goto bad;
	i++;				/* protocol identifier */
	dcs = p[i++];
	if ((dcs & 0xc0) == 0)
		alpha = (dcs >> 2) & 3;
	else if ((dcs & 0xf0) == 0xf0)
		alpha = dcs & 4 ? 1 : 0;
	else if ((dcs & 0xf0) == 0xe0)
		alpha = 2;
#define SO(x) ((p[x] & 0x0f) * 10 + (p[x] >> 4))
	k = (p[i + 6] & 0x07) * 10 + (p[i + 6] >> 4);	/* the zone in quarter hours; bit 3 its sign */
	printf("  received 20%02d-%02d-%02d %02d:%02d:%02d UTC%s%d:%02d, from %s\n", SO(i), SO(i + 1), SO(i + 2),
	       SO(i + 3), SO(i + 4), SO(i + 5), p[i + 6] & 0x08 ? "-" : "+", k / 4, k % 4 * 15,
	       (toa & 0x70) == 0x50 ? "a name (not printed)" : "a number (not printed)");
#undef SO
	i += 7;
	udl = p[i++];
	ud = p + i;
	if (fo & 0x40 && i < n)
		udhl = ud[0] + 1;
	if (alpha == 0) {
		int skip = (udhl * 8 + 6) / 7, bytes = (udl * 7 + 7) / 8, esc = 0;

		if (i + bytes > n)
			goto bad;
		printf("  text (%d septets%s): \"", udl - skip, udhl ? ", part of a longer one" : "");
		for (k = skip; k < udl; k++) {
			int pos = k * 7, c = (ud[pos / 8] >> (pos % 8)) & 0x7f;

			if (pos % 8 > 1 && pos / 8 + 1 < bytes)
				c = (c | ud[pos / 8 + 1] << (8 - pos % 8)) & 0x7f;
			if (esc)
				printf("%s", gsm7ext(c));
			else if (c != 0x1b)
				printf("%s", gsm7[c]);
			esc = c == 0x1b && !esc;
		}
		printf("\"\n");
	} else if (alpha == 2) {
		if (i + udl > n)
			goto bad;
		printf("  text (UCS-2%s): \"", udhl ? ", part of a longer one" : "");
		for (k = udhl; k + 1 < udl; k += 2) {
			uint32_t c = ud[k] << 8 | ud[k + 1];

			if (c >= 0xd800 && c < 0xdc00 && k + 3 < udl) {
				c = 0x10000 + ((c - 0xd800) << 10) + ((ud[k + 2] << 8 | ud[k + 3]) - 0xdc00);
				k += 2;
			}
			utf8(c);
		}
		printf("\"\n");
	} else {
		printf("  8-bit data, %d bytes (not printed)\n", udl);
	}
	return;
bad:
	printf("  a PDU this decoder does not follow (%d bytes)\n", n);
}

/* WMS List Messages per storage: how many, by tag; nothing of their content */
static void smscount(void)
{
	static const char *tag[] = { "received, read", "received, not read", "sent", "not sent" };
	/* storage, tag, message mode: this firmware answers "missing argument" (0x11) without the tag (10 Dec
	 * 2026, under Android #25), so each tag is asked for by itself */
	uint8_t tlv[12] = { 0x01, 1, 0, 0, 0x11, 1, 0, 0, 0x12, 1, 0, 1 }, b[4096];
	const uint8_t *v;
	int n, l, s, t, c[4], total, ok;

	printf("WMS (stored messages, counted only)\n");
	for (s = 0; s < 2; s++) {
		total = 0;
		ok = 0;
		for (t = 0; t < 4; t++) {
			tlv[3] = s;		/* 0 the SIM, 1 the modem's memory */
			tlv[7] = t;
			c[t] = 0;
			n = ask(SVC_WMS, 0x0031, tlv, sizeof(tlv), b, sizeof(b));
			if (n < 0 || result(s ? "list (modem)" : "list (SIM)", b, n) || !(v = field(b, n, 0x01, &l)) ||
			    l < 4)
				continue;
			ok = 1;
			c[t] = get32(v);
			total += c[t];
		}
		if (!ok)
			continue;
		printf("  %s: %d", s ? "modem" : "SIM", total);
		for (t = 0; t < 4; t++)
			if (c[t])
				printf(", %d %s", c[t], tag[t]);
		printf("\n");
	}
}

/* GSM 7-bit packing of text whose characters have the same code in GSM's default alphabet as in ASCII
 * (letters, digits, space): returns the number of bytes */
static int pack7(const char *t, uint8_t *o)
{
	int n = strlen(t), k, bytes = (n * 7 + 7) / 8;

	memset(o, 0, bytes);
	for (k = 0; k < n; k++) {
		int pos = k * 7, c = t[k] & 0x7f;

		o[pos / 8] |= c << (pos % 8);
		if (pos % 8 > 1)
			o[pos / 8 + 1] |= c >> (8 - pos % 8);
	}
	return bytes;
}

/* One SMS from the phone to its own number (the owner's choice of 10 Dec 2026: no other phone to send one
 * from). The number is the SIM's, asked of DMS (Get MSISDN) and never printed: only how many digits it has
 * and the form it is taken in. The text says what it is and carries the phone's clock, to tell it from any
 * other: "relumia SMS test <hhmmss>". Returns 0 when the network took it. */
static int smsself(void)
{
	uint8_t b[1024], pdu[200], tlv[220];
	const uint8_t *v;
	char num[24], text[48];
	int n, l, i, nd = 0, plus = 0, intl, k = 0;
	time_t now = time(NULL);
	struct tm tm;

	n = ask(SVC_DMS, 0x0024, NULL, 0, b, sizeof(b));
	if (n < 0 || result("own number", b, n) || !(v = field(b, n, 0x01, &l))) {
		printf("SMS: the SIM gives no number of its own: nothing sent\n");
		return -1;
	}
	for (i = 0; i < l && nd < 20; i++) {
		if (v[i] == '+' && nd == 0)
			plus = 1;
		else if (v[i] >= '0' && v[i] <= '9')
			num[nd++] = v[i];
	}
	if (nd < 6) {
		printf("SMS: the SIM's own number is empty or short (%d digits): nothing sent\n", nd);
		return -1;
	}
	/* with "+", or 11 digits or more not beginning with 0: international; otherwise as the network numbers */
	intl = plus || (nd >= 11 && num[0] != '0');
	printf("SMS: own number from the SIM, %d digits%s, taken as %s (not printed)\n", nd, plus ? " with +" : "",
	       intl ? "international" : "national");
	gmtime_r(&now, &tm);
	snprintf(text, sizeof(text), "relumia SMS test %02d%02d%02d", tm.tm_hour, tm.tm_min, tm.tm_sec);
	pdu[k++] = 0x00;		/* the service centre: the SIM's own */
	pdu[k++] = 0x01;		/* SMS-SUBMIT, no validity period, no status report */
	pdu[k++] = 0x00;		/* message reference: the modem's */
	pdu[k++] = nd;
	pdu[k++] = intl ? 0x91 : 0x81;
	for (i = 0; i < nd; i += 2)
		pdu[k++] = (i + 1 < nd ? num[i + 1] - '0' : 0xf) << 4 | (num[i] - '0');
	memset(num, 0, sizeof(num));
	pdu[k++] = 0x00;		/* protocol identifier */
	pdu[k++] = 0x00;		/* GSM 7-bit, no class */
	pdu[k++] = strlen(text);
	k += pack7(text, pdu + k);
	tlv[0] = 0x01;			/* raw message: format, length, PDU */
	put16(tlv + 1, 3 + k);
	tlv[3] = 6;			/* GSM/WCDMA point to point */
	put16(tlv + 4, k);
	memcpy(tlv + 6, pdu, k);
	memset(pdu, 0, sizeof(pdu));
	printf("SMS: sending \"%s\" (%d septets)\n", text, (int)strlen(text));
	wait_ms = 60000;
	n = ask(SVC_WMS, 0x0020, tlv, 6 + k, b, sizeof(b));
	wait_ms = 3000;
	memset(tlv, 0, sizeof(tlv));
	if (n < 0)
		return -1;
	if (result("raw send", b, n)) {
		if ((v = field(b, n, 0x12, &l)) && l >= 3)
			printf("  RP cause %u, TP cause 0x%02x\n", get16(v), v[2]);
		if ((v = field(b, n, 0x13, &l)) && l >= 1)
			printf("  failure: %s\n", v[0] ? "permanent" : "temporary");
		return -1;
	}
	if ((v = field(b, n, 0x01, &l)) && l >= 2)
		printf("  the network took it: message reference %u\n", get16(v));
	else
		printf("  the network took it\n");
	return 0;
}

/* Wait up to <seconds> for new messages: WMS Set Event Report (new MT message), then each one that comes
 * read (Raw Read from where the modem stored it, or as it came on a transfer route, acknowledged when the
 * modem asks for it) and decoded. Messages stored before are not read. */
static void smswait(int seconds, int self)
{
	uint8_t tlv[16], b[4096], r[4096];
	const uint8_t *v, *w;
	time_t deadline = time(NULL) + seconds;
	int n, l, m, wl, got = 0;

	smscount();
	tlv[0] = 0x10;			/* new MT message indicator: on */
	put16(tlv + 1, 1);
	tlv[3] = 1;
	n = ask(SVC_WMS, 0x0001, tlv, 4, b, sizeof(b));
	if (n < 0 || result("set event report", b, n))
		return;
	if (self && smsself())
		return;
	printf("WMS: waiting up to %d s for a message\n", seconds);
	while ((n = qmux_ind(SVC_WMS, 0x0001, deadline, b, sizeof(b))) >= 0) {
		if ((v = field(b, n, 0x10, &l)) && l >= 5) {
			printf("SMS %d: stored (%s)\n", ++got, v[0] ? "modem" : "SIM");
			tlv[0] = 0x01;
			put16(tlv + 1, 5);
			memcpy(tlv + 3, v, 5);
			tlv[8] = 0x10;		/* message mode: GSM/UMTS */
			put16(tlv + 9, 1);
			tlv[11] = 1;
			m = ask(SVC_WMS, 0x0022, tlv, 12, r, sizeof(r));
			if (m >= 0 && !result("raw read", r, m) && (w = field(r, m, 0x01, &wl)) && wl >= 4 &&
			    4 + (int)get16(w + 2) <= wl)
				sms_pdu(w + 4, get16(w + 2));
		} else if ((v = field(b, n, 0x11, &l)) && l >= 8 && 8 + (int)get16(v + 6) <= l) {
			printf("SMS %d: on a transfer route\n", ++got);
			sms_pdu(v + 8, get16(v + 6));
			if (v[0] == 0) {	/* the modem wants an acknowledgement */
				tlv[0] = 0x01;
				put16(tlv + 1, 6);
				memcpy(tlv + 3, v + 1, 4);	/* transaction id */
				tlv[7] = 1;			/* GSM/UMTS */
				tlv[8] = 1;			/* success */
				m = ask(SVC_WMS, 0x0037, tlv, 9, r, sizeof(r));
				if (m >= 0 && !result("send ack", r, m))
					printf("  acknowledged\n");
			}
		} else {
			printf("WMS: an event report without a message\n");
		}
	}
	printf("WMS: %d message%s in %d s\n", got, got == 1 ? "" : "s", seconds);
	smscount();
}

/* --- voice (#36): a call to this phone, answered, held and ended. For the voice path's window, where no
 * Android dials: the owner calls the phone from another one. Only states are printed: the caller's number
 * (the indication's TLV 0x11) is never read. --- */

static const char *cstate(int s)
{
	static const char *n[] = { "?", "originating", "incoming", "in conversation", "cc in progress", "alerting",
				   "on hold", "waiting", "disconnecting", "ended", "setup" };

	return s >= 0 && s <= 0x0a ? n[s] : "?";
}

static void call_end(int id)
{
	uint8_t tlv[4], r[512];
	int n;

	tlv[0] = 0x01;			/* call id */
	put16(tlv + 1, 1);
	tlv[3] = id;
	n = ask(SVC_VOICE, 0x0021, tlv, 4, r, sizeof(r));
	if (n >= 0 && !result("end call", r, n))
		printf("voice: call %d: hung up\n", id);
}

static void answer(int seconds)
{
	uint8_t tlv[8], b[4096], r[512];
	const uint8_t *v;
	time_t ring = time(NULL) + 120, end = 0;
	int n, l, k, id = -1, ended = 0;

	if (qfd < 0) {
		printf("voice: needs the QMUX device (-d /dev/wwan0qmi0)\n");
		return;
	}
	tlv[0] = 0x13;			/* call notifications: on */
	put16(tlv + 1, 1);
	tlv[3] = 1;
	n = ask(SVC_VOICE, 0x0003, tlv, 4, b, sizeof(b));
	if (n < 0 || result("indication register", b, n))
		return;
	printf("voice: waiting up to 120 s for a call; it is answered and held %d s\n", seconds);
	while (!stopping && !ended && (n = qmux_ind(SVC_VOICE, 0x002e, end ? end : ring, b, sizeof(b))) >= 0) {
		if (!(v = field(b, n, 0x01, &l)) || l < 1)
			continue;
		for (k = 0; k < v[0] && 1 + 7 * (k + 1) <= l; k++) {
			const uint8_t *c = v + 1 + 7 * k;

			printf("voice: call %u %s (%s, type %u)\n", c[0], cstate(c[1]),
			       c[3] == 2 ? "to this phone" : "from this phone", c[2]);
			if (c[1] == 2 && id < 0) {
				id = c[0];
				tlv[0] = 0x01;
				put16(tlv + 1, 1);
				tlv[3] = id;
				n = ask(SVC_VOICE, 0x0022, tlv, 4, r, sizeof(r));
				if (n < 0 || result("answer", r, n)) {
					call_end(id);
					return;
				}
				printf("voice: call %d answered, held %d s\n", id, seconds);
				end = time(NULL) + seconds;
			}
			if (c[1] == 9 && c[0] == id) {
				const uint8_t *w = field(b, n, 0x14, &l);

				if (w && l >= 4)
					printf("voice: call %d ended by the network or the far end, QMI reason %u\n", id,
					       get16(w + 2));
				else
					printf("voice: call %d ended, no reason given\n", id);
				ended = 1;
			}
		}
	}
	if (id < 0)
		printf("voice: no call came\n");
	else if (!ended)
		call_end(id);
}

/* --- data --- */

static uint32_t get32(const uint8_t *p)
{
	return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put32(uint8_t *p, uint32_t v)
{
	put16(p, v & 0xffff);
	put16(p + 2, v >> 16);
}

/* QMI's IPv4 addresses: a 32-bit value, its most significant byte the first octet */
/* DPM Open Port with one control port (TLV 0x10: count, then name (u8 length), type, interface) */
static void dpm(const char *port, uint32_t type, uint32_t iface)
{
	uint8_t tlv[64], b[256];
	int nl = strlen(port), n;

	if (nl > 32) {
		printf("dpm: port name too long\n");
		return;
	}
	tlv[0] = 0x10;
	put16(tlv + 1, 2 + nl + 8);
	tlv[3] = 1;
	tlv[4] = nl;
	memcpy(tlv + 5, port, nl);
	put32(tlv + 5 + nl, type);
	put32(tlv + 9 + nl, iface);
	n = ask(SVC_DPM, 0x0020, tlv, 13 + nl, b, sizeof(b));
	if (n < 0) {
		printf("dpm: no answer\n");
		return;
	}
	if (!result("dpm open port", b, n))
		printf("dpm: %s opened (type %u, interface %u)\n", port, type, iface);
}

static void ip4(char *s, size_t n, uint32_t v)
{
	snprintf(s, n, "%u.%u.%u.%u", v >> 24, (v >> 16) & 0xff, (v >> 8) & 0xff, v & 0xff);
}

/* NAS serving system: 1 when registered with packet attach, 0 when not, -1 when the modem does not say */
static int attached(void)
{
	uint8_t b[1024];
	const uint8_t *v;
	int n, l;

	n = ask(SVC_NAS, 0x0024, NULL, 0, b, sizeof(b));
	if (n < 0 || result("serving system", b, n) || !(v = field(b, n, 0x01, &l)) || l < 3)
		return -1;
	return v[0] == 1 && v[2] == 1;
}

/* What the host does for a SIM on this modem (12:41 to 12:45 on 10 Dec 2026): online, the provisioning
 * session, the subscription released; then registration is waited for, up to 30 s. */
static void attach(void)
{
	int i;

	set_mode(0);
	/* 14:19 on 10 Dec 2026: provisioning sent before the card had been read (PIN1's state still unknown)
	 * did not take, and the phone searched. Wait for the card first, up to 30 s. */
	uim_quiet = 1;
	for (i = 0; i < 15 && !stopping; i++) {
		prov_aid_len = -1;
		prov_pin1 = 0;
		uim();
		if (prov_aid_len >= 0 && prov_pin1 != 0)
			break;
		sleep(2);
	}
	uim_quiet = 0;
	printf("attach: the card read after about %d s\n", 2 * i);
	provision();
	if (prov_state != 7)
		subok();
	for (i = 0; i < 15 && !stopping; i++) {
		if (attached() == 1)
			break;
		sleep(2);
	}
	printf("attach: %s after about %d s\n", attached() == 1 ? "registered, packet attach" : "NOT attached", 2 * i);
	nas();
}

/* WDA Get Data Format, and with rawip the port set to raw IP (BAM-DMUX's interfaces carry bare IP packets:
 * qcom_bam_dmux makes them ARPHRD_RAWIP) without QoS header or aggregation, when it is not already. */
static void format(int rawip)
{
	static const char *llp[] = { "unknown", "802.3", "raw IP" };
	uint8_t b[256], tlv[25];
	const uint8_t *v;
	uint32_t link = 0;
	int n, l, k = 0;

	printf("WDA (data format)\n");
	n = ask(SVC_WDA, 0x0021, NULL, 0, b, sizeof(b));
	if (n < 0 || result("get data format", b, n))
		return;
	if ((v = field(b, n, 0x10, &l)) && l >= 1)
		printf("  QoS header: %u\n", v[0]);
	if ((v = field(b, n, 0x11, &l)) && l >= 4) {
		link = get32(v);
		printf("  link layer: %u (%s)\n", link, link < 3 ? llp[link] : "?");
	}
	if ((v = field(b, n, 0x12, &l)) && l >= 4)
		printf("  uplink aggregation: %u\n", get32(v));
	if ((v = field(b, n, 0x13, &l)) && l >= 4)
		printf("  downlink aggregation: %u\n", get32(v));
	if (!rawip || link == 2)
		return;
	tlv[k++] = 0x10;		/* no QoS header */
	put16(tlv + k, 1);
	k += 2;
	tlv[k++] = 0;
	tlv[k++] = 0x11;		/* link layer: raw IP */
	put16(tlv + k, 4);
	k += 2;
	put32(tlv + k, 2);
	k += 4;
	tlv[k++] = 0x12;		/* no uplink aggregation */
	put16(tlv + k, 4);
	k += 2;
	put32(tlv + k, 0);
	k += 4;
	tlv[k++] = 0x13;		/* no downlink aggregation */
	put16(tlv + k, 4);
	k += 2;
	put32(tlv + k, 0);
	k += 4;
	n = ask(SVC_WDA, 0x0020, tlv, k, b, sizeof(b));
	if (n < 0 || result("set data format", b, n))
		return;
	if ((v = field(b, n, 0x11, &l)) && l >= 4)
		printf("  set: link layer now %u (%s)\n", get32(v), get32(v) < 3 ? llp[get32(v)] : "?");
}

/* WDS Get Profile List and Get Profile Settings for 3GPP: name, APN, PDP type; of credentials only whether
 * there are any */
static void profiles(void)
{
	static const char *pdp[] = { "IPv4", "PPP", "IPv6", "IPv4v6" };
	uint8_t tlv[5] = { 0x10, 1, 0, 0, 0 }, b[2048], s[1024];
	const uint8_t *v, *p, *e, *a;
	int n, l, m, al, i, cnt;

	printf("WDS (stored profiles)\n");
	n = ask(SVC_WDS, 0x002a, tlv, 4, b, sizeof(b));
	if (n < 0 || result("profile list", b, n))
		return;
	v = field(b, n, 0x01, &l);
	if (!v || l < 1) {
		printf("  no profile list\n");
		return;
	}
	cnt = v[0];
	p = v + 1;
	e = v + l;
	printf("  %d profiles\n", cnt);
	for (i = 0; i < cnt && p + 3 <= e && p + 3 + p[2] <= e; i++, p += 3 + p[2]) {
		printf("  profile %u: \"%.*s\"", p[1], p[2], (const char *)p + 3);
		tlv[0] = 0x01;
		put16(tlv + 1, 2);
		tlv[3] = p[0];
		tlv[4] = p[1];
		m = ask(SVC_WDS, 0x002b, tlv, 5, s, sizeof(s));
		if (m < 0 || result("profile settings", s, m)) {
			printf("\n");
			continue;
		}
		if ((a = field(s, m, 0x14, &al)))
			printf(", APN \"%.*s\"", al, (const char *)a);
		if ((a = field(s, m, 0x11, &al)) && al >= 1)
			printf(", %s", a[0] < 4 ? pdp[a[0]] : "PDP ?");
		if ((a = field(s, m, 0x1d, &al)) && al >= 1)
			printf(", authentication %u", a[0]);
		if ((a = field(s, m, 0x1b, &al)) && al > 0)
			printf(", a user name set");
		printf("\n");
	}
}

/* NAS Get Sys Info (0x004d): per radio the service status and the service domain (circuit, packet), nothing
 * else (cell and area ids are in the same fields and are not printed); NAS Get System Selection Preference
 * (0x0034): the mode and the service domain asked for */
static void sysinfo(void)
{
	static const char *st[] = { "no service", "limited", "service", "limited regional", "power save" };
	static const char *dom[] = { "none", "circuit", "packet", "circuit+packet", "camped" };
	static const struct { uint8_t s, i; const char *n; } r[] = { { 0x12, 0x17, "GSM" }, { 0x13, 0x18, "UMTS" },
								  { 0x14, 0x19, "LTE" } };
	uint8_t b[2048];
	const uint8_t *v;
	int n, l, j;

	printf("NAS (service per radio)\n");
	n = ask(SVC_NAS, 0x004d, NULL, 0, b, sizeof(b));
	if (n >= 0 && !result("sys info", b, n)) {
		for (j = 0; j < 3; j++) {
			if ((v = field(b, n, r[j].s, &l)) && l >= 2)
				printf("  %s: %s (true: %s)", r[j].n, v[0] < 5 ? st[v[0]] : "?", v[1] < 5 ? st[v[1]] : "?");
			else
				continue;
			if (l >= 3)
				printf(", preferred data path %u", v[2]);
			if ((v = field(b, n, r[j].i, &l)) && l >= 4)
				printf("; domain %s%s, capability %s%s", v[1] < 5 ? dom[v[1]] : "?", v[0] ? "" : " (not valid)",
				       v[3] < 5 ? dom[v[3]] : "?", v[2] ? "" : " (not valid)");
			printf("\n");
		}
	}
	n = ask(SVC_NAS, 0x0034, NULL, 0, b, sizeof(b));
	if (n >= 0 && !result("system selection preference", b, n)) {
		if ((v = field(b, n, 0x11, &l)) && l >= 2)
			printf("  mode preference 0x%04x\n", get16(v));
		if ((v = field(b, n, 0x18, &l)) && l >= 4)
			printf("  service domain preference %u (0 circuit, 1 packet, 2 both, 3 packet attach, 4 packet detach)\n",
			       get32(v));
	}
}

static void on_signal(int s)
{
	(void)s;
	stopping = 1;
}

/* WDS Get Runtime Settings: the session's address and the rest, into /tmp/wwan.env for the shell. Printed
 * only coarsely: the address the network gave is the subscriber's for as long as the session lasts. */
static int runtime(void)
{
	uint8_t tlv[7] = { 0x10, 4, 0 }, b[2048];
	const uint8_t *v;
	uint32_t addr = 0, gw = 0, mask = 0, dns[2] = { 0, 0 }, mtu = 0;
	char a[20], g[20], d0[20], d1[20];
	int n, l, prefix = 0;
	FILE *f;

	put32(tlv + 3, 1u << 3 | 1u << 4 | 1u << 8 | 1u << 9 | 1u << 13);	/* APN, DNS, address, gateway, MTU */
	n = ask(SVC_WDS, 0x002d, tlv, sizeof(tlv), b, sizeof(b));
	if (n < 0 || result("runtime settings", b, n))
		return -1;
	if ((v = field(b, n, 0x14, &l)))
		printf("  APN \"%.*s\"\n", l, (const char *)v);
	if ((v = field(b, n, 0x1e, &l)) && l >= 4)
		addr = get32(v);
	if ((v = field(b, n, 0x20, &l)) && l >= 4)
		gw = get32(v);
	if ((v = field(b, n, 0x21, &l)) && l >= 4)
		mask = get32(v);
	if ((v = field(b, n, 0x15, &l)) && l >= 4)
		dns[0] = get32(v);
	if ((v = field(b, n, 0x16, &l)) && l >= 4)
		dns[1] = get32(v);
	if ((v = field(b, n, 0x29, &l)) && l >= 4)
		mtu = get32(v);
	for (prefix = 0; prefix < 32 && (mask & (0x80000000u >> prefix)); prefix++)
		;
	printf("  address %u.x.x.x/%d, gateway %s, DNS servers %d, MTU %u\n", addr >> 24, prefix,
	       gw ? "given" : "none", !!dns[0] + !!dns[1], mtu);
	if (!addr)
		return -1;
	ip4(a, sizeof(a), addr);
	ip4(g, sizeof(g), gw);
	ip4(d0, sizeof(d0), dns[0]);
	ip4(d1, sizeof(d1), dns[1]);
	f = fopen("/tmp/wwan.env.new", "w");
	if (!f)
		return -1;
	fprintf(f, "ADDR=%s\nPREFIX=%d\nGW=%s\nDNS1=%s\nDNS2=%s\nMTU=%u\n", a, prefix, g, d0, d1, mtu ? mtu : 1500);
	fclose(f);
	return rename("/tmp/wwan.env.new", "/tmp/wwan.env");
}

static void data(int seconds, const char *apn)
{
	static const char *cs[] = { "?", "disconnected", "connected", "suspended", "authenticating" };
	uint8_t tlv[128], b[1024];
	const uint8_t *v;
	size_t al = apn ? strlen(apn) : 0;
	uint32_t handle;
	int n, l, k = 0, i;

	if (al > 100)
		return;
	format(1);
	printf("WDS: start network interface, IPv4, %s%s%s\n", al ? "APN \"" : "the default profile",
	       al ? apn : "", al ? "\"" : "");
	if (al) {
		tlv[k++] = 0x14;
		put16(tlv + k, al);
		k += 2;
		memcpy(tlv + k, apn, al);
		k += al;
	}
	tlv[k++] = 0x19;		/* IP family preference: IPv4 */
	put16(tlv + k, 1);
	k += 2;
	tlv[k++] = 4;
	tlv[k++] = 0x30;		/* technology preference: 3GPP (no CDMA on this phone) */
	put16(tlv + k, 1);
	k += 2;
	tlv[k++] = 1;
	/* Optional fields from the environment (WDS Bind Subscription, 0x00af, does not exist here: 0x0047):
	 * PROFILE  the 3GPP profile's index (0x31)
	 * XTECH    the extended technology preference (0x34): 32772 UMTS, 32773 EPC (LTE), 32769 CDMA
	 * CALLTYPE the call type (0x35): 0 laptop (a tethered call), 1 embedded (the phone's own); a modem set
	 *          up for Windows Phone, whose stack has its own tethering bridge, may refuse a laptop call */
	if (getenv("PROFILE") && *getenv("PROFILE")) {
		tlv[k++] = 0x31;
		put16(tlv + k, 1);
		k += 2;
		tlv[k++] = atoi(getenv("PROFILE"));
		printf("  profile %d\n", tlv[k - 1]);
	}
	if (getenv("XTECH") && *getenv("XTECH")) {
		tlv[k++] = 0x34;
		put16(tlv + k, 2);
		k += 2;
		put16(tlv + k, atoi(getenv("XTECH")));
		k += 2;
		printf("  extended technology %d\n", atoi(getenv("XTECH")));
	}
	/* embedded unless told otherwise: this modem refuses a laptop call (the field left out: 0x000e, call
	 * manager reason 1037) and takes an embedded one at once (10 Dec 2026, 13:45) */
	tlv[k++] = 0x35;
	put16(tlv + k, 1);
	k += 2;
	tlv[k++] = getenv("CALLTYPE") && *getenv("CALLTYPE") ? atoi(getenv("CALLTYPE")) : 1;
	printf("  call type %d (%s)\n", tlv[k - 1], tlv[k - 1] ? "embedded" : "laptop");
	wait_ms = 70000;		/* the network may take its time */
	n = ask(SVC_WDS, 0x0020, tlv, k, b, sizeof(b));
	wait_ms = 3000;
	if (n < 0)
		return;
	if (result("start network interface", b, n)) {
		if ((v = field(b, n, 0x10, &l)) && l >= 2)
			printf("  call end reason %u\n", get16(v));
		if ((v = field(b, n, 0x11, &l)) && l >= 4)
			printf("  verbose call end reason: type %u, reason %u\n", get16(v), get16(v + 2));
		return;
	}
	if (!(v = field(b, n, 0x01, &l)) || l < 4) {
		printf("  no packet data handle\n");
		return;
	}
	handle = get32(v);
	printf("  started\n");
	if (runtime())
		printf("  no usable runtime settings\n");
	for (i = 1; i <= seconds && !stopping; i++) {
		sleep(1);
		if (i % 10)
			continue;
		n = ask(SVC_WDS, 0x0022, NULL, 0, b, sizeof(b));
		if (n >= 0 && !result("packet service status", b, n) && (v = field(b, n, 0x01, &l)) && l >= 1)
			printf("-- %d s: data %s\n", i, v[0] < 5 ? cs[v[0]] : "?");
	}
	unlink("/tmp/wwan.env");
	tlv[0] = 0x01;
	put16(tlv + 1, 4);
	put32(tlv + 3, handle);
	n = ask(SVC_WDS, 0x0021, tlv, 7, b, sizeof(b));
	if (n >= 0 && !result("stop network interface", b, n))
		printf("WDS: stopped after %d s\n", i - 1);
}

/*
 * Safe read-only GNSS/Location service probe (#18): queries QMI_LOC service revision (0x0022)
 * and engine lock state (0x0039) only. Never requests or prints coordinates/position.
 */
static void loc_probe(void)
{
	uint8_t b[512];
	const uint8_t *v;
	int n, l;

	printf("LOC (GNSS service 0x10, read-only):\n");
	n = ask(SVC_LOC, 0x0022, NULL, 0, b, sizeof(b));
	if (n < 0) {
		printf("  no answer to QMI_LOC_GET_SERVICE_REVISION\n");
		return;
	}
	if (!result("loc get service revision", b, n)) {
		if ((v = field(b, n, 0x01, &l)) && l >= 4)
			printf("  revision: %u\n", get32(v));
		else
			printf("  revision response ok (len %d)\n", n);
	}
	n = ask(SVC_LOC, 0x0039, NULL, 0, b, sizeof(b));
	if (n >= 0 && !result("loc get engine lock", b, n)) {
		if ((v = field(b, n, 0x01, &l)) && l >= 4)
			printf("  engine lock: %u\n", get32(v));
		else
			printf("  engine lock response ok (len %d)\n", n);
	}
}

int main(int argc, char **argv)
{
	struct timeval tv = { .tv_sec = 2 };
	const char *dev = NULL, *what;
	int i = 1;

	if (argc > 2 && !strcmp(argv[1], "-d")) {
		dev = argv[2];
		i = 3;
	}
	what = argc > i ? argv[i] : "all";
	if (strcmp(what, "dms") && strcmp(what, "nas") && strcmp(what, "uim") && strcmp(what, "all") &&
	    strcmp(what, "loc") && strcmp(what, "online") && strcmp(what, "lowpower") && strcmp(what, "provision") &&
	    strcmp(what, "uimconfig") && strcmp(what, "subok") && strcmp(what, "attach") && strcmp(what, "profiles") &&
	    strcmp(what, "format") && strcmp(what, "sysinfo") && strcmp(what, "smscount") &&
	    ((strcmp(what, "smswait") && strcmp(what, "smsself")) || argc <= i + 1 || atoi(argv[i + 1]) <= 0) && (strcmp(what, "data") || argc <= i + 1 || atoi(argv[i + 1]) <= 0) &&
	    (strcmp(what, "answer") || argc <= i + 1 || atoi(argv[i + 1]) <= 0) &&
	    (strcmp(what, "dpm") || dev || argc <= i + 1)) {
		fprintf(stderr, "usage: qmi-peek [-d /dev/wwan0qmi0] dms|nas|uim|all|online|lowpower|provision|uimconfig|"
				"subok|attach|profiles|format|sysinfo|smscount|smswait <seconds>|smsself <seconds>|data <seconds> [apn]|"
				"answer <seconds>|dpm <port> [type] [interface]\n");
		return 2;
	}
	setvbuf(stdout, NULL, _IOLBF, 0);
	{
		struct sigaction sa;

		memset(&sa, 0, sizeof(sa));
		sa.sa_handler = on_signal;	/* no SA_RESTART: a wait for an answer ends too */
		sigaction(SIGTERM, &sa, NULL);
		sigaction(SIGINT, &sa, NULL);
	}
	if (dev) {
		qfd = open(dev, O_RDWR);
		if (qfd < 0) {
			perror(dev);
			return 1;
		}
	} else {
		sock = socket(AF_QIPCRTR, SOCK_DGRAM, 0);
		if (sock < 0) {
			perror("socket(AF_QIPCRTR) (is the qrtr module loaded?)");
			return 1;
		}
		setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
	}
	if (!strcmp(what, "online"))
		set_mode(0);
	if (!strcmp(what, "lowpower"))
		set_mode(1);
	if (!strcmp(what, "provision"))
		provision();
	if (!strcmp(what, "uimconfig"))
		uimconfig();
	if (!strcmp(what, "subok"))
		subok();
	if (!strcmp(what, "attach"))
		attach();
	if (!strcmp(what, "profiles"))
		profiles();
	if (!strcmp(what, "format"))
		format(0);
	if (!strcmp(what, "sysinfo"))
		sysinfo();
	if (!strcmp(what, "smscount"))
		smscount();
	if (!strcmp(what, "smswait"))
		smswait(atoi(argv[i + 1]), 0);
	if (!strcmp(what, "smsself"))
		smswait(atoi(argv[i + 1]), 1);
	if (!strcmp(what, "data"))
		data(atoi(argv[i + 1]), argc > i + 2 ? argv[i + 2] : NULL);
	if (!strcmp(what, "answer"))
		answer(atoi(argv[i + 1]));
	if (!strcmp(what, "dpm"))
		dpm(argv[i + 1], argc > i + 2 ? strtoul(argv[i + 2], NULL, 0) : 4,
		    argc > i + 3 ? strtoul(argv[i + 3], NULL, 0) : 1);
	if (!strcmp(what, "loc"))
		loc_probe();
	if (!strcmp(what, "dms") || !strcmp(what, "all"))
		dms();
	if (!strcmp(what, "nas") || !strcmp(what, "all"))
		nas();
	if (!strcmp(what, "uim") || !strcmp(what, "all"))
		uim();
	if (qfd >= 0) {
		qmux_release();
		close(qfd);
	} else {
		close(sock);
	}
	return 0;
}
