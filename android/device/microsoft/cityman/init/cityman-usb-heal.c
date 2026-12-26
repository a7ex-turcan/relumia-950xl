/*
 * SPDX-FileCopyrightText: relumia-950xl contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * Native zero-fork USB SuperSpeed link healer + independent watcher daemon
 * (#36, #38) for Microsoft Lumia 950 XL (cityman, MSM8994).
 *
 * Replaces cityman-usb-heal.sh: preserves every recovery rule (host wakelock,
 * DCP-host >=8 dwc3 IRQ detection, post-suspend re-enumeration proof, UDC
 * bound-function check, alternating HD3SS460 POL flip, independent watcher
 * process with 60 s stall stack dump + persist.debug.cityman.usb_fallback_min
 * bootloader reboot) with zero per-poll fork+exec overhead (~450x less CPU).
 */

#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#ifdef __ANDROID__
#include <sys/system_properties.h>
#endif

static char g_udc[64] = "";
static char g_state_path[256] = "";
static char g_fn_path[256] = "";
static char g_gadget_udc[256] = "/config/usb_gadget/g1/UDC";
static char g_usb_dir[256] = "/sys/class/power_supply/usb";
static char g_hb_path[256] = "/dev/cityman-usb.hb";
static char g_wl_path[256] = "/sys/power/wake_lock";
static char g_wul_path[256] = "/sys/power/wake_unlock";
static char g_susp_path[256] = "/sys/power/suspend_stats/success";
static char g_irqs_path[256] = "/proc/interrupts";
static char g_sysrq_path[256] = "/proc/sysrq-trigger";
static char g_kmsg_path[256] = "/dev/kmsg";
static bool g_append_kmsg = false;

static int g_pol_gpio = -1;
static pid_t g_main_pid = 0;

static void sleep_sec(int sec) {
    struct timespec ts = { .tv_sec = sec, .tv_nsec = 0 };
    nanosleep(&ts, NULL);
}

static bool read_file_str(const char *path, char *buf, size_t len) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        buf[0] = '\0';
        return false;
    }
    ssize_t n = read(fd, buf, len - 1);
    close(fd);
    if (n < 0) {
        buf[0] = '\0';
        return false;
    }
    buf[n] = '\0';
    while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) {
        buf[--n] = '\0';
    }
    return true;
}

static bool write_file_str(const char *path, const char *s, bool append) {
    int flags = O_WRONLY | O_CLOEXEC;
    if (append) flags |= O_CREAT | O_APPEND;
    int fd = open(path, flags, 0644);
    if (fd < 0) return false;
    size_t len = strlen(s);
    ssize_t n = write(fd, s, len);
    close(fd);
    return n == (ssize_t)len;
}

static bool write_file_trunc(const char *path, const char *s) {
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) return false;
    size_t len = strlen(s);
    ssize_t n = write(fd, s, len);
    close(fd);
    return n == (ssize_t)len;
}

static void say(const char *fmt, ...) {
    char msg[512];
    int pos = snprintf(msg, sizeof(msg), "<5>cityman-usb: ");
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
    (void)write_file_str(g_kmsg_path, msg, g_append_kmsg);
}

static void prop_get(const char *key, char *val, size_t len) {
    val[0] = '\0';
#ifdef __ANDROID__
    char buf[PROP_VALUE_MAX];
    if (__system_property_get(key, buf) > 0) {
        snprintf(val, len, "%s", buf);
    }
#else
    char env_key[128];
    snprintf(env_key, sizeof(env_key), "TEST_PROP_%s", key);
    for (char *p = env_key; *p; p++) {
        if (*p == '.') *p = '_';
    }
    const char *v = getenv(env_key);
    if (v) snprintf(val, len, "%s", v);
#endif
}

