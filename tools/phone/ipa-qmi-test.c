// SPDX-License-Identifier: Apache-2.0
/*
 * Live QMI_IPA (0x31) + QMI_DPM (0x2F) handshake verifier over AF_QIPCRTR
 * for MSM8994 Lumia 950 XL (cityman, #18).
 *
 * Uses the exact SRAM table offsets and DPM hardware port IDs decoded from
 * W10M qcipa8994.sys (0x0040cc90, 0x00410618) and qcdsp28994.mbn.
 */
#define _DEFAULT_SOURCE
#include <arpa/inet.h>
#include <endian.h>
#include <errno.h>
#include <linux/qrtr.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define QMI_SVC_DPM		0x2F
#define QMI_SVC_IPA		0x31

#define QMI_DPM_OPEN_PORT	0x0020
#define QMI_DPM_CLOSE_PORT	0x0021

#define QMI_IPA_IND_REG		0x0020
#define QMI_IPA_INIT_MODEM	0x0021
#define QMI_IPA_MASTER_INIT_IND	0x0022

static void put16(uint8_t *p, uint16_t v)
{
	p[0] = v & 0xff;
	p[1] = v >> 8;
}

static void put32(uint8_t *p, uint32_t v)
{
	p[0] = v & 0xff;
	p[1] = (v >> 8) & 0xff;
	p[2] = (v >> 16) & 0xff;
	p[3] = (v >> 24) & 0xff;
}

