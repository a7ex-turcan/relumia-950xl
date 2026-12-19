// slimprobe: find the codec on the phone's SLIMbus from user space, with no kernel driver.
//
// From the Lumia 830's work (the owner's relumia repository, tools/sound/phone/slimprobe.c, its #27), where it
// found the WCD9306. For the 950 XL (#14): the codec is a WCD9330 (TomTom), at the vendor tree's enumeration
// addresses 00:01:30:01:17:02 (the codec) and 00:00:30:01:17:02 (its interface device), its reset on TLMM
// gpio68 (ACPI's AUDD and the vendor tree agree; gpio72 is its interrupt here). Those are the defaults now;
// the 830's addresses stay in the query list. The chip ID read is the same register; the fuse test is the
// WCD9306's and means nothing for a WCD9330. The ADSP comes up with tools/phone/adsp-up.sh, and the codec's
// supplies (S4 1.8 V, L11 1.2 V, S5 2.15 V) are on already at boot.
//
// The SLIMbus controller of this SoC belongs to the audio processor (ADSP): it is the bus's manager and
// its clock source, and Linux is a "satellite" that talks through one small register block (the NGD). The
// kernel's driver for that block is not built yet and needs changes for this phone; before any of it is
// written, this tool does by hand what such a driver does first, so that the unknowns are known:
//   - does the ADSP's SLIMbus QMI service take our requests (select the instance, power the bus)?
//   - which version is the controller, and with it where the NGD's registers are?
//   - does the manager greet us (the "master capability" message) and take our answer?
//   - which devices are on the bus: the codec's logical address, by its enumeration address?
//   - does the codec answer a register read (its chip ID)?
// Everything follows the vendor kernel's driver for this chip (drivers/slimbus/slim-msm-ngd.c of a 3.4
// kernel, GPL-2.0; fetched for reading by tools/sound/get-vendor-kernel-ref.sh): the same QMI messages, the
// same registers, the same messages, in "register access mode" (no BAM pipes), polled in place of the
// interrupt (the interrupt line has no handler in the kernel, so it stays masked at the GIC).
//
// It needs: the ADSP running (adsp-up.sh), qrtr over SMD, /dev/mem, and for the codec the two supplies it
// has in reset (L6, L4: SOUND=2 for tools/linux/build-tesla-bootimg.sh keeps them on) and its reset line.
//
//   slimprobe [options] <step> [<step> ...]        steps run in the order given, in one process
//     services   list every QMI service the name service knows (as qrtr-lookup does)
//     qmi        find the SLIMbus service (0x301), select instance 0 with the ADSP as master, ask for power
//     ver        read the controller's version register and the NGD's block (reads only)
//     reset      the codec's reset line (TLMM gpio68): low 20 ms, then high, held until the tool ends
//     up         enable the NGD, wait for the master's capability message, answer as a satellite
//     query      ask the manager for the logical address of each candidate enumeration address
//     id         read the codec's chip ID and version registers (needs "query" to have found it, or --la)
//     wake       the vendor driver's four writes that take the codec's digital part out of reset
//     fuse       WCD9306 or WCD9302, by the vendor driver's test: the chip's own oscillator on, the fuses
//                sensed, two bytes of them looked at, the oscillator off (after "wake"; writes to the codec)
//     regs       every register of the codec as it reads now, "R <register> <value>" a line (reads only;
//                --from and --to for a part). After "reset" alone the digital part (0x200 to 0x3bf) reads 0:
//                "wake" first for its values after reset. tools/sound/kernel/check-reset-values.py reads it
//     bam        the bus's BAM, read only: revision, pipes, execution environments (between "qmi" and "down")
//     dump       print the NGD's registers
//     down       NGD off, its interrupts off, QMI power "inactive"
//     wait:<ms>  sleep
//   options:
//     --base 0xfe12f000   the controller's registers
//     --layout auto|v1|v2 where the NGD is: v1 = base+0x800, v2 = base+0x1000; auto = by the version register
//     --gpio 68           the codec's reset line on the SoC's GPIO chip
//     --ea 00:01:e0:00:17:02   one more enumeration address to query (bytes as the device tree has them)
//     --la 0x..           the codec's logical address, when "query" is not run
//     --from 0x000 --to 0x3ff   the range for "regs"
//     --instance 0        the SLIMbus instance for the QMI request
//     --ro                map the registers read-only (for "ver" and "dump" alone)
//     --both              "ver" also reads the place the NGD would have in the other layout
//   Typical: slimprobe qmi ver                        (changes nothing but the ADSP's power vote)
//            slimprobe qmi ver reset up query id down
//            slimprobe qmi ver bam reset up query id wake fuse regs dump down
//
// Exit: 0 all steps did what they should, 1 a step failed, 2 usage, 3 a bus error on a register.
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include <linux/gpio.h>
#include <linux/qrtr.h>

#ifndef AF_QIPCRTR
#define AF_QIPCRTR 42
#endif

// The NGD's registers, relative to its block (slim-msm-ngd.c).
#define NGD_CFG          0x00
#define NGD_STATUS       0x04
#define NGD_RX_MSGQ_CFG  0x08
#define NGD_INT_EN       0x10
#define NGD_INT_STAT     0x14
#define NGD_INT_CLR      0x18
#define NGD_TX_MSG       0x30
#define NGD_RX_MSG       0x70
#define NGD_IE_STAT      0xf0
#define NGD_VE_STAT      0x100

#define NGD_INT_RECFG_DONE    (1u << 24)
#define NGD_INT_TX_NACKED_2   (1u << 25)
#define NGD_INT_MSG_BUF_CONTE (1u << 26)
#define NGD_INT_MSG_TX_INVAL  (1u << 27)
#define NGD_INT_IE_VE_CHG     (1u << 28)
#define NGD_INT_DEV_ERR       (1u << 29)
#define NGD_INT_RX_MSG_RCVD   (1u << 30)
#define NGD_INT_TX_MSG_SENT   (1u << 31)
#define NGD_INT_ERRORS (NGD_INT_TX_NACKED_2 | NGD_INT_MSG_BUF_CONTE | NGD_INT_MSG_TX_INVAL | NGD_INT_DEV_ERR)
// What the vendor driver enables in ngd_slim_power_up().
#define NGD_INT_MASK (NGD_INT_ERRORS | NGD_INT_IE_VE_CHG | NGD_INT_TX_MSG_SENT | NGD_INT_RX_MSG_RCVD)
#define NGD_STATUS_LADDR (1u << 1)

