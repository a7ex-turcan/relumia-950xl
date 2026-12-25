// SPDX-License-Identifier: Apache-2.0
/*
 * dp-bench: self-contained Phase 1 & Phase 2 USB-C DisplayPort Alt-Mode
 * hardware verifier for Microsoft Lumia 950 XL (cityman) in Day-1 Linux shell.
 *
 * Subcommands:
 *   anx-id <i2c-bus>        Read ANX7816 TX_P2 (0x39) chip ID & wake RX_P0 (0x3F)
 *   anx-rx <i2c-bus>        Read ANX7816 RX_P0 (0x3F) TMDS clock/DE/resolution regs
 *   hdmi-scanout <i2c-bus>  Enable 1920x1080@60 (148.5 MHz) on DRM HDMI connector,
 *                           poll ANX7816 RX_P0 0x14 for TMDS_CLOCK_DET | TMDS_DE_DET,
 *                           then cleanly restore/disable CRTC.
 */
#include <errno.h>
#include <fcntl.h>
#include <linux/i2c-dev.h>
#include <linux/spi/spidev.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include <drm/drm.h>
#include <drm/drm_mode.h>

static int i2c_open_addr(int bus, int addr7) {
    char path[32];
    snprintf(path, sizeof(path), "/dev/i2c-%d", bus);
    int fd = open(path, O_RDWR);
    if (fd < 0) return -errno;
    if (ioctl(fd, I2C_SLAVE, addr7) < 0) {
        int e = -errno;
        close(fd);
        return e;
    }
    return fd;
}

static int i2c_read_reg(int bus, int addr7, uint8_t reg, uint8_t *val) {
    int fd = i2c_open_addr(bus, addr7);
    if (fd < 0) return fd;
    int ret = 0;
    if (write(fd, &reg, 1) != 1 || read(fd, val, 1) != 1)
        ret = -errno;
    close(fd);
    return ret;
}

static int i2c_write_reg(int bus, int addr7, uint8_t reg, uint8_t val) {
    int fd = i2c_open_addr(bus, addr7);
    if (fd < 0) return fd;
    uint8_t buf[2] = { reg, val };
    int ret = (write(fd, buf, 2) == 2) ? 0 : -errno;
    close(fd);
    return ret;
}

static int cmd_anx_id(int bus) {
    uint8_t idl = 0, idh = 0, ver = 0, pd = 0;
    int r1 = i2c_read_reg(bus, 0x39, 0x02, &idl);
    int r2 = i2c_read_reg(bus, 0x39, 0x03, &idh);
    int r3 = i2c_read_reg(bus, 0x39, 0x04, &ver);
    int r4 = i2c_read_reg(bus, 0x39, 0x05, &pd);
    if (r1 || r2 || r3) {
        printf("ANX7816 i2c-%d 0x39 read failed: r1=%d r2=%d r3=%d\n", bus, r1, r2, r3);
        return 1;
    }
    uint16_t chip = ((uint16_t)idh << 8) | idl;
    printf("ANX7816 i2c-%d TX_P2(0x39): chip_id=0x%04x ver=0x%02x pd_ctrl=0x%02x (r4=%d)\n",
           bus, chip, ver, pd, r4);

    /* Wake register + RX blocks & configure 19.2 MHz XTAL + TMDS RX termination */
    i2c_write_reg(bus, 0x39, 0x05, 0x00); /* SP_POWERDOWN_CTRL_REG: power all on */
    i2c_write_reg(bus, 0x39, 0x4c, 0x00); /* SP_ANALOG_DEBUG2_REG: SP_XTAL_FRQ_19M2 (0x00) */
    i2c_write_reg(bus, 0x3f, 0x11, 0x00); /* RX_P0 SP_SYSTEM_CTRL1: wake HDMI RX */
    i2c_write_reg(bus, 0x3f, 0x87, 0x00); /* RX_P0 SP_TMDS_CTRL7: enable TMDS RX termination */
    i2c_write_reg(bus, 0x3f, 0x80, 0x00); /* RX_P0 TMDS_CTRL0 */
    i2c_write_reg(bus, 0x3f, 0x81, 0x00);
    i2c_write_reg(bus, 0x3f, 0x82, 0x00);
    usleep(5000);

    uint8_t rx14 = 0, rx15 = 0;
    int r5 = i2c_read_reg(bus, 0x3f, 0x14, &rx14);
    int r6 = i2c_read_reg(bus, 0x3f, 0x15, &rx15);
    printf("ANX7816 i2c-%d RX_P0(0x3f): reg0x14=0x%02x (r=%d) reg0x15=0x%02x (r=%d)\n",
           bus, rx14, r5, rx15, r6);
    return (chip == 0x7816) ? 0 : 2;
}

