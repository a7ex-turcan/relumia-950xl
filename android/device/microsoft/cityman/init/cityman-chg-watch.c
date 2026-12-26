/*
 * SPDX-FileCopyrightText: relumia-950xl contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * Native zero-fork battery charger USB ICL (#51) and JEITA FCC/VFLOAT recovery
 * (#34, #47) daemon for Microsoft Lumia 950 XL (cityman, PMI8994).
 *
 * Replaces cityman-chg-watch.sh: identical safety gates, Microsoft UEFI
 * ChargerApp JEITA bands, and drift recovery with zero per-poll fork+exec
 * overhead (~500x less standby CPU).
 */

#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#ifdef __ANDROID__
#include <sys/system_properties.h>
#endif

static const char *kBattDir = "/sys/class/power_supply/battery";
static const char *kUsbDir = "/sys/class/power_supply/usb";
static const char *kMaPath = "/sys/module/chg_icl/parameters/ma";
static const char *kJeitaPath = "/sys/module/chg_icl/parameters/jeita";
static const char *kRegsPath = "/sys/module/chg_icl/parameters/regs";

static volatile sig_atomic_t g_term = 0;
static int g_lim = 0;
static char g_jband[16] = "";
static char g_state[128] = "";

static void on_term(int sig) {
    (void)sig;
    g_term = 1;
}

static void sleep_sec(int sec) {
    struct timespec ts = { .tv_sec = sec, .tv_nsec = 0 };
    nanosleep(&ts, NULL);
}

static void prop_get(const char *key, char *val, size_t len) {
    val[0] = '\0';
#ifdef __ANDROID__
    char buf[PROP_VALUE_MAX];
    if (__system_property_get(key, buf) > 0) {
        snprintf(val, len, "%s", buf);
    }
#else
    const char *v = getenv(key);
    if (v) snprintf(val, len, "%s", v);
#endif
}

static void prop_set(const char *key, const char *val) {
#ifdef __ANDROID__
    __system_property_set(key, val);
#else
    (void)key;
    (void)val;
#endif
}

static bool read_file_str(const char *path, char *buf, size_t len) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    ssize_t n = read(fd, buf, len - 1);
    close(fd);
    if (n < 0) return false;
    buf[n] = '\0';
    while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) {
        buf[--n] = '\0';
    }
    return true;
}

static bool read_file_long(const char *path, long *out) {
    char buf[64];
    if (!read_file_str(path, buf, sizeof(buf)) || buf[0] == '\0') return false;
    char *end = NULL;
    long v = strtol(buf, &end, 10);
    if (end == buf) return false;
    *out = v;
    return true;
}

static bool write_file_str(const char *path, const char *s) {
    int fd = open(path, O_WRONLY | O_CLOEXEC);
    if (fd < 0) return false;
    size_t len = strlen(s);
    ssize_t n = write(fd, s, len);
    close(fd);
    return n == (ssize_t)len;
}

static void klog(const char *fmt, ...) {
    char msg[512];
    int pos = snprintf(msg, sizeof(msg), "cityman-chg: ");
    va_list ap;
    va_start(ap, fmt);
    if (pos > 0 && (size_t)pos < sizeof(msg)) {
        vsnprintf(msg + pos, sizeof(msg) - (size_t)pos, fmt, ap);
    }
    va_end(ap);
    size_t n = strlen(msg);
    if (n + 1 < sizeof(msg)) {
        msg[n++] = '\n';
        msg[n] = '\0';
    }
    int fd = open("/dev/kmsg", O_WRONLY | O_CLOEXEC);
    if (fd >= 0) {
        ssize_t wr = write(fd, msg, n);
        (void)wr;
        close(fd);
    }
}

static void set_state(const char *fmt, ...) {
    char buf[128];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (strcmp(g_state, buf) != 0) {
        snprintf(g_state, sizeof(g_state), "%s", buf);
        prop_set("debug.cityman.chg_state", g_state);
    }
}

static void idle_forever(void) {
    for (;;) {
        if (g_term) _exit(0);
        sleep_sec(3600);
    }
}

static bool set_lim(int ma, const char *why) {
    if (g_lim == ma) return true;
    char val[16], regs[256];
    snprintf(val, sizeof(val), "%d\n", ma);
    if (write_file_str(kMaPath, val)) {
        g_lim = ma;
        if (!read_file_str(kRegsPath, regs, sizeof(regs))) regs[0] = '\0';
        klog("limit %d mA (%s): %s", ma, why, regs);
        return true;
    }
    if (!read_file_str(kRegsPath, regs, sizeof(regs))) regs[0] = '\0';
    klog("the write of %d mA failed: %s", ma, regs);
    return false;
}

static bool set_jeita(const char *band, const char *why) {
    if (strcmp(g_jband, band) == 0) return true;
    char val[24], regs[256];
    snprintf(val, sizeof(val), "%s\n", band);
    if (write_file_str(kJeitaPath, val)) {
        snprintf(g_jband, sizeof(g_jband), "%s", band);
        if (!read_file_str(kRegsPath, regs, sizeof(regs))) regs[0] = '\0';
        klog("jeita %s (%s): %s", band, why, regs);
        return true;
    }
    if (!read_file_str(kRegsPath, regs, sizeof(regs))) regs[0] = '\0';
    klog("the write of jeita %s failed: %s", band, regs);
    return false;
}

