// SPDX-FileCopyrightText: relumia-950xl contributors
// SPDX-License-Identifier: Apache-2.0
//
// cityman-btaddr (#12): gives the QCA6174's Bluetooth controller (hci0) a stable public address.
//
// The NVM file sets a placeholder BD address, so the kernel keeps hci0 "unconfigured" and leaves it
// out of the management interface's index list. Android's Bluetooth HAL waits for hci0 in that list
// and never opens it: Bluetooth hangs in BLE_TURNING_ON (Live 19 Dec 2026). This sets a public
// address through the management interface (MGMT Set Public Address), which the driver writes to
// the controller; the kernel then sets it up again and lists it, and the HAL opens it.
//
// The address is not this unit's factory one (that stays out of the repo and the logs). It is a
// hash of the eMMC's CID, so it is the same at every boot (pairings survive) and differs between
// phones; the first octet is locally administered. It is never printed.
//
// Started by init at post-fs; waits up to 60 s for hci0. Logs one line to the kernel log.

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#ifndef AF_BLUETOOTH
#define AF_BLUETOOTH 31
#endif
#define BTPROTO_HCI 1
#define HCI_CHANNEL_CONTROL 3
#define HCI_DEV_NONE 0xffff
#define MGMT_OP_SET_PUBLIC_ADDRESS 0x0039
#define MGMT_STATUS_INVALID_INDEX 0x11

struct sockaddr_hci {
    unsigned short hci_family;
    unsigned short hci_dev;
    unsigned short hci_channel;
};

static void klog(const char* msg) {
    int fd = open("/dev/kmsg", O_WRONLY | O_CLOEXEC);
    if (fd >= 0) {
        dprintf(fd, "cityman-btaddr: %s\n", msg);
        close(fd);
    }
}

static double now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

// The eMMC's CID (the card whose type is MMC, not an SD card), as text.
static int read_cid(char* cid, size_t len) {
    char path[96], type[16];
    for (int host = 0; host < 4; host++) {
        snprintf(path, sizeof(path), "/sys/bus/mmc/devices/mmc%d:0001/type", host);
        FILE* f = fopen(path, "r");
        if (!f) continue;
        int ok = fgets(type, sizeof(type), f) && !strncmp(type, "MMC", 3);
        fclose(f);
        if (!ok) continue;
        snprintf(path, sizeof(path), "/sys/bus/mmc/devices/mmc%d:0001/cid", host);
        f = fopen(path, "r");
        if (!f) continue;
        ok = fgets(cid, len, f) != NULL && strlen(cid) >= 16;
        fclose(f);
        if (ok) return 0;
    }
    return -1;
}

// 64-bit FNV-1a, salted, folded to the 6 address bytes (bdaddr_t is little-endian: byte 5 is the
// first octet).
static void derive(const char* cid, uint8_t addr[6]) {
    static const char salt[] = "relumia-950xl cityman bluetooth address v1:";
    uint64_t h = 0xcbf29ce484222325ULL;
    for (const char* p = salt; *p; p++) h = (h ^ (uint8_t)*p) * 0x100000001b3ULL;
    for (const char* p = cid; *p && *p != '\n'; p++) h = (h ^ (uint8_t)*p) * 0x100000001b3ULL;
    for (int i = 0; i < 6; i++) addr[i] = (uint8_t)(h >> (8 * i)) ^ (uint8_t)(h >> (8 * (i + 2)));
    addr[5] = (addr[5] | 0x02) & ~0x01;  // locally administered, not a group address
}

// Sends Set Public Address for hci0; returns the management status, or -1 with no reply.
static int set_public_address(int fd, const uint8_t addr[6]) {
    uint8_t cmd[12], ev[64];
    cmd[0] = MGMT_OP_SET_PUBLIC_ADDRESS & 0xff;
    cmd[1] = MGMT_OP_SET_PUBLIC_ADDRESS >> 8;
    cmd[2] = 0;  // hci0
    cmd[3] = 0;
    cmd[4] = 6;
    cmd[5] = 0;
    memcpy(cmd + 6, addr, 6);
    if (write(fd, cmd, sizeof(cmd)) != (ssize_t)sizeof(cmd)) return -1;
    double end = now() + 3;
    while (now() < end) {
        struct pollfd pfd = {fd, POLLIN, 0};
        if (poll(&pfd, 1, 200) <= 0) continue;
        ssize_t n = read(fd, ev, sizeof(ev));
        // Command Complete (1) or Command Status (2) for our opcode
        if (n >= 9 && (ev[0] == 1 || ev[0] == 2) && ev[1] == 0 &&
            (ev[6] | ev[7] << 8) == MGMT_OP_SET_PUBLIC_ADDRESS)
            return ev[8];
    }
    return -1;
}

int main(void) {
    char cid[64], msg[96];
    uint8_t addr[6];

    if (read_cid(cid, sizeof(cid))) {
        klog("no eMMC CID, no address set");
        return 1;
    }
    derive(cid, addr);
    memset(cid, 0, sizeof(cid));

    struct sockaddr_hci a = {AF_BLUETOOTH, HCI_DEV_NONE, HCI_CHANNEL_CONTROL};
    int fd = socket(AF_BLUETOOTH, SOCK_RAW | SOCK_CLOEXEC, BTPROTO_HCI);
    if (fd < 0 || bind(fd, (struct sockaddr*)&a, sizeof(a)) < 0) {
        snprintf(msg, sizeof(msg), "management socket: %s", strerror(errno));
        klog(msg);
        return 1;
    }

    // hci0 appears when hci_uart has set the controller up (~13 s into the boot)
    int status = -1;
    double end = now() + 60;
    while (now() < end) {
        status = set_public_address(fd, addr);
        if (status != MGMT_STATUS_INVALID_INDEX && status != -1) break;
        sleep(1);
    }
    close(fd);
    memset(addr, 0, sizeof(addr));
    if (status == 0)
        klog("hci0 has its public address (derived from the eMMC CID, not printed)");
    else {
        snprintf(msg, sizeof(msg), "set public address on hci0: status %d", status);
        klog(msg);
    }
    return status != 0;
}