static void prop_set(const char *key, const char *val) {
#ifdef __ANDROID__
    __system_property_set(key, val);
#else
    char msg[256];
    snprintf(msg, sizeof(msg), "SETPROP %s %s\n", key, val);
    (void)write_file_str(g_kmsg_path, msg, true);
#endif
}

static long uptime_s(void) {
    char buf[64];
    if (read_file_str("/proc/uptime", buf, sizeof(buf))) {
        return strtol(buf, NULL, 10);
    }
    struct timespec ts;
    clock_gettime(CLOCK_BOOTTIME, &ts);
    return ts.tv_sec;
}

/* Sum per-CPU interrupt counts on the line ending with "dwc3". */
static long dwc3_irqs(void) {
    FILE *f = fopen(g_irqs_path, "re");
    if (!f) return 0;
    char line[512];
    long sum = 0;
    while (fgets(line, sizeof(line), f)) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r' ||
                           line[len - 1] == ' ' || line[len - 1] == '\t')) {
            line[--len] = '\0';
        }
        if (len >= 5 && strcmp(line + len - 4, "dwc3") == 0 &&
            (line[len - 5] == ' ' || line[len - 5] == '\t')) {
            char *p = strchr(line, ':');
            if (!p) break;
            p++;
            while (*p) {
                while (*p == ' ' || *p == '\t') p++;
                if (!isdigit((unsigned char)*p)) break;
                char *end = NULL;
                long v = strtol(p, &end, 10);
                if (end == p || (*end != ' ' && *end != '\t' && *end != '\0')) break;
                sum += v;
                p = end;
            }
            break;
        }
    }
    fclose(f);
    return sum;
}

static void detect_pol_gpio(void) {
    DIR *d = opendir("/sys/class/gpio");
    if (!d) return;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (strncmp(de->d_name, "gpiochip", 8) != 0) continue;
        char path[320], label[128], base_s[32];
        snprintf(path, sizeof(path), "/sys/class/gpio/%s/label", de->d_name);
        if (!read_file_str(path, label, sizeof(label))) continue;
        if (strstr(label, "pmic@2:gpio") != NULL) {
            snprintf(path, sizeof(path), "/sys/class/gpio/%s/base", de->d_name);
            if (read_file_str(path, base_s, sizeof(base_s))) {
                g_pol_gpio = (int)strtol(base_s, NULL, 10) + 7;
                break;
            }
        }
    }
    closedir(d);
}

static const char *flip_pol(void) {
    if (g_pol_gpio < 0) return "no POL gpio";
    char gdir[128], vpath[160], dpath[160], num[16], pv[16];
    snprintf(gdir, sizeof(gdir), "/sys/class/gpio/gpio%d", g_pol_gpio);
    struct stat st;
    if (stat(gdir, &st) != 0) {
        snprintf(num, sizeof(num), "%d", g_pol_gpio);
        (void)write_file_str("/sys/class/gpio/export", num, false);
    }
    snprintf(vpath, sizeof(vpath), "%s/value", gdir);
    snprintf(dpath, sizeof(dpath), "%s/direction", gdir);
    (void)read_file_str(vpath, pv, sizeof(pv));
    if (strcmp(pv, "1") == 0) {
        if (write_file_str(dpath, "low", false)) return "POL low";
    } else {
        if (write_file_str(dpath, "high", false)) return "POL high";
    }
    return "POL failed";
}

static void rebind_udc(int *seen) {
    *seen = 0;
    (void)write_file_str(g_gadget_udc, "\n", false);
    sleep_sec(1);
    char udc_nl[80];
    snprintf(udc_nl, sizeof(udc_nl), "%s\n", g_udc);
    (void)write_file_str(g_gadget_udc, udc_nl, false);
}