// Message types and codes (slimbus.h, slim-msm.h).
#define MT_CORE              0x0
#define MT_DEST_REFERRED_USER 0x2
#define MT_SRC_REFERRED_USER 0x6
#define MC_REQUEST_VALUE     0x60
#define MC_REPLY_VALUE       0x64
#define MC_CHANGE_VALUE      0x68
#define USR_MC_MASTER_CAPABILITY 0x00
#define USR_MC_REPORT_SATELLITE  0x01
#define USR_MC_ADDR_QUERY    0x0d
#define USR_MC_ADDR_REPLY    0x0e
#define USR_MC_GENERIC_ACK   0x25
#define LA_MGR               0xff
#define SAT_MAGIC_LSB 0xd9
#define SAT_MAGIC_MSB 0xc5
#define SAT_MSG_VER   0x01
#define SAT_MSG_PROT  0x01

// The SLIMbus QMI service (slim-msm.c).
#define SLIMBUS_QMI_SVC_ID 0x0301
#define QMI_SELECT_INSTANCE 0x0020
#define QMI_POWER           0x0021
#define SLIMBUS_MODE_MASTER 2     // the ADSP is the master, we are the satellite
#define SLIMBUS_PM_INACTIVE 1
#define SLIMBUS_PM_ACTIVE   2

// The codec's registers sit at value-element offset 0x800 (wcd9xxx-core.c).
#define WCD_REG_OFFSET 0x800
#define WCD_CHIP_ID_BYTE_0 0x04
#define WCD_CHIP_VERSION   0x08
#define WCD_CDC_CTL        0x80
#define WCD_LEAKAGE_CTL    0x88
#define WCD_QFUSE_CTL            0x048
#define WCD_QFUSE_STATUS         0x049
#define WCD_QFUSE_DATA_OUT0      0x04a
#define WCD_BIAS_CENTRAL_BG_CTL  0x101
#define WCD_BIAS_OSC_BG_CTL      0x105
#define WCD_CLK_BUFF_EN1         0x108
#define WCD_CLK_BUFF_EN2         0x109
#define WCD_RC_OSC_FREQ          0x1fa
#define WCD_RC_OSC_TEST          0x1fb
#define WCD_CDC_CLK_MCLK_CTL     0x311

static uint32_t opt_base = 0xfe12f000;
static int opt_layout = -1;          // -1 auto, 1 v1, 2 v2
static unsigned opt_gpio = 68;
static int opt_la = -1;
static uint32_t opt_instance = 0;
static int opt_ro = 0;
static uint32_t opt_bam = 0xfe104000;
static unsigned opt_from = 0x000, opt_to = 0x3ff;   // the "regs" step's range
static int quiet = 0;                // no line for each message sent and received
static int read_timeout_ms = 500;
static int opt_both = 0;

static volatile uint32_t *regs;     // the controller's block
static volatile uint32_t cur_off;    // the register being touched, for the bus-error message
static uint32_t ngd_off;             // the NGD's block inside it, 0 = not chosen yet
static int qsock = -1;
static struct sockaddr_qrtr slim_svc;
static int have_svc = 0;
static int gpio_fd = -1;
static uint8_t tid_next = 1;
static int codec_la = -1;

struct ea_entry { uint8_t ea[6]; const char *what; int codec_pgd; };
// Bytes as the device trees write them: instance, device index, product code (low, high), manufacturer
// (0x17, 0x02 = Qualcomm, 0x0217).
static struct ea_entry eas[24] = {
    { { 0x00, 0x01, 0x30, 0x01, 0x17, 0x02 }, "WCD9330 codec (the 950 XL vendor tree's address)", 1 },
    { { 0x00, 0x00, 0x30, 0x01, 0x17, 0x02 }, "WCD9330 interface device (the 950 XL vendor tree's address)", 0 },
    { { 0x00, 0x01, 0xe0, 0x00, 0x17, 0x02 }, "WCD9306 codec (the 830 vendor tree's address)", 0 },
    { { 0x00, 0x00, 0xe0, 0x00, 0x17, 0x02 }, "WCD9306 interface device (the vendor tree's address)", 0 },
    { { 0x00, 0x01, 0xd0, 0x00, 0x17, 0x02 }, "product code 0xd0 (ACPI's FNOC), device 1", 0 },
    { { 0x00, 0x00, 0xd0, 0x00, 0x17, 0x02 }, "product code 0xd0 (ACPI's FNOC), device 0", 0 },
    { { 0x00, 0x05, 0xd0, 0x00, 0x17, 0x02 }, "product code 0xd0, device 5 (the SoC's port device, if 0xd0 is the SoC)", 0 },
    { { 0x00, 0x05, 0x00, 0x00, 0x17, 0x02 }, "product code 0, device 5 (the vendor driver's default for the SoC's ports)", 0 },
    { { 0x00, 0x01, 0xa0, 0x00, 0x17, 0x02 }, "WCD9320's address (should not be there)", 0 },
};
static int n_eas = 7;

static double now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

static void msleep(unsigned ms) { usleep(ms * 1000); }

static void on_bus_error(int sig)
{
    char b[160];
    int n = snprintf(b, sizeof b, "\nslimprobe: signal %d at register offset 0x%x: the block is not clocked "
                     "(is the ADSP up, was \"qmi\" run?) or the address is wrong\n", sig, (unsigned)cur_off);
    if (n > 0) (void)!write(2, b, (size_t)n);
    _exit(3);
}

static uint32_t rd(uint32_t off)
{
    cur_off = off;
    return regs[off / 4];
}

static void wr(uint32_t off, uint32_t v)
{
    if (opt_ro) { printf("   (read-only run: write of 0x%08x to 0x%x left out)\n", v, off); return; }
    cur_off = off;
    regs[off / 4] = v;
}