static uint16_t get16(const uint8_t *p)
{
	return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static size_t add_tlv(uint8_t *buf, size_t off, uint8_t tag, const void *val, uint16_t len)
{
	buf[off++] = tag;
	put16(buf + off, len);
	off += 2;
	if (len && val)
		memcpy(buf + off, val, len);
	return off + len;
}

static int qrtr_lookup(int fd, uint32_t service, uint32_t *out_node, uint32_t *out_port,
		       uint32_t *out_inst)
{
	struct qrtr_ctrl_pkt pkt = { 0 };
	struct sockaddr_qrtr sq = { 0 };
	socklen_t sl = sizeof(sq);

	if (getsockname(fd, (struct sockaddr *)&sq, &sl) < 0)
		return -1;

	pkt.cmd = htole32(QRTR_TYPE_NEW_LOOKUP);
	pkt.server.service = htole32(service);
	pkt.server.instance = 0;
	sq.sq_port = QRTR_PORT_CTRL;

	if (sendto(fd, &pkt, sizeof(pkt), 0, (struct sockaddr *)&sq, sizeof(sq)) < 0)
		return -1;

	int found = -1;
	for (int i = 0; i < 32; i++) {
		struct pollfd pfd = { .fd = fd, .events = POLLIN };
		if (poll(&pfd, 1, 1500) <= 0)
			break;
		struct qrtr_ctrl_pkt r = { 0 };
		ssize_t n = recvfrom(fd, &r, sizeof(r), 0, NULL, NULL);
		if (n < (ssize_t)sizeof(r))
			continue;
		if (le32toh(r.cmd) != QRTR_TYPE_NEW_SERVER)
			continue;
		if (!r.server.service && !r.server.node && !r.server.port)
			break;
		if (found != 0 && le32toh(r.server.service) == service) {
			*out_node = le32toh(r.server.node);
			*out_port = le32toh(r.server.port);
			*out_inst = le32toh(r.server.instance);
			found = 0;
		}
	}
	return found;
}

static int qmi_call(int fd, uint32_t node, uint32_t port, uint16_t msg_id,
		    const uint8_t *tlvs, size_t tlv_len, uint16_t *out_res, uint16_t *out_err)
{
	static uint16_t txn = 1;
	uint8_t req[512];
	uint16_t t = txn++;

	req[0] = 0x00; /* QMI request */
	put16(req + 1, t);
	put16(req + 3, msg_id);
	put16(req + 5, (uint16_t)tlv_len);
	if (tlv_len)
		memcpy(req + 7, tlvs, tlv_len);

	struct sockaddr_qrtr dst = {
		.sq_family = AF_QIPCRTR,
		.sq_node = node,
		.sq_port = port,
	};
	if (sendto(fd, req, 7 + tlv_len, 0, (struct sockaddr *)&dst, sizeof(dst)) < 0) {
		perror("sendto");
		return -1;
	}

	for (int i = 0; i < 16; i++) {
		struct pollfd pfd = { .fd = fd, .events = POLLIN };
		if (poll(&pfd, 1, 2500) <= 0)
			return -2;
		uint8_t ans[1024];
		ssize_t n = recv(fd, ans, sizeof(ans), 0);
		if (n < 7 || ans[0] != 0x02)
			continue;
		if (get16(ans + 1) != t || get16(ans + 3) != msg_id)
			continue;
		size_t alen = get16(ans + 5);
		size_t off = 7;
		while (off + 3 <= 7 + alen && off + 3 <= (size_t)n) {
			uint8_t tag = ans[off];
			uint16_t l = get16(ans + off + 1);
			if (tag == 0x02 && l >= 4 && off + 3 + l <= (size_t)n) {
				*out_res = get16(ans + off + 3);
				*out_err = get16(ans + off + 5);
				return 0;
			}
			off += 3 + l;
		}
		return -3;
	}
	return -2;
}

int main(void)
{
	int fd = socket(AF_QIPCRTR, SOCK_DGRAM, 0);
	if (fd < 0) {
		perror("socket(AF_QIPCRTR)");
		return 1;
	}
	uint32_t ipa_node = 0, ipa_port = 0, ipa_inst = 0;
	uint32_t dpm_node = 0, dpm_port = 0, dpm_inst = 0;
	int ipa_found = 0, dpm_found = 0;

	if (qrtr_lookup(fd, QMI_SVC_IPA, &ipa_node, &ipa_port, &ipa_inst) == 0) {
		ipa_found = 1;
		printf("QMI_IPA (0x31) found: node=%u port=%u inst=0x%x\n",
		       ipa_node, ipa_port, ipa_inst);
	} else {
		printf("QMI_IPA (0x31) NOT found on QRTR\n");
	}

	if (qrtr_lookup(fd, QMI_SVC_DPM, &dpm_node, &dpm_port, &dpm_inst) == 0) {
		dpm_found = 1;
		printf("QMI_DPM (0x2F) found: node=%u port=%u inst=0x%x\n",
		       dpm_node, dpm_port, dpm_inst);
	} else {
		printf("QMI_DPM (0x2F) NOT found on QRTR\n");
	}

	if (ipa_found) {
		/* Exact qcipa8994.sys 0x0040cc90 QMI_IPA_INIT_MODEM_DRIVER (0x0021) */
		uint8_t tlvs[256];
		size_t off = 0;
		uint8_t u32b[4], p32[8], u8b;

		put32(u32b, 4); /* platform_type = 4 */
		off = add_tlv(tlvs, off, 0x10, u32b, 4);
		put32(p32, 0x0290); put32(p32 + 4, 0x013F); /* hdr_tbl_info */
		off = add_tlv(tlvs, off, 0x11, p32, 8);
		put32(p32, 0x0240); put32(p32 + 4, 0x0010); /* v4_route_tbl_info */
		off = add_tlv(tlvs, off, 0x12, p32, 8);
		put32(p32, 0x0268); put32(p32 + 4, 0x0000); /* v6_route_tbl_info */
		off = add_tlv(tlvs, off, 0x13, p32, 8);
		put32(u32b, 0x0180); /* v4_filter_tbl_start_addr */
		off = add_tlv(tlvs, off, 0x14, u32b, 4);
		put32(u32b, 0x01E0); /* v6_filter_tbl_start_addr */
		off = add_tlv(tlvs, off, 0x15, u32b, 4);
		put32(p32, 0x04EC); put32(p32 + 4, 0x0CCC); /* modem_mem_info */
		off = add_tlv(tlvs, off, 0x16, p32, 8);
		put32(u32b, 2); /* ctrl_comm_dest_end_pt = 2 */
		off = add_tlv(tlvs, off, 0x17, u32b, 4);
		u8b = 0; /* is_ssr_bootup = 0 */
		off = add_tlv(tlvs, off, 0x18, &u8b, 1);

		uint16_t res = 0xffff, err = 0xffff;
		int rc = qmi_call(fd, ipa_node, ipa_port, QMI_IPA_INIT_MODEM,
				  tlvs, off, &res, &err);
		printf("QMI_IPA INIT_MODEM_DRIVER (0x0021): rc=%d res=%u err=0x%04x\n",
		       rc, res, err);
	}

	if (dpm_found) {
		/* Exact qcipa8994.sys 0x00410618 QMI_DPM_OPEN_PORT (0x0020): ep=4, if=0, rx=4, tx=5 */
		uint8_t tlvs[64];
		uint8_t port_list[17];
		port_list[0] = 1; /* count = 1 */
		put32(port_list + 1, 4); /* DATA_EP_TYPE_EMBEDDED */
		put32(port_list + 5, 0); /* iface_id = 0 */
		put32(port_list + 9, 4); /* rx_ep_num = pipe 4 (AP->IPA UL) */
		put32(port_list + 13, 5); /* tx_ep_num = pipe 5 (IPA->AP DL) */
		size_t off = add_tlv(tlvs, 0, 0x11, port_list, sizeof(port_list));

		uint16_t res = 0xffff, err = 0xffff;
		int rc = qmi_call(fd, dpm_node, dpm_port, QMI_DPM_OPEN_PORT,
				  tlvs, off, &res, &err);
		printf("QMI_DPM OPEN_PORT (0x0020, ep=4 if=0 rx=4 tx=5): rc=%d res=%u err=0x%04x\n",
		       rc, res, err);
	}

	close(fd);
	return 0;
}