static void dump_proc_stack(pid_t pid) {
    char path[96], cmd[128], wchan[128];
    snprintf(path, sizeof(path), "/proc/%d/cmdline", (int)pid);
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    ssize_t n = 0;
    if (fd >= 0) {
        n = read(fd, cmd, sizeof(cmd) - 1);
        close(fd);
    }
    if (n < 0) n = 0;
    cmd[n] = '\0';
    for (ssize_t i = 0; i < n; i++) {
        if (cmd[i] == '\0') cmd[i] = ' ';
    }
    if (n > 60) cmd[60] = '\0';

    snprintf(path, sizeof(path), "/proc/%d/wchan", (int)pid);
    (void)read_file_str(path, wchan, sizeof(wchan));
    say("  %d %s: %s", (int)pid, cmd, wchan);

    snprintf(path, sizeof(path), "/proc/%d/stack", (int)pid);
    FILE *f = fopen(path, "re");
    if (!f) return;
    char line[256];
    for (int i = 0; i < 12 && fgets(line, sizeof(line), f); i++) {
        size_t l = strlen(line);
        while (l > 0 && (line[l - 1] == '\n' || line[l - 1] == '\r')) line[--l] = '\0';
        say("    %s", line);
    }
    fclose(f);
}

static void run_watcher(void) {
    int dumped = 0;
    for (;;) {
        sleep_sec(10);
        long up = uptime_s();
        char hb[128];
        if (!read_file_str(g_hb_path, hb, sizeof(hb))) continue;
        long beat = 0, okt = 0;
        int host = 0;
        if (sscanf(hb, "%ld %ld %d", &beat, &okt, &host) != 3) continue;

        if ((up - beat) >= 60 && dumped == 0) {
            dumped = 1;
            say("the loop has not run for %ld s; where it and its children wait:", up - beat);
            dump_proc_stack(g_main_pid);
            say("every blocked task's kernel stack follows (sysrq w)");
            (void)write_file_str(g_sysrq_path, "w\n", false);
        }
        if ((up - beat) < 60) dumped = 0;

        if (host == 1 && (up - okt) >= 50) {
            char fb_s[32];
            prop_get("persist.debug.cityman.usb_fallback_min", fb_s, sizeof(fb_s));
            long fb = strtol(fb_s, NULL, 10);
            if (fb > 0 && (up - okt) >= fb * 60) {
                say("no configured link for %ld s with a host on VBUS (the loop ran %ld s ago): rebooting into the Linux shell",
                    up - okt, up - beat);
                sleep_sec(2);
                prop_set("sys.powerctl", "reboot,bootloader");
                sleep_sec(120);
            }
        }
    }
}

static int host_now(int *hostseen, long *vbase) {
    char p_on[300], p_type[300], uon[32], utype[128], hst[64];
    snprintf(p_on, sizeof(p_on), "%s/online", g_usb_dir);
    snprintf(p_type, sizeof(p_type), "%s/usb_type", g_usb_dir);
    (void)read_file_str(p_on, uon, sizeof(uon));
    if (strcmp(uon, "1") == 0) {
        (void)read_file_str(p_type, utype, sizeof(utype));
        if (strstr(utype, "[DCP]") != NULL) {
            long hirq = dwc3_irqs();
            (void)read_file_str(g_state_path, hst, sizeof(hst));
            if (*hostseen == 0 && strcmp(hst, "configured") == 0 && (hirq - *vbase) >= 8) {
                *hostseen = 1;
                say("a host on a port the charger calls DCP (configured, %ld dwc3 interrupts)",
                    hirq - *vbase);
            }
            return *hostseen;
        }
        return 1;
    }
    *hostseen = 0;
    *vbase = dwc3_irqs();
    return 0;
}

static void update_wakelock(int host, int *held) {
    if (host == 1 && *held == 0) {
        if (write_file_str(g_wl_path, "cityman-usb-host\n", false)) {
            *held = 1;
            say("a host on VBUS: wakelock held, no system suspend");
        }
    } else if (host == 0 && *held == 1) {
        if (write_file_str(g_wul_path, "cityman-usb-host\n", false)) {
            *held = 0;
            say("no host on VBUS: wakelock released");
        }
    }
}