static int map_regs(void)
{
    if (regs) return 0;
    int fd = open("/dev/mem", (opt_ro ? O_RDONLY : O_RDWR) | O_SYNC);
    if (fd < 0) { perror("/dev/mem"); return -1; }
    void *p = mmap(NULL, 0x3000, PROT_READ | (opt_ro ? 0 : PROT_WRITE), MAP_SHARED, fd, opt_base);
    close(fd);
    if (p == MAP_FAILED) { perror("mmap"); return -1; }
    regs = p;
    return 0;
}

// ---------------------------------------------------------------- QRTR and QMI

static int qrtr_open(void)
{
    if (qsock >= 0) return 0;
    qsock = socket(AF_QIPCRTR, SOCK_DGRAM, 0);
    if (qsock < 0) { perror("socket(AF_QIPCRTR) (is the module qrtr loaded?)"); return -1; }
    return 0;
}

// Ask the kernel's name service for a service (0 = all). Prints each; keeps the first of "service" in *out.
static int qrtr_lookup(uint32_t service, struct sockaddr_qrtr *out)
{
    struct sockaddr_qrtr me, ns, from;
    socklen_t l = sizeof me;
    struct qrtr_ctrl_pkt pkt;
    int found = 0;

    if (qrtr_open()) return -1;
    if (getsockname(qsock, (struct sockaddr *)&me, &l)) { perror("getsockname"); return -1; }
    memset(&pkt, 0, sizeof pkt);
    pkt.cmd = QRTR_TYPE_NEW_LOOKUP;
    pkt.server.service = service;
    ns.sq_family = AF_QIPCRTR;
    ns.sq_node = me.sq_node;
    ns.sq_port = QRTR_PORT_CTRL;
    if (sendto(qsock, &pkt, sizeof pkt, 0, (struct sockaddr *)&ns, sizeof ns) < 0) { perror("lookup"); return -1; }
    for (;;) {
        struct pollfd p = { qsock, POLLIN, 0 };
        if (poll(&p, 1, 2000) <= 0) { printf("   name service: no end of list after 2 s\n"); break; }
        l = sizeof from;
        ssize_t n = recvfrom(qsock, &pkt, sizeof pkt, 0, (struct sockaddr *)&from, &l);
        if (n < (ssize_t)sizeof pkt || from.sq_port != QRTR_PORT_CTRL) continue;
        if (pkt.cmd != QRTR_TYPE_NEW_SERVER) continue;
        if (!pkt.server.service && !pkt.server.instance && !pkt.server.node && !pkt.server.port) break;
        printf("   service %u (0x%x)  version %u  instance %u  at node %u port %u\n",
               pkt.server.service, pkt.server.service, pkt.server.instance & 0xff, pkt.server.instance >> 8,
               pkt.server.node, pkt.server.port);
        if (service && pkt.server.service == service && !found && out) {
            out->sq_family = AF_QIPCRTR;
            out->sq_node = pkt.server.node;
            out->sq_port = pkt.server.port;
        }
        found++;
    }
    // The lookup stays registered with the name service; withdraw it, so no later notice is taken for a reply.
    memset(&pkt, 0, sizeof pkt);
    pkt.cmd = QRTR_TYPE_DEL_LOOKUP;
    pkt.server.service = service;
    sendto(qsock, &pkt, sizeof pkt, 0, (struct sockaddr *)&ns, sizeof ns);
    return found;
}

static void put16(uint8_t *p, unsigned v) { p[0] = v & 0xff; p[1] = (v >> 8) & 0xff; }
static void put32(uint8_t *p, uint32_t v) { put16(p, v & 0xffff); put16(p + 2, v >> 16); }
static unsigned get16(const uint8_t *p) { return p[0] | (p[1] << 8); }

// One QMI request and its response. The response's result TLV (0x02: result, error) decides.
static int qmi_request(unsigned msg_id, const uint8_t *tlvs, unsigned tlv_len, const char *what)
{
    static unsigned txn = 1;
    uint8_t buf[64], in[256];
    struct sockaddr_qrtr from;
    socklen_t l;
    double t0 = now_ms();

    buf[0] = 0;                       // request
    put16(buf + 1, txn);
    put16(buf + 3, msg_id);
    put16(buf + 5, tlv_len);
    memcpy(buf + 7, tlvs, tlv_len);
    if (sendto(qsock, buf, 7 + tlv_len, 0, (struct sockaddr *)&slim_svc, sizeof slim_svc) < 0) {
        printf("   %s: send failed: %s\n", what, strerror(errno));
        return -1;
    }
    for (;;) {
        struct pollfd p = { qsock, POLLIN, 0 };
        int left = 2000 - (int)(now_ms() - t0);
        if (left <= 0 || poll(&p, 1, left) <= 0) { printf("   %s: no response in 2 s\n", what); txn++; return -1; }
        l = sizeof from;
        ssize_t n = recvfrom(qsock, in, sizeof in, 0, (struct sockaddr *)&from, &l);
        if (n < 7 || from.sq_node != slim_svc.sq_node || from.sq_port != slim_svc.sq_port) continue;
        if (in[0] != 2 || get16(in + 1) != txn || get16(in + 3) != msg_id) {
            printf("   %s: a message of type %u, transaction %u, id 0x%x, %d bytes (not our response)\n",
                   what, in[0], get16(in + 1), get16(in + 3), (int)n);
            continue;
        }
        txn++;
        int result = -1, error = -1;
        for (ssize_t i = 7; i + 3 <= n;) {
            unsigned t = in[i], len = get16(in + i + 1);
            if (t == 0x02 && len >= 4 && i + 3 + 4 <= n) { result = get16(in + i + 3); error = get16(in + i + 5); }
            i += 3 + len;
        }
        printf("   %s: result %d, error %d, after %.0f ms%s\n", what, result, error, now_ms() - t0,
               result == 0 ? "" : "  <-- refused");
        return result == 0 ? 0 : -1;
    }
}