static void give_up(const char *fmt, ...) {
    char reason[128];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(reason, sizeof(reason), fmt, ap);
    va_end(ap);
    g_lim = 0;
    set_lim(500, "stop");
    klog("STOP: %s", reason);
    set_state("stopped: %s", reason);
    idle_forever();
}

static bool load_chg_icl_module(void) {
    struct stat st;
    if (stat("/sys/module/chg_icl", &st) == 0) return true;
    int fd = open("/vendor/lib/modules/chg_icl.ko", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    long rc = syscall(__NR_finit_module, fd, "", 0);
    int err = errno;
    close(fd);
    return rc == 0 || err == EEXIST;
}

static bool parse_hex_field(const char *regs, const char *key, unsigned int *out) {
    const char *p = strstr(regs, key);
    if (!p) return false;
    p += strlen(key);
    while (*p == ' ') p++;
    char *end = NULL;
    unsigned long v = strtoul(p, &end, 16);
    if (end == p) return false;
    *out = (unsigned int)v;
    return true;
}

static void extract_bracketed(const char *in, char *out, size_t len) {
    const char *l = strchr(in, '[');
    const char *r = l ? strchr(l + 1, ']') : NULL;
    if (l && r && r > l + 1) {
        size_t n = (size_t)(r - l - 1);
        if (n >= len) n = len - 1;
        memcpy(out, l + 1, n);
        out[n] = '\0';
    } else {
        snprintf(out, len, "%s", in);
    }
}

int main(void) {
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_term;
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);

    struct stat st;
    if (stat("/metadata/cityman/chg-off", &st) == 0) {
        klog("off (/metadata/cityman/chg-off): the firmware's limits stay");
        set_state("off");
        idle_forever();
    }

    char prev_state[128];
    prop_get("debug.cityman.chg_state", prev_state, sizeof(prev_state));
    if (strncmp(prev_state, "stopped", 7) == 0) {
        klog("restarted after a stop: stays stopped");
        idle_forever();
    }

    char p_temp[96], p_volt[96], p_health[96], p_cap[96], p_cur[96], p_fcc[96], p_fv[96];
    char u_on[96], u_type[96], u_icl[96];
    snprintf(p_temp, sizeof(p_temp), "%s/temp", kBattDir);
    snprintf(p_volt, sizeof(p_volt), "%s/voltage_now", kBattDir);
    snprintf(p_health, sizeof(p_health), "%s/health", kBattDir);
    snprintf(p_cap, sizeof(p_cap), "%s/capacity", kBattDir);
    snprintf(p_cur, sizeof(p_cur), "%s/current_now", kBattDir);
    snprintf(p_fcc, sizeof(p_fcc), "%s/constant_charge_current_max", kBattDir);
    snprintf(p_fv, sizeof(p_fv), "%s/constant_charge_voltage_max", kBattDir);
    snprintf(u_on, sizeof(u_on), "%s/online", kUsbDir);
    snprintf(u_type, sizeof(u_type), "%s/usb_type", kUsbDir);
    snprintf(u_icl, sizeof(u_icl), "%s/input_current_limit", kUsbDir);

    for (int i = 0; i < 60 && stat(p_temp, &st) != 0; i++) {
        if (g_term) return 0;
        sleep_sec(1);
    }

    if (!load_chg_icl_module()) {
        klog("insmod chg_icl failed");
        set_state("stopped: no chg_icl");
        idle_forever();
    }

    long fcc_max = 0, fv_max = 0;
    char regs[256];
    (void)read_file_long(p_fcc, &fcc_max);
    (void)read_file_long(p_fv, &fv_max);
    if (!read_file_str(kRegsPath, regs, sizeof(regs))) regs[0] = '\0';
    klog("governor up: battery limits %ld mA %ld mV; %s", fcc_max / 1000, fv_max / 1000, regs);

    bool hot = false;
    unsigned long n = 0;
    char chg_prop[32] = "";

    while (!g_term) {
        long t = 0, v = 0, on = 0;
        char health[64], utype_raw[128], type[32];

        bool ok = read_file_long(p_temp, &t) &&
                  read_file_long(p_volt, &v) &&
                  read_file_str(p_health, health, sizeof(health)) && health[0] != '\0' &&
                  read_file_long(u_on, &on);
        if (!ok) give_up("a reading failed");
        if (v > 4400000) give_up("battery %ld mV > 4400", v / 1000);

        if (!read_file_str(u_type, utype_raw, sizeof(utype_raw))) utype_raw[0] = '\0';
        extract_bracketed(utype_raw, type, sizeof(type));

        if (!read_file_str(kRegsPath, regs, sizeof(regs))) regs[0] = '\0';
        unsigned int fc = 0, fv = 0, il = 0;
        bool has_fc = parse_hex_field(regs, "FCC_CFG ", &fc);
        bool has_fv = parse_hex_field(regs, "FV_CFG ", &fv);
        bool has_il = parse_hex_field(regs, "IL_CFG ", &il);

        if (strcmp(health, "Good") == 0) {
            /* normal */
        } else if (strcmp(health, "Warm") == 0 || strcmp(health, "Cool") == 0) {
            if (!hot) klog("health %s, %ld dC: backing off", health, t);
            hot = true;
        } else if (strcmp(health, "Over voltage") == 0) {
            if (v <= 4350000 && has_fv && (fv & 63U) < 43U) {
                klog("depressed FV_CFG %02x caused false OV at %ld mV; recovering JEITA",
                     fv, v / 1000);
            } else {
                give_up("health %s (%ld mV, FV_CFG %02x)", health, v / 1000, fv);
            }
        } else {
            give_up("health %s", health);
        }

        if (t >= 450 || t < 100) {
            if (!hot) klog("battery %ld dC: backing off", t);
            hot = true;
        } else if (hot && t <= 430 && t >= 120 && strcmp(health, "Good") == 0) {
            hot = false;
            klog("normal temp again: %ld dC", t);
        }

        const char *jwant = "t3";
        char jwhy[48];
        unsigned int ef = 25, ev = 43;
        if (t >= 500 || t < 0) {
            jwant = "min"; ef = 0; ev = 35;
            snprintf(jwhy, sizeof(jwhy), "temp %ld dC", t);
        } else if (t >= 450 || strcmp(health, "Warm") == 0) {
            jwant = "t4"; ef = 10; ev = 37;
            snprintf(jwhy, sizeof(jwhy), "warm %ld dC", t);
        } else if (t < 100 || strcmp(health, "Cool") == 0) {
            jwant = "t2"; ef = 10; ev = 43;
            snprintf(jwhy, sizeof(jwhy), "cool %ld dC", t);
        } else if (hot) {
            jwant = "t4"; ef = 10; ev = 37;
            snprintf(jwhy, sizeof(jwhy), "cooling %ld dC", t);
        } else {
            jwant = "t3"; ef = 25; ev = 43;
            snprintf(jwhy, sizeof(jwhy), "normal %ld dC", t);
        }

        if (has_fc && has_fv && ((fc & 31U) != ef || (fv & 63U) != ev)) {
            g_jband[0] = '\0';
        }
        if (!set_jeita(jwant, jwhy)) give_up("jeita %s failed", jwant);

        if ((n % 3) == 0 || chg_prop[0] == '\0') {
            prop_get("debug.cityman.chg_ma", chg_prop, sizeof(chg_prop));
        }

        int want = 1200;
        char why[48];
        if (strcmp(chg_prop, "500") == 0 || strcmp(chg_prop, "900") == 0 ||
            strcmp(chg_prop, "1200") == 0) {
            want = atoi(chg_prop);
            snprintf(why, sizeof(why), "debug.cityman.chg_ma");
        } else if (strcmp(chg_prop, "0") == 0) {
            want = 500;
            snprintf(why, sizeof(why), "debug.cityman.chg_ma");
        } else {
            want = 1200;
            snprintf(why, sizeof(why), "target");
        }

        if (on != 1) {
            want = 500;
            snprintf(why, sizeof(why), "no USB");
        } else if (strcmp(type, "CDP") != 0 && strcmp(type, "DCP") != 0) {
            want = 500;
            snprintf(why, sizeof(why), "port %s", type);
        }
        if (hot) {
            want = 500;
            snprintf(why, sizeof(why), "hot");
        }

        unsigned int expected_code = 0;
        if (g_lim == 500) expected_code = 4;
        else if (g_lim == 900) expected_code = 9;
        else if (g_lim == 1200) expected_code = 13;
        if (expected_code != 0 && has_il && (il & 31U) != expected_code) {
            klog("IL_CFG is %02x, not code %u (%d mA): %s", il, expected_code, g_lim, regs);
            g_lim = 0;
        }
        if (!set_lim(want, why)) give_up("the write of %d mA failed", want);
        set_state("%d mA (%s), jeita %s", g_lim, why, g_jband);

        if ((n % 60) == 0) {
            long cap = 0, cur = 0, icl = 0;
            (void)read_file_long(p_cap, &cap);
            (void)read_file_long(p_cur, &cur);
            (void)read_file_long(u_icl, &icl);
            klog("%ld%% %ld mV %ld mA %ld dC %s, %s online=%ld, limit %d, in force %ld, jeita %s",
                 cap, v / 1000, cur / 1000, t, health, type, on, g_lim, icl / 1000, g_jband);
        }
        n++;

        int slp = (!hot && strcmp(health, "Good") == 0 && t < 430 && t >= 120 && v <= 4370000)
                          ? 10
                          : 5;
        sleep_sec(slp);
    }

    g_lim = 0;
    set_lim(500, "shutdown");
    return 0;
}