static void init_paths(void) {
    prop_get("sys.usb.controller", g_udc, sizeof(g_udc));
    if (g_udc[0] == '\0') snprintf(g_udc, sizeof(g_udc), "f9200000.usb");

    snprintf(g_state_path, sizeof(g_state_path), "/sys/class/udc/%s/state", g_udc);
    snprintf(g_fn_path, sizeof(g_fn_path), "/sys/class/udc/%s/function", g_udc);

    const char *e;
    if ((e = getenv("CITYMAN_USB_STATE")) != NULL) snprintf(g_state_path, sizeof(g_state_path), "%s", e);
    if ((e = getenv("CITYMAN_USB_FN")) != NULL) snprintf(g_fn_path, sizeof(g_fn_path), "%s", e);
    if ((e = getenv("CITYMAN_USB_G")) != NULL) snprintf(g_gadget_udc, sizeof(g_gadget_udc), "%s", e);
    if ((e = getenv("CITYMAN_USB_U")) != NULL) snprintf(g_usb_dir, sizeof(g_usb_dir), "%s", e);
    if ((e = getenv("CITYMAN_USB_HB")) != NULL) snprintf(g_hb_path, sizeof(g_hb_path), "%s", e);
    if ((e = getenv("CITYMAN_USB_WL")) != NULL) snprintf(g_wl_path, sizeof(g_wl_path), "%s", e);
    if ((e = getenv("CITYMAN_USB_WUL")) != NULL) snprintf(g_wul_path, sizeof(g_wul_path), "%s", e);
    if ((e = getenv("CITYMAN_USB_SUSP")) != NULL) snprintf(g_susp_path, sizeof(g_susp_path), "%s", e);
    if ((e = getenv("CITYMAN_USB_IRQS")) != NULL) snprintf(g_irqs_path, sizeof(g_irqs_path), "%s", e);
    if ((e = getenv("CITYMAN_USB_SYSRQ")) != NULL) snprintf(g_sysrq_path, sizeof(g_sysrq_path), "%s", e);
    if ((e = getenv("CITYMAN_USB_KMSG")) != NULL) {
        snprintf(g_kmsg_path, sizeof(g_kmsg_path), "%s", e);
        g_append_kmsg = true;
    }
}