static int qmi_power(int active)
{
    uint8_t t[7] = { 0x01, 4, 0 };
    put32(t + 3, active ? SLIMBUS_PM_ACTIVE : SLIMBUS_PM_INACTIVE);
    return qmi_request(QMI_POWER, t, 7, active ? "power request, active" : "power request, inactive");
}

static int step_qmi(void)
{
    printf("== qmi: the ADSP's SLIMbus service\n");
    memset(&slim_svc, 0, sizeof slim_svc);
    int n = qrtr_lookup(SLIMBUS_QMI_SVC_ID, &slim_svc);
    if (n <= 0 || !slim_svc.sq_family) { printf("   no service 0x%x: is the ADSP up and qrtr-smd loaded?\n", SLIMBUS_QMI_SVC_ID); return -1; }
    have_svc = 1;
    uint8_t t[14] = { 0x01, 4, 0 };
    put32(t + 3, opt_instance);
    t[7] = 0x10; t[8] = 4; t[9] = 0;
    put32(t + 10, SLIMBUS_MODE_MASTER);
    if (qmi_request(QMI_SELECT_INSTANCE, t, 14, "select instance, ADSP as master")) return -1;
    return qmi_power(1);
}

// ---------------------------------------------------------------- the controller

static void print_ngd(uint32_t off, const char *name)
{
    uint32_t st = rd(off + NGD_STATUS);
    printf("   %s at +0x%x: CFG %08x  STATUS %08x  RX_MSGQ_CFG %08x  INT_EN %08x  INT_STAT %08x\n", name, off,
           rd(off + NGD_CFG), st, rd(off + NGD_RX_MSGQ_CFG), rd(off + NGD_INT_EN), rd(off + NGD_INT_STAT));
    // The vendor driver takes the message queues' BAM pipes from here (bits 2 to 7: the receiving pipe, the
    // sending one is the next): the numbers a device tree gives the kernel's driver as "rx" and "tx".
    printf("      STATUS: %s, message queue pipes rx %u, tx %u\n",
           st & NGD_STATUS_LADDR ? "has a logical address" : "no logical address", (st & 0xfc) >> 2, ((st & 0xfc) >> 2) + 1);
}

static int step_ver(void)
{
    printf("== ver: the controller at 0x%08x\n", opt_base);
    if (map_regs()) return -1;
    uint32_t v = rd(0);
    printf("   register 0: %08x -> version %04x: the vendor driver takes the %s layout\n", v, v >> 16,
           (v >> 16) ? "v2 (NGD at +0x1000, where the kernel's driver expects it)" : "v1 (NGD at +0x800)");
    if (opt_layout == 1) ngd_off = 0x800;
    else if (opt_layout == 2) ngd_off = 0x1000;
    else ngd_off = (v >> 16) ? 0x1000 : 0x800;
    printf("   using the NGD at +0x%x%s\n", ngd_off, opt_layout > 0 ? " (forced)" : "");
    print_ngd(ngd_off, "NGD");
    // The other layout's place is read only on request: what lies there on this controller is not known.
    if (opt_both) print_ngd(ngd_off == 0x800 ? 0x1000 : 0x800, "the other layout's place");
    return 0;
}

static int need_ngd(void)
{
    if (ngd_off) return 0;
    return step_ver();
}

static int step_dump(void)
{
    if (need_ngd()) return -1;
    printf("== dump\n");
    print_ngd(ngd_off, "NGD");
    printf("   IE_STAT %08x  VE_STAT %08x\n", rd(ngd_off + NGD_IE_STAT), rd(ngd_off + NGD_VE_STAT));
    return 0;
}

static void hex(const uint8_t *b, unsigned n)
{
    for (unsigned i = 0; i < n; i++) printf("%s%02x", i ? " " : "", b[i]);
}

// Wait for a received message. Returns its length (bytes in buf), 0 for none in time.
static int rx_wait(uint8_t *buf, int timeout_ms)
{
    double t0 = now_ms();
    for (;;) {
        uint32_t st = rd(ngd_off + NGD_INT_STAT);
        if (st & NGD_INT_RX_MSG_RCVD) {
            uint32_t w[10] = { 0 };
            w[0] = rd(ngd_off + NGD_RX_MSG);
            unsigned len = w[0] & 0x1f;
            for (unsigned i = 1; i < ((len + 3) >> 2) && i < 10; i++) w[i] = rd(ngd_off + NGD_RX_MSG + 4 * i);
            wr(ngd_off + NGD_INT_CLR, NGD_INT_RX_MSG_RCVD);
            memcpy(buf, w, 40);
            if (!quiet) {
                printf("   rx %2u bytes after %4.0f ms: ", len, now_ms() - t0);
                hex(buf, len);
                printf("   (type %u, code 0x%02x)\n", (buf[0] >> 5) & 7, buf[1]);
            }
            return (int)len;
        }
        if (st & NGD_INT_IE_VE_CHG) wr(ngd_off + NGD_INT_CLR, NGD_INT_IE_VE_CHG);
        if (st & NGD_INT_RECFG_DONE) wr(ngd_off + NGD_INT_CLR, NGD_INT_RECFG_DONE);
        if (now_ms() - t0 > timeout_ms) return 0;
        usleep(500);
    }
}

// Send a message of len bytes through the registers and wait for "sent". 0 sent, -1 an error bit, -2 nothing.
static int tx(const uint8_t *msg, unsigned len, const char *what)
{
    uint32_t w[10];
    double t0 = now_ms();
    memset(w, 0, sizeof w);
    memcpy(w, msg, len);
    wr(ngd_off + NGD_INT_CLR, NGD_INT_TX_MSG_SENT | NGD_INT_ERRORS);
    for (unsigned i = 0; i < (len + 3) >> 2; i++) wr(ngd_off + NGD_TX_MSG + 4 * i, w[i]);
    for (;;) {
        uint32_t st = rd(ngd_off + NGD_INT_STAT);
        if (st & NGD_INT_ERRORS) {
            wr(ngd_off + NGD_INT_CLR, st & (NGD_INT_ERRORS | NGD_INT_TX_MSG_SENT));
            printf("   tx %s: error, INT_STAT %08x (%s%s%s%s), STATUS %08x\n", what, st,
                   st & NGD_INT_TX_NACKED_2 ? "nacked " : "", st & NGD_INT_MSG_BUF_CONTE ? "buffer-contention " : "",
                   st & NGD_INT_MSG_TX_INVAL ? "invalid-message " : "", st & NGD_INT_DEV_ERR ? "device-error" : "",
                   rd(ngd_off + NGD_STATUS));
            return -1;
        }
        if (st & NGD_INT_TX_MSG_SENT) {
            wr(ngd_off + NGD_INT_CLR, NGD_INT_TX_MSG_SENT);
            if (!quiet) {
                printf("   tx %s: ", what);
                hex(msg, len);
                printf("  sent after %.1f ms\n", now_ms() - t0);
            }
            return 0;
        }
        if (now_ms() - t0 > 1000) {
            printf("   tx %s: neither sent nor refused in 1 s, INT_STAT %08x, STATUS %08x\n", what, st, rd(ngd_off + NGD_STATUS));
            return -2;
        }
        usleep(200);
    }
}