static void dump_anx_rx(int bus, const char *tag) {
    uint8_t s14 = 0, s15 = 0, v08 = 0, v09 = 0, ha_l = 0, ha_h = 0, va_l = 0, va_h = 0;
    i2c_read_reg(bus, 0x3f, 0x14, &s14);
    i2c_read_reg(bus, 0x3f, 0x15, &s15);
    i2c_read_reg(bus, 0x3f, 0x08, &v08);
    i2c_read_reg(bus, 0x3f, 0x09, &v09);
    i2c_read_reg(bus, 0x3f, 0x26, &ha_l);
    i2c_read_reg(bus, 0x3f, 0x27, &ha_h);
    i2c_read_reg(bus, 0x3f, 0x2a, &va_l);
    i2c_read_reg(bus, 0x3f, 0x2b, &va_h);
    printf("[%s] ANX7816 RX_P0: 0x14=0x%02x (CLK_DET=%d DE_DET=%d) 0x15=0x%02x "
           "0x08..09=0x%02x%02x Hact=%u Vact=%u\n",
           tag, s14, (s14 >> 1) & 1, s14 & 1, s15, v09, v08,
           (unsigned)(ha_l | ((ha_h & 0x0f) << 8)),
           (unsigned)(va_l | ((va_h & 0x0f) << 8)));
}

static int cmd_hdmi_scanout(int bus) {
    int fd = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);
    if (fd < 0) {
        perror("open /dev/dri/card0");
        return 1;
    }

    struct drm_mode_card_res res = {0};
    if (ioctl(fd, DRM_IOCTL_MODE_GETRESOURCES, &res) < 0) {
        perror("GETRESOURCES");
        close(fd);
        return 1;
    }

    uint32_t conns[16] = {0}, encs[16] = {0}, crtcs[16] = {0};
    res.connector_id_ptr = (uintptr_t)conns;
    res.encoder_id_ptr = (uintptr_t)encs;
    res.crtc_id_ptr = (uintptr_t)crtcs;
    if (ioctl(fd, DRM_IOCTL_MODE_GETRESOURCES, &res) < 0) {
        perror("GETRESOURCES 2");
        close(fd);
        return 1;
    }
    printf("DRM card0: crtcs=%u encoders=%u connectors=%u\n",
           res.count_crtcs, res.count_encoders, res.count_connectors);

    uint32_t hdmi_conn = 0, hdmi_enc = 0, hdmi_crtc = 0;
    for (uint32_t i = 0; i < res.count_connectors && i < 16; i++) {
        struct drm_mode_get_connector c = {0};
        uint32_t c_encs[8] = {0};
        c.connector_id = conns[i];
        if (ioctl(fd, DRM_IOCTL_MODE_GETCONNECTOR, &c) < 0) continue;
        c.encoders_ptr = (uintptr_t)c_encs;
        c.count_modes = 0;
        c.count_props = 0;
        if (ioctl(fd, DRM_IOCTL_MODE_GETCONNECTOR, &c) < 0) continue;
        printf("  conn[%u] id=%u type=%u conn_state=%u enc=%u n_encs=%u\n",
               i, c.connector_id, c.connector_type, c.connection, c.encoder_id, c.count_encoders);
        /* DRM_MODE_CONNECTOR_HDMIA = 11, DisplayPort = 10 */
        if (c.connector_type == 11 || c.connector_type == 10) {
            hdmi_conn = c.connector_id;
            hdmi_enc = c.encoder_id ? c.encoder_id : (c.count_encoders ? c_encs[0] : 0);
        }
    }
    if (!hdmi_conn || !hdmi_enc) {
        printf("No HDMI/DP connector found on /dev/dri/card0\n");
        close(fd);
        return 1;
    }

    struct drm_mode_get_encoder enc = {0};
    enc.encoder_id = hdmi_enc;
    if (ioctl(fd, DRM_IOCTL_MODE_GETENCODER, &enc) < 0) {
        perror("GETENCODER");
        close(fd);
        return 1;
    }
    for (uint32_t i = 0; i < res.count_crtcs && i < 16; i++) {
        if (enc.possible_crtcs & (1u << i)) {
            /* Pick the last matching CRTC so we do not collide with DSI0/1 CRTC 0 */
            hdmi_crtc = crtcs[i];
        }
    }
    printf("Selected HDMI conn=%u enc=%u possible_crtcs=0x%x -> crtc=%u\n",
           hdmi_conn, hdmi_enc, enc.possible_crtcs, hdmi_crtc);

    /* Allocate 1920x1080 XRGB8888 dumb buffer and paint color bars */
    struct drm_mode_create_dumb creq = { .height = 1080, .width = 1920, .bpp = 32 };
    if (ioctl(fd, DRM_IOCTL_MODE_CREATE_DUMB, &creq) < 0) {
        perror("CREATE_DUMB");
        close(fd);
        return 1;
    }
    struct drm_mode_fb_cmd fb = {
        .width = 1920, .height = 1080, .pitch = creq.pitch,
        .bpp = 32, .depth = 24, .handle = creq.handle,
    };
    if (ioctl(fd, DRM_IOCTL_MODE_ADDFB, &fb) < 0) {
        perror("ADDFB");
        close(fd);
        return 1;
    }
    struct drm_mode_map_dumb mreq = { .handle = creq.handle };
    if (ioctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &mreq) == 0) {
        uint32_t *px = mmap(NULL, creq.size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, mreq.offset);
        if (px != MAP_FAILED) {
            static const uint32_t bars[8] = {
                0x00FFFFFF, 0x00FFFF00, 0x0000FFFF, 0x0000FF00,
                0x00FF00FF, 0x00FF0000, 0x000000FF, 0x00101010,
            };
            for (int y = 0; y < 1080; y++) {
                uint32_t *row = (uint32_t *)((uint8_t *)px + (size_t)y * creq.pitch);
                for (int x = 0; x < 1920; x++)
                    row[x] = bars[(x * 8) / 1920];
            }
            munmap(px, creq.size);
        }
    }

    dump_anx_rx(bus, "before-modeset");

    /* Standard CEA-861 VIC 16: 1920x1080@60 Hz (148.5 MHz pixel clock) */
    struct drm_mode_modeinfo mode = {
        .clock = 148500,
        .hdisplay = 1920, .hsync_start = 2008, .hsync_end = 2052, .htotal = 2200,
        .vdisplay = 1080, .vsync_start = 1084, .vsync_end = 1089, .vtotal = 1125,
        .vrefresh = 60,
        .flags = DRM_MODE_FLAG_PHSYNC | DRM_MODE_FLAG_PVSYNC,
        .type = DRM_MODE_TYPE_USERDEF,
        .name = "1920x1080",
    };
    struct drm_mode_crtc crtc_set = {
        .set_connectors_ptr = (uintptr_t)&hdmi_conn,
        .count_connectors = 1,
        .crtc_id = hdmi_crtc,
        .fb_id = fb.fb_id,
        .mode_valid = 1,
        .mode = mode,
    };

    printf("Calling DRM_IOCTL_MODE_SETCRTC (1920x1080@60, 148.5 MHz)...\n");
    if (ioctl(fd, DRM_IOCTL_MODE_SETCRTC, &crtc_set) < 0) {
        perror("SETCRTC");
    } else {
        printf("SETCRTC succeeded! Polling ANX7816 RX_P0 for TMDS clock & DE...\n");
        for (int t = 0; t < 6; t++) {
            usleep(200000);
            dump_anx_rx(bus, "active-1080p60");
        }
        /* Cleanly turn off HDMI CRTC before exiting */
        struct drm_mode_crtc off = { .crtc_id = hdmi_crtc };
        ioctl(fd, DRM_IOCTL_MODE_SETCRTC, &off);
        usleep(100000);
        dump_anx_rx(bus, "after-disable");
    }

    ioctl(fd, DRM_IOCTL_MODE_RMFB, &fb.fb_id);
    struct drm_mode_destroy_dumb dreq = { .handle = creq.handle };
    ioctl(fd, DRM_IOCTL_MODE_DESTROY_DUMB, &dreq);
    close(fd);
    return 0;
}