int main(void) {
    init_paths();
    detect_pol_gpio();
    g_main_pid = getpid();

    int hostseen = 0;
    long vbase = 0;
    int held = 0;
    int host = host_now(&hostseen, &vbase);
    update_wakelock(host, &held);

    long up = uptime_s();
    long okt = up;
    char hb_line[128];
    snprintf(hb_line, sizeof(hb_line), "%ld %ld %d\n", up, okt, host);
    (void)write_file_trunc(g_hb_path, hb_line);

    char susp[64] = "";
    (void)read_file_str(g_susp_path, susp, sizeof(susp));
    int resumed = 0;
    long irq0 = 0;

    pid_t wpid = fork();
    if (wpid == 0) {
        run_watcher();
        _exit(0);
    }

    if (g_pol_gpio >= 0) {
        say("watching %s (POL gpio %d), watcher %d", g_udc, g_pol_gpio, (int)wpid);
    } else {
        say("watching %s (POL gpio none), watcher %d", g_udc, (int)wpid);
    }

    int seen = 0;
    char last[256] = "";
    int bad = 0;
    int wait_s = 30;
    int rebinds = 0;
    unsigned long tick = 0;
    char cfg[64] = "";
    prop_get("sys.usb.config", cfg, sizeof(cfg));
    char prev_st[64] = "", prev_fn[64] = "";
    int prev_host = -1;

    for (;;) {
        sleep_sec(5);

        char reb[16];
        prop_get("debug.cityman.usb_rebind", reb, sizeof(reb));
        if (strcmp(reb, "1") == 0) {
            prop_set("debug.cityman.usb_rebind", "0");
            say("test: re-bind");
            rebind_udc(&seen);
            continue;
        } else if (strcmp(reb, "2") == 0) {
            prop_set("debug.cityman.usb_rebind", "0");
            const char *pmsg = flip_pol();
            say("test: %s, re-bind", pmsg);
            rebind_udc(&seen);
            continue;
        }

        host = host_now(&hostseen, &vbase);
        update_wakelock(host, &held);

        char cur_susp[64];
        (void)read_file_str(g_susp_path, cur_susp, sizeof(cur_susp));
        if (strcmp(cur_susp, susp) != 0) {
            snprintf(susp, sizeof(susp), "%s", cur_susp);
            resumed = 1;
            seen = 0;
            irq0 = dwc3_irqs();
            say("resumed from a suspend (%s so far): the gadget was disconnected, so 'configured' counts again only once the host enumerates it (dwc3 interrupts from %ld)",
                cur_susp, irq0);
        }
        if (resumed == 1) {
            long irq = dwc3_irqs();
            if ((irq - irq0) >= 8) {
                resumed = 0;
                say("the host enumerated the gadget after the resume (%ld dwc3 interrupts)",
                    irq - irq0);
            }
        }

        char st[64], fn[64];
        (void)read_file_str(g_state_path, st, sizeof(st));
        (void)read_file_str(g_fn_path, fn, sizeof(fn));

        if ((tick % 6) == 0 || strcmp(st, prev_st) != 0 || strcmp(fn, prev_fn) != 0 ||
            host != prev_host) {
            prop_get("sys.usb.config", cfg, sizeof(cfg));
            snprintf(prev_st, sizeof(prev_st), "%s", st);
            snprintf(prev_fn, sizeof(prev_fn), "%s", fn);
            prev_host = host;
        }
        tick++;

        if (strcmp(st, "configured") == 0 && fn[0] != '\0' && resumed == 0) {
            seen = 1;
        }

        char now[256];
        snprintf(now, sizeof(now),
                 "'%s', bound to %s, host %d, %s, configured since the bind %d, unproven since a resume %d",
                 st, fn[0] ? fn : "nothing", host, cfg, seen, resumed);
        if (strcmp(now, last) != 0) {
            say("%s", now);
            snprintf(last, sizeof(last), "%s", now);
        }

        int good = 0;
        if (host == 0 || cfg[0] == '\0' || strcmp(cfg, "none") == 0 ||
            (resumed == 0 && fn[0] != '\0' &&
             (strcmp(st, "configured") == 0 || (strcmp(st, "suspended") == 0 && seen == 1)))) {
            good = 1;
        }

        up = uptime_s();
        if (good == 1) okt = up;
        snprintf(hb_line, sizeof(hb_line), "%ld %ld %d\n", up, okt, host);
        (void)write_file_trunc(g_hb_path, hb_line);

        if (good == 1) {
            if (rebinds > 0 && strcmp(st, "configured") == 0) {
                say("configured again after %d re-binds", rebinds);
            }
            bad = 0;
            wait_s = 30;
            rebinds = 0;
            continue;
        }

        bad += 5;
        if (bad < wait_s) continue;

        rebinds++;
        char pol_buf[48] = "";
        if ((rebinds % 2) == 0) {
            snprintf(pol_buf, sizeof(pol_buf), "%s, ", flip_pol());
        }
        char cur_udc[64];
        (void)read_file_str(g_gadget_udc, cur_udc, sizeof(cur_udc));
        say("'%s', bound to %s, for %d s with a host on VBUS (%s, UDC '%s'): %sre-bind %d",
            st, fn[0] ? fn : "nothing", bad, cfg, cur_udc, pol_buf, rebinds);
        rebind_udc(&seen);
        bad = 0;
        if (wait_s < 120) wait_s *= 2;
    }
    return 0;
}