// The first three bytes of every message: length and type, code, the logical address.
static void head(uint8_t *m, unsigned len, unsigned mt, unsigned mc, unsigned la)
{
    m[0] = (len & 0x1f) | (mt << 5);
    m[1] = mc & 0x7f;                 // bit 7 of this byte is the destination type: 0 = logical address
    m[2] = la;
}

static int step_up(void)
{
    uint8_t m[40], r[40];
    if (need_ngd()) return -1;
    printf("== up: the NGD joins the bus\n");
    uint32_t st = rd(ngd_off + NGD_STATUS);
    printf("   before: CFG %08x  STATUS %08x  INT_STAT %08x\n", rd(ngd_off + NGD_CFG), st, rd(ngd_off + NGD_INT_STAT));
    if (st & NGD_STATUS_LADDR) {
        // A second run in one boot: "down" switched the NGD off, the address stays. Found on the phone
        // (10 Dec 2026): with CFG left at 0 no query is answered.
        printf("   the NGD has a logical address already (STATUS bit 1): no capability exchange is due\n");
        wr(ngd_off + NGD_INT_CLR, 0xff000000);
        wr(ngd_off + NGD_INT_EN, NGD_INT_MASK);
        wr(ngd_off + NGD_CFG, 1);
        msleep(5);
        printf("   after: CFG %08x  STATUS %08x\n", rd(ngd_off + NGD_CFG), rd(ngd_off + NGD_STATUS));
        return 0;
    }
    wr(ngd_off + NGD_INT_CLR, 0xff000000);
    wr(ngd_off + NGD_INT_EN, NGD_INT_MASK);
    wr(ngd_off + NGD_CFG, 1);                    // enable, register access mode (no message queues)
    int got = 0;
    double t0 = now_ms();
    while (now_ms() - t0 < 2000) {
        int n = rx_wait(r, 2000 - (int)(now_ms() - t0));
        if (n <= 0) break;
        if (((r[0] >> 5) & 7) == MT_SRC_REFERRED_USER && r[1] == USR_MC_MASTER_CAPABILITY) { got = 1; break; }
    }
    if (!got) {
        printf("   no master capability message in 2 s. CFG %08x  STATUS %08x  INT_STAT %08x\n",
               rd(ngd_off + NGD_CFG), rd(ngd_off + NGD_STATUS), rd(ngd_off + NGD_INT_STAT));
        return -1;
    }
    printf("   the master's capability message is there\n");
    wr(ngd_off + NGD_CFG, 1);
    head(m, 7, MT_SRC_REFERRED_USER, USR_MC_REPORT_SATELLITE, LA_MGR);
    m[3] = SAT_MAGIC_LSB; m[4] = SAT_MAGIC_MSB; m[5] = SAT_MSG_VER; m[6] = SAT_MSG_PROT;
    int ret = -1;
    for (int i = 0; i <= 10 && ret; i++) {       // the vendor driver retries a refused answer ten times
        ret = tx(m, 7, "report satellite");
        if (ret == -2) break;
        if (ret) msleep(10);
    }
    printf("   after: CFG %08x  STATUS %08x  (%s)\n", rd(ngd_off + NGD_CFG), rd(ngd_off + NGD_STATUS),
           ret ? "the answer was NOT taken" : "capability exchange done");
    return ret ? -1 : 0;
}

// One address query. Returns the logical address, -1 for "no such device", -2 for no reply.
static int query_one(const uint8_t *ea)
{
    uint8_t m[40], r[40];
    uint8_t tid = tid_next++;
    head(m, 10, MT_DEST_REFERRED_USER, USR_MC_ADDR_QUERY, LA_MGR);
    m[3] = tid;
    memcpy(m + 4, ea, 6);
    if (tx(m, 10, "address query")) return -2;
    double t0 = now_ms();
    while (now_ms() - t0 < 500) {
        int n = rx_wait(r, 500 - (int)(now_ms() - t0));
        if (n <= 0) break;
        if (((r[0] >> 5) & 7) == MT_SRC_REFERRED_USER && r[1] == USR_MC_ADDR_REPLY && r[3] == tid) {
            static const uint8_t none[6];
            if (n < 11 || !memcmp(r + 4, none, 6)) return -1;
            return r[10];
        }
    }
    return -2;
}

static int step_query(void)
{
    if (need_ngd()) return -1;
    printf("== query: who is on the bus\n");
    int replies = 0;
    for (int i = 0; i < n_eas; i++) {
        int la = -2;
        // A device that has just left reset needs a moment to report present (the vendor core waits 100 ms).
        int tries = (i < 2) ? 25 : 1;
        for (int t = 0; t < tries; t++) {
            la = query_one(eas[i].ea);
            if (la != -1) break;
            msleep(20);
        }
        printf("-> ");
        hex(eas[i].ea, 6);
        if (la >= 0) printf("  logical address 0x%02x  %s\n", la, eas[i].what);
        else printf("  %s  %s\n", la == -1 ? "not on the bus" : "NO REPLY", eas[i].what);
        if (la != -2) replies++;
        if (la >= 0 && eas[i].codec_pgd && codec_la < 0) codec_la = la;
        // Two queries in a row without any reply: the path to the manager does not work, the rest would only wait.
        if (!replies && i >= 1) break;
    }
    return replies ? 0 : -1;
}