static int cmd_spi_dump(const char *dev) {
    int fd = open(dev, O_RDWR);
    if (fd < 0) { perror("open spidev"); return 1; }
    uint8_t mode = SPI_MODE_0, bpw = 8;
    uint32_t speed = 4500000;
    ioctl(fd, SPI_IOC_WR_MODE, &mode);
    ioctl(fd, SPI_IOC_WR_BITS_PER_WORD, &bpw);
    ioctl(fd, SPI_IOC_WR_MAX_SPEED_HZ, &speed);
    for (int r = 0; r <= 0x0b; r++) {
        uint8_t tx[6] = { (uint8_t)(r << 3), 0, 0, 0, 0, 0 };
        uint8_t rx[6] = { 0 };
        struct spi_ioc_transfer tr = {
            .tx_buf = (uintptr_t)tx, .rx_buf = (uintptr_t)rx,
            .len = 6, .speed_hz = speed, .bits_per_word = 8,
        };
        if (ioctl(fd, SPI_IOC_MESSAGE(1), &tr) < 0) { perror("SPI_IOC_MESSAGE"); break; }
        printf("UC120 reg 0x%02x (cmd 0x%02x): rx = %02x %02x %02x %02x %02x %02x\n",
               r, tx[0], rx[0], rx[1], rx[2], rx[3], rx[4], rx[5]);
    }
    close(fd);
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "Usage: %s <anx-id|anx-rx|hdmi-scanout|spi-dump> <bus|spidev>\n", argv[0]);
        return 1;
    }
    if (strcmp(argv[1], "spi-dump") == 0) return cmd_spi_dump(argv[2]);
    int bus = atoi(argv[2]);
    if (strcmp(argv[1], "anx-id") == 0) return cmd_anx_id(bus);
    if (strcmp(argv[1], "anx-rx") == 0) { dump_anx_rx(bus, "poll"); return 0; }
    if (strcmp(argv[1], "hdmi-scanout") == 0) return cmd_hdmi_scanout(bus);
    fprintf(stderr, "Unknown command: %s\n", argv[1]);
    return 1;
}