static unsigned element(unsigned reg) { return 0x8 | (((WCD_REG_OFFSET + reg) & 0xfff) << 4); }   // one byte

static int codec_read(unsigned reg, uint8_t *val)
{
    uint8_t m[40], r[40];
    uint8_t tid = tid_next++;
    unsigned ec = element(reg);
    head(m, 6, MT_CORE, MC_REQUEST_VALUE, (unsigned)codec_la);
    m[3] = tid; m[4] = ec & 0xff; m[5] = ec >> 8;
    if (tx(m, 6, "request value")) return -1;
    double t0 = now_ms();
    while (now_ms() - t0 < read_timeout_ms) {
        int n = rx_wait(r, read_timeout_ms - (int)(now_ms() - t0));
        if (n <= 0) break;
        if (r[1] == MC_REPLY_VALUE && r[3] == tid && n >= 5) { *val = r[4]; return 0; }
    }
    return -1;
}

static int codec_write(unsigned reg, uint8_t val)
{
    uint8_t m[40];
    unsigned ec = element(reg);
    head(m, 6, MT_CORE, MC_CHANGE_VALUE, (unsigned)codec_la);
    m[3] = ec & 0xff; m[4] = ec >> 8; m[5] = val;
    return tx(m, 6, "change value");
}

static int need_codec(void)
{
    if (need_ngd()) return -1;
    if (codec_la < 0) codec_la = opt_la;
    if (codec_la < 0) { printf("   the codec's logical address is not known: run \"query\" first or give --la\n"); return -1; }
    return 0;
}

static int step_id(void)
{
    printf("== id: the codec's chip ID (registers 0x04 to 0x08)\n");
    if (need_codec()) return -1;
    uint8_t v[5];
    for (unsigned i = 0; i < 5; i++) {
        if (codec_read(WCD_CHIP_ID_BYTE_0 + i, &v[i])) { printf("   no reply for register 0x%02x\n", WCD_CHIP_ID_BYTE_0 + i); return -1; }
    }
    printf("-> chip id bytes %02x %02x %02x %02x, version register %02x\n", v[0], v[1], v[2], v[3], v[4]);
    // The vendor core knows a WCD9306 by bytes 2 and 3 (0x0103) and takes the version from the low five bits.
    printf("   (a WCD9306 1.0 after reset, by the vendor kernel's tables: 00 00 03 01 and 20) -> %s\n",
           (v[2] == 0x03 && v[3] == 0x01) ? "it is one" : "NOT what the tables say");
    return 0;
}

// The bus's BAM (the DMA block its message queues go through), read only: what a device-tree node for the
// kernel's bam_dma driver has to say. Offsets as that driver has them for BAM 1.3 and 1.4. Give it between
// "qmi" and "down": the audio processor keeps the block's clock on only while the bus is asked for.
static volatile uint32_t *bam;

static uint32_t bam_rd(uint32_t off)
{
    cur_off = 0xb0000000u | off;         // for the bus-error message: "b" for the BAM
    return bam[off / 4];
}

static int step_bam(void)
{
    printf("== bam: the bus's BAM at 0x%08x (read only)\n", opt_bam);
    int fd = open("/dev/mem", O_RDONLY | O_SYNC);
    if (fd < 0) { perror("/dev/mem"); return -1; }
    void *m = mmap(NULL, 0x6000, PROT_READ, MAP_SHARED, fd, opt_bam);
    close(fd);
    if (m == MAP_FAILED) { perror("mmap"); return -1; }
    bam = m;
    uint32_t ctrl = bam_rd(0x0), rev = bam_rd(0x4), np = bam_rd(0x3c), cnfg = bam_rd(0x7c);
    printf("   CTRL %08x (%s)  REVISION %08x  NUM_PIPES %08x  CNFG_BITS %08x\n", ctrl,
           ctrl & 2 ? "enabled" : "not enabled", rev, np, cnfg);
    printf("-> revision 0x%02x, %u execution environments, %u pipes\n", rev & 0xff, (rev >> 8) & 0xf, np & 0xff);
    uint32_t srcs = bam_rd(0xc), msk = bam_rd(0x10), en = bam_rd(0x1c);
    printf("   IRQ_SRCS %08x  IRQ_SRCS_MSK %08x  IRQ_EN %08x\n", srcs, msk, en);
    for (unsigned ee = 0; ee < 4; ee++) {
        uint32_t a = bam_rd(0x800 + 0x80 * ee), b = bam_rd(0x804 + 0x80 * ee);
        printf("   execution environment %u: IRQ_SRCS %08x  mask %08x\n", ee, a, b);
    }
    for (unsigned pipe = 3; pipe <= 4; pipe++) {
        uint32_t o = 0x1000 + 0x1000 * pipe;
        uint32_t c = bam_rd(o), ie = bam_rd(o + 0x18), fs = bam_rd(o + 0x820), sw = bam_rd(o + 0x800), ev = bam_rd(o + 0x818);
        printf("   pipe %u: CTRL %08x  IRQ_EN %08x  FIFO_SIZES %08x  SW_OFSTS %08x  EVNT_REG %08x\n", pipe, c, ie, fs, sw, ev);
    }
    munmap(m, 0x6000);
    bam = NULL;
    return 0;
}

// Every register in a range, as it reads now: "R <register> <value>" a line, "N <register>" for one that
// gives no reply. Reads only.
static int step_regs(void)
{
    printf("== regs: the codec's registers 0x%03x to 0x%03x, as they read now\n", opt_from, opt_to);
    if (need_codec()) return -1;
    unsigned got = 0, none = 0, row = 0;
    quiet = 1;
    read_timeout_ms = 60;
    for (unsigned reg = opt_from; reg <= opt_to; reg++) {
        uint8_t v = 0;
        if (!codec_read(reg, &v)) { printf("R %03x %02x\n", reg, v); got++; row = 0; }
        else {
            printf("N %03x\n", reg); none++;
            // Sixteen in a row without a reply at the very start: the path does not work, stop.
            if (++row >= 16 && !got) break;
        }
    }
    quiet = 0;
    read_timeout_ms = 500;
    printf("-> %u registers read, %u without a reply\n", got, none);
    return got ? 0 : -1;
}

static int codec_update(unsigned reg, uint8_t mask, uint8_t val)
{
    uint8_t v;
    if (codec_read(reg, &v)) return -1;
    return codec_write(reg, (uint8_t)((v & ~mask) | (val & mask)));
}

// The vendor driver's test for the smaller sister chip (tapan_check_wcd9306, with tapan_enable_config_rco
// around it): the chip's own oscillator on, the fuses sensed, bytes 1 and 2 of their readout looked at (both
// 0: a WCD9306; else a WCD9302), the oscillator off again. The vendor does it after the bring-up writes
// ("wake"). The fuses' eight bytes are printed as they were before, too: on this phone they were there
// after a reset alone, with nothing sensed (10 Dec 2026).
static int step_fuse(void)
{
    printf("== fuse: WCD9306 or WCD9302, by the vendor driver's test\n");
    if (need_codec()) return -1;
    uint8_t before[8], after[8], ctl = 0, st = 0;
    int r = 0;
    quiet = 1;
    for (unsigned i = 0; i < 8; i++) r |= codec_read(WCD_QFUSE_DATA_OUT0 + i, &before[i]);
    r |= codec_read(WCD_QFUSE_CTL, &ctl);
    r |= codec_read(WCD_QFUSE_STATUS, &st);
    if (r) { quiet = 0; printf("   no reply\n"); return -1; }
    printf("   before: QFUSE_CTL %02x  QFUSE_STATUS %02x  data ", ctl, st);
    hex(before, 8);
    printf("\n");
    // The oscillator on.
    r |= codec_update(WCD_BIAS_CENTRAL_BG_CTL, 0x80, 0x80);
    r |= codec_update(WCD_BIAS_CENTRAL_BG_CTL, 0x04, 0x04);
    r |= codec_update(WCD_BIAS_CENTRAL_BG_CTL, 0x01, 0x01);
    msleep(1);
    r |= codec_update(WCD_BIAS_CENTRAL_BG_CTL, 0x80, 0x00);
    r |= codec_update(WCD_RC_OSC_FREQ, 0x10, 0x00);
    r |= codec_write(WCD_BIAS_OSC_BG_CTL, 0x17);
    usleep(5);
    r |= codec_update(WCD_RC_OSC_FREQ, 0x80, 0x80);
    r |= codec_update(WCD_RC_OSC_TEST, 0x80, 0x80);
    usleep(10);
    r |= codec_update(WCD_RC_OSC_TEST, 0x80, 0x00);
    usleep(20);
    r |= codec_update(WCD_CLK_BUFF_EN1, 0x08, 0x08);
    r |= codec_write(WCD_CLK_BUFF_EN2, 0x02);
    msleep(1);
    r |= codec_update(WCD_CLK_BUFF_EN1, 0x01, 0x01);
    msleep(2);
    r |= codec_update(WCD_CLK_BUFF_EN2, 0x02, 0x00);
    r |= codec_update(WCD_CLK_BUFF_EN2, 0x04, 0x04);
    r |= codec_update(WCD_CDC_CLK_MCLK_CTL, 0x01, 0x01);
    usleep(50);
    // The fuses sensed.
    r |= codec_update(WCD_QFUSE_CTL, 0x03, 0x03);
    double t0 = now_ms();
    st = 0;
    while (!r && now_ms() - t0 < 1000) {
        if (codec_read(WCD_QFUSE_STATUS, &st)) { r = -1; break; }
        if (st) break;
        msleep(5);
    }
    double took = now_ms() - t0;
    for (unsigned i = 0; i < 8 && !r; i++) r |= codec_read(WCD_QFUSE_DATA_OUT0 + i, &after[i]);
    // The oscillator off, whatever happened.
    codec_update(WCD_CLK_BUFF_EN2, 0x04, 0x00);
    usleep(50);
    codec_update(WCD_CLK_BUFF_EN2, 0x02, 0x02);
    codec_update(WCD_CLK_BUFF_EN1, 0x05, 0x00);
    usleep(50);
    codec_update(WCD_RC_OSC_FREQ, 0x80, 0x00);
    usleep(10);
    codec_write(WCD_BIAS_OSC_BG_CTL, 0x16);
    codec_update(WCD_BIAS_CENTRAL_BG_CTL, 0x03, 0x00);
    usleep(100);
    quiet = 0;
    if (r) { printf("   a message got no reply or was refused\n"); return -1; }
    printf("   sensed: QFUSE_STATUS %02x after %.0f ms  data ", st, took);
    hex(after, 8);
    printf("\n");
    printf("-> bytes 1 and 2 of the fuses: %02x %02x: by the vendor driver's test a %s\n", after[1], after[2],
           (after[1] || after[2]) ? "WCD9302" : "WCD9306");
    return 0;
}

static int step_wake(void)
{
    printf("== wake: the vendor driver's bring-up writes\n");
    if (need_codec()) return -1;
    if (codec_write(WCD_LEAKAGE_CTL, 0x4)) return -1;
    if (codec_write(WCD_CDC_CTL, 0)) return -1;
    msleep(5);
    if (codec_write(WCD_CDC_CTL, 3)) return -1;
    if (codec_write(WCD_LEAKAGE_CTL, 3)) return -1;
    return 0;
}

static int step_down(void)
{
    printf("== down\n");
    if (regs && ngd_off && !opt_ro) {
        wr(ngd_off + NGD_INT_EN, 0);
        wr(ngd_off + NGD_CFG, 0);
        printf("   NGD: CFG %08x  STATUS %08x\n", rd(ngd_off + NGD_CFG), rd(ngd_off + NGD_STATUS));
    }
    if (have_svc) qmi_power(0);
    return 0;
}

// ---------------------------------------------------------------- the codec's reset line

static int step_reset(void)
{
    printf("== reset: the codec's reset line, gpio%u\n", opt_gpio);
    DIR *d = opendir("/dev");
    struct dirent *e;
    int chip = -1;
    if (!d) { perror("/dev"); return -1; }
    while ((e = readdir(d))) {
        char path[300];
        struct gpiochip_info info;
        if (strncmp(e->d_name, "gpiochip", 8)) continue;
        snprintf(path, sizeof path, "/dev/%s", e->d_name);
        int fd = open(path, O_RDWR);
        if (fd < 0) continue;
        if (!ioctl(fd, GPIO_GET_CHIPINFO_IOCTL, &info)) {
            printf("   %s: %s, %u lines\n", e->d_name, info.label, info.lines);
            // The SoC's own GPIO block (TLMM) is the one at fd510000 with 117 lines.
            if (chip < 0 && strstr(info.label, "fd510000") && info.lines > opt_gpio) { chip = fd; continue; }
        }
        close(fd);
    }
    closedir(d);
    if (chip < 0) { printf("   no GPIO chip of the SoC found\n"); return -1; }
    struct gpio_v2_line_request req;
    memset(&req, 0, sizeof req);
    req.offsets[0] = opt_gpio;
    req.num_lines = 1;
    strcpy(req.consumer, "slimprobe-reset");
    req.config.flags = GPIO_V2_LINE_FLAG_OUTPUT;
    req.config.num_attrs = 1;
    req.config.attrs[0].attr.id = GPIO_V2_LINE_ATTR_ID_OUTPUT_VALUES;
    req.config.attrs[0].attr.values = 0;         // low first
    req.config.attrs[0].mask = 1;
    if (ioctl(chip, GPIO_V2_GET_LINE_IOCTL, &req)) { printf("   line %u: %s\n", opt_gpio, strerror(errno)); close(chip); return -1; }
    close(chip);
    gpio_fd = req.fd;
    msleep(20);
    struct gpio_v2_line_values v = { 1, 1 };
    if (ioctl(gpio_fd, GPIO_V2_LINE_SET_VALUES_IOCTL, &v)) { printf("   set high: %s\n", strerror(errno)); return -1; }
    msleep(20);
    printf("   low 20 ms, now high (held until this tool ends)\n");
    return 0;
}

// ---------------------------------------------------------------- main

static int parse_ea(const char *s, uint8_t *ea)
{
    unsigned b[6];
    if (sscanf(s, "%x:%x:%x:%x:%x:%x", &b[0], &b[1], &b[2], &b[3], &b[4], &b[5]) != 6) return -1;
    for (int i = 0; i < 6; i++) ea[i] = (uint8_t)b[i];
    return 0;
}

static int usage(void)
{
    fprintf(stderr, "usage: slimprobe [--base A] [--layout auto|v1|v2] [--gpio N] [--ea xx:xx:xx:xx:xx:xx] [--la N]\n"
                    "                 [--instance N] [--ro] [--both] services|qmi|ver|reset|up|query|id|wake|dump|down|wait:<ms> ...\n");
    return 2;
}

int main(int argc, char **argv)
{
    int i = 1, failed = 0;
    setvbuf(stdout, NULL, _IOLBF, 0);
    signal(SIGBUS, on_bus_error);
    signal(SIGSEGV, on_bus_error);
    for (; i < argc && !strncmp(argv[i], "--", 2); i++) {
        const char *o = argv[i];
        if (!strcmp(o, "--ro")) { opt_ro = 1; continue; }
        if (!strcmp(o, "--both")) { opt_both = 1; continue; }
        if (i + 1 >= argc) return usage();
        const char *a = argv[++i];
        if (!strcmp(o, "--base")) opt_base = (uint32_t)strtoul(a, NULL, 0);
        else if (!strcmp(o, "--layout")) opt_layout = !strcmp(a, "v1") ? 1 : !strcmp(a, "v2") ? 2 : -1;
        else if (!strcmp(o, "--gpio")) opt_gpio = (unsigned)strtoul(a, NULL, 0);
        else if (!strcmp(o, "--la")) opt_la = (int)strtoul(a, NULL, 0);
        else if (!strcmp(o, "--from")) opt_from = (unsigned)strtoul(a, NULL, 0);
        else if (!strcmp(o, "--to")) opt_to = (unsigned)strtoul(a, NULL, 0);
        else if (!strcmp(o, "--instance")) opt_instance = (uint32_t)strtoul(a, NULL, 0);
        else if (!strcmp(o, "--ea")) {
            if (n_eas >= 24 || parse_ea(a, eas[n_eas].ea)) return usage();
            eas[n_eas].what = "(given with --ea)";
            eas[n_eas++].codec_pgd = 0;
        } else return usage();
    }
    if (i >= argc) return usage();
    for (; i < argc; i++) {
        const char *s = argv[i];
        int r;
        if (!strcmp(s, "services")) { printf("== services\n"); r = qrtr_lookup(0, NULL) < 0 ? -1 : 0; }
        else if (!strcmp(s, "qmi")) r = step_qmi();
        else if (!strcmp(s, "ver")) r = step_ver();
        else if (!strcmp(s, "reset")) r = step_reset();
        else if (!strcmp(s, "up")) r = step_up();
        else if (!strcmp(s, "query")) r = step_query();
        else if (!strcmp(s, "id")) r = step_id();
        else if (!strcmp(s, "wake")) r = step_wake();
        else if (!strcmp(s, "regs")) r = step_regs();
        else if (!strcmp(s, "fuse")) r = step_fuse();
        else if (!strcmp(s, "bam")) r = step_bam();
        else if (!strcmp(s, "dump")) r = step_dump();
        else if (!strcmp(s, "down")) r = step_down();
        else if (!strncmp(s, "wait:", 5)) { msleep((unsigned)atoi(s + 5)); r = 0; }
        else return usage();
        if (r) {
            failed = 1;
            printf("== step \"%s\" failed", s);
            // After a failure only "down" and "dump" still make sense.
            int j = i + 1;
            while (j < argc && strcmp(argv[j], "down") && strcmp(argv[j], "dump")) j++;
            printf(j > i + 1 ? ": leaving out the steps up to the next \"down\" or \"dump\"\n" : "\n");
            i = j - 1;
        }
    }
    return failed;
}
