/*
 * cam-cap.c - minimal static arm64 V4L2/Media helper for Lumia 950 XL CAMSS (#16).
 *
 * Build (in Docker relumia-950xl-builder):
 *   aarch64-linux-gnu-gcc -O2 -static -Wall -o out/cam-cap tools/phone/cam-cap.c
 *
 * Usage on the phone:
 *   cam-cap dump [/dev/media0]
 *   cam-cap link <media> <src_e> <src_p> <dst_e> <dst_p> <0|1>
 *   cam-cap sfmt <subdev> <pad> <w> <h> <code_hex>
 *   cam-cap scrop <subdev> <pad> <l> <t> <w> <h>
 *   cam-cap sctrl <subdev> <id_hex> <val>
 *   cam-cap grab <video> <w> <h> <fourcc> <nframes> <out_path|->
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/media.h>
#include <linux/v4l2-subdev.h>
#include <linux/videodev2.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

static int xioctl(int fd, unsigned long req, void *arg) {
    int r;
    do { r = ioctl(fd, req, arg); } while (r == -1 && errno == EINTR);
    return r;
}

static void find_devnode(unsigned int maj, unsigned int min, char *out, size_t sz) {
    out[0] = '\0';
    DIR *d = opendir("/dev");
    if (!d) return;
    struct dirent *de;
    while ((de = readdir(d))) {
        char p[256];
        struct stat st;
        snprintf(p, sizeof(p), "/dev/%s", de->d_name);
        if (stat(p, &st) == 0 && S_ISCHR(st.st_mode) &&
            major(st.st_rdev) == maj && minor(st.st_rdev) == min) {
            snprintf(out, sz, "%s", p);
            break;
        }
    }
    closedir(d);
}

static void dump_subdev(const char *path, unsigned int npads) {
    int fd = open(path, O_RDWR);
    if (fd < 0) return;
    for (unsigned int p = 0; p < npads; p++) {
        struct v4l2_subdev_format fmt;
        memset(&fmt, 0, sizeof(fmt));
        fmt.which = V4L2_SUBDEV_FORMAT_ACTIVE;
        fmt.pad = p;
        if (xioctl(fd, VIDIOC_SUBDEV_G_FMT, &fmt) == 0) {
            printf("    pad%u fmt: %ux%u code=0x%04x field=%u\n",
                   p, fmt.format.width, fmt.format.height, fmt.format.code, fmt.format.field);
        }
        struct v4l2_subdev_selection sel;
        memset(&sel, 0, sizeof(sel));
        sel.which = V4L2_SUBDEV_FORMAT_ACTIVE;
        sel.pad = p;
        sel.target = V4L2_SEL_TGT_CROP;
        if (xioctl(fd, VIDIOC_SUBDEV_G_SELECTION, &sel) == 0) {
            printf("    pad%u crop: (%d,%d)/%ux%u\n",
                   p, sel.r.left, sel.r.top, sel.r.width, sel.r.height);
        }
    }
    struct v4l2_query_ext_ctrl qc;
    memset(&qc, 0, sizeof(qc));
    qc.id = V4L2_CTRL_FLAG_NEXT_CTRL;
    while (xioctl(fd, VIDIOC_QUERY_EXT_CTRL, &qc) == 0) {
        if (!(qc.flags & V4L2_CTRL_FLAG_DISABLED)) {
            struct v4l2_ext_control ec;
            struct v4l2_ext_controls ecs;
            memset(&ec, 0, sizeof(ec));
            memset(&ecs, 0, sizeof(ecs));
            ec.id = qc.id;
            ecs.count = 1;
            ecs.controls = &ec;
            long long val = 0;
            if (xioctl(fd, VIDIOC_G_EXT_CTRLS, &ecs) == 0) {
                val = (qc.type == V4L2_CTRL_TYPE_INTEGER64) ? ec.value64 : ec.value;
            }
            printf("    ctrl 0x%08x %-28s val=%lld [%lld..%lld step=%llu]\n",
                   qc.id, qc.name, val, (long long)qc.minimum, (long long)qc.maximum,
                   (unsigned long long)qc.step);
            if (qc.type == V4L2_CTRL_TYPE_INTEGER_MENU) {
                for (long long m = qc.minimum; m <= qc.maximum; m++) {
                    struct v4l2_querymenu qm;
                    memset(&qm, 0, sizeof(qm));
                    qm.id = qc.id;
                    qm.index = (uint32_t)m;
                    if (xioctl(fd, VIDIOC_QUERYMENU, &qm) == 0)
                        printf("      menu[%lld] = %lld\n", m, (long long)qm.value);
                }
            }
        }
        qc.id |= V4L2_CTRL_FLAG_NEXT_CTRL;
    }
    close(fd);
}

static int cmd_dump(const char *mdev) {
    int fd = open(mdev, O_RDWR);
    if (fd < 0) { perror("open media"); return 1; }
    struct media_device_info info;
    if (xioctl(fd, MEDIA_IOC_DEVICE_INFO, &info) == 0) {
        printf("Media: driver=%s model=%s bus=%s\n", info.driver, info.model, info.bus_info);
    }
    struct media_entity_desc ent;
    memset(&ent, 0, sizeof(ent));
    ent.id = MEDIA_ENT_ID_FLAG_NEXT;
    while (xioctl(fd, MEDIA_IOC_ENUM_ENTITIES, &ent) == 0) {
        char dn[64] = "";
        if (ent.dev.major || ent.dev.minor)
            find_devnode(ent.dev.major, ent.dev.minor, dn, sizeof(dn));
        printf("Entity %2u: %-36s pads=%u links=%u dev=%s\n",
               ent.id, ent.name, ent.pads, ent.links, dn[0] ? dn : "-");
        if (ent.pads || ent.links) {
            struct media_links_enum le;
            memset(&le, 0, sizeof(le));
            le.entity = ent.id;
            le.pads = calloc(ent.pads ? ent.pads : 1, sizeof(struct media_pad_desc));
            le.links = calloc(ent.links ? ent.links : 1, sizeof(struct media_link_desc));
            if (xioctl(fd, MEDIA_IOC_ENUM_LINKS, &le) == 0) {
                for (unsigned int i = 0; i < ent.links; i++) {
                    struct media_link_desc *l = &le.links[i];
                    printf("    link %u:%u -> %u:%u [0x%x%s%s]\n",
                           l->source.entity, l->source.index,
                           l->sink.entity, l->sink.index,
                           l->flags,
                           (l->flags & MEDIA_LNK_FL_ENABLED) ? " ENABLED" : "",
                           (l->flags & MEDIA_LNK_FL_IMMUTABLE) ? " IMMUTABLE" : "");
                }
            }
            free(le.pads);
            free(le.links);
        }
        if (strncmp(dn, "/dev/v4l-subdev", 15) == 0)
            dump_subdev(dn, ent.pads);
        ent.id |= MEDIA_ENT_ID_FLAG_NEXT;
    }
    close(fd);
    return 0;
}

static int cmd_link(const char *mdev, unsigned src_e, unsigned src_p,
                    unsigned dst_e, unsigned dst_p, unsigned en) {
    int fd = open(mdev, O_RDWR);
    if (fd < 0) { perror("open media"); return 1; }
    struct media_link_desc l;
    memset(&l, 0, sizeof(l));
    l.source.entity = src_e;
    l.source.index = src_p;
    l.source.flags = MEDIA_PAD_FL_SOURCE;
    l.sink.entity = dst_e;
    l.sink.index = dst_p;
    l.sink.flags = MEDIA_PAD_FL_SINK;
    l.flags = en ? MEDIA_LNK_FL_ENABLED : 0;
    if (xioctl(fd, MEDIA_IOC_SETUP_LINK, &l) < 0) {
        perror("MEDIA_IOC_SETUP_LINK");
        close(fd);
        return 1;
    }
    printf("link %u:%u -> %u:%u %s OK\n", src_e, src_p, dst_e, dst_p, en ? "ENABLED" : "DISABLED");
    close(fd);
    return 0;
}

static int cmd_sfmt(const char *sdev, unsigned pad, unsigned w, unsigned h, unsigned code) {
    int fd = open(sdev, O_RDWR);
    if (fd < 0) { perror("open subdev"); return 1; }
    struct v4l2_subdev_format fmt;
    memset(&fmt, 0, sizeof(fmt));
    fmt.which = V4L2_SUBDEV_FORMAT_ACTIVE;
    fmt.pad = pad;
    fmt.format.width = w;
    fmt.format.height = h;
    fmt.format.code = code;
    fmt.format.field = V4L2_FIELD_NONE;
    if (xioctl(fd, VIDIOC_SUBDEV_S_FMT, &fmt) < 0) {
        perror("VIDIOC_SUBDEV_S_FMT");
        close(fd);
        return 1;
    }
    printf("sfmt %s pad%u -> %ux%u code=0x%04x OK\n",
           sdev, pad, fmt.format.width, fmt.format.height, fmt.format.code);
    close(fd);
    return 0;
}

static int cmd_scrop(const char *sdev, unsigned pad, int l, int t, unsigned w, unsigned h) {
    int fd = open(sdev, O_RDWR);
    if (fd < 0) { perror("open subdev"); return 1; }
    struct v4l2_subdev_selection sel;
    memset(&sel, 0, sizeof(sel));
    sel.which = V4L2_SUBDEV_FORMAT_ACTIVE;
    sel.pad = pad;
    sel.target = V4L2_SEL_TGT_CROP;
    sel.r.left = l; sel.r.top = t; sel.r.width = w; sel.r.height = h;
    if (xioctl(fd, VIDIOC_SUBDEV_S_SELECTION, &sel) < 0) {
        perror("VIDIOC_SUBDEV_S_SELECTION");
        close(fd);
        return 1;
    }
    printf("scrop %s pad%u -> (%d,%d)/%ux%u OK\n",
           sdev, pad, sel.r.left, sel.r.top, sel.r.width, sel.r.height);
    close(fd);
    return 0;
}

static int cmd_scomp(const char *sdev, unsigned pad, int l, int t, unsigned w, unsigned h) {
    int fd = open(sdev, O_RDWR);
    if (fd < 0) { perror("open subdev"); return 1; }
    struct v4l2_subdev_selection sel;
    memset(&sel, 0, sizeof(sel));
    sel.which = V4L2_SUBDEV_FORMAT_ACTIVE;
    sel.pad = pad;
    sel.target = V4L2_SEL_TGT_COMPOSE;
    sel.r.left = l; sel.r.top = t; sel.r.width = w; sel.r.height = h;
    if (xioctl(fd, VIDIOC_SUBDEV_S_SELECTION, &sel) < 0) {
        perror("VIDIOC_SUBDEV_S_SELECTION(COMPOSE)");
        close(fd);
        return 1;
    }
    printf("scomp %s pad%u -> (%d,%d)/%ux%u OK\n",
           sdev, pad, sel.r.left, sel.r.top, sel.r.width, sel.r.height);
    close(fd);
    return 0;
}

static int cmd_sctrl(const char *sdev, unsigned id, long long val) {
    int fd = open(sdev, O_RDWR);
    if (fd < 0) { perror("open subdev"); return 1; }
    struct v4l2_control c;
    memset(&c, 0, sizeof(c));
    c.id = id;
    c.value = (int32_t)val;
    if (xioctl(fd, VIDIOC_S_CTRL, &c) < 0) {
        perror("VIDIOC_S_CTRL");
        close(fd);
        return 1;
    }
    printf("sctrl %s 0x%08x=%lld OK\n", sdev, id, val);
    close(fd);
    return 0;
}

static int cmd_grab(const char *vdev, unsigned w, unsigned h, const char *fourcc,
                    unsigned nframes, const char *out_path) {
    int fd = open(vdev, O_RDWR | O_NONBLOCK);
    if (fd < 0) { perror("open video"); return 1; }
    uint32_t pixfmt = v4l2_fourcc(fourcc[0], fourcc[1], fourcc[2], fourcc[3]);

    struct v4l2_format fmt;
    memset(&fmt, 0, sizeof(fmt));
    fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    fmt.fmt.pix_mp.width = w;
    fmt.fmt.pix_mp.height = h;
    fmt.fmt.pix_mp.pixelformat = pixfmt;
    fmt.fmt.pix_mp.field = V4L2_FIELD_NONE;
    fmt.fmt.pix_mp.num_planes = 1;
    if (xioctl(fd, VIDIOC_S_FMT, &fmt) < 0) {
        perror("VIDIOC_S_FMT");
        close(fd);
        return 1;
    }
    printf("S_FMT: %ux%u fourcc=%.4s planes=%u bpl=%u sizeimage=%u\n",
           fmt.fmt.pix_mp.width, fmt.fmt.pix_mp.height,
           (char *)&fmt.fmt.pix_mp.pixelformat,
           fmt.fmt.pix_mp.num_planes,
           fmt.fmt.pix_mp.plane_fmt[0].bytesperline,
           fmt.fmt.pix_mp.plane_fmt[0].sizeimage);

    struct v4l2_requestbuffers req;
    memset(&req, 0, sizeof(req));
    req.count = 4;
    req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    req.memory = V4L2_MEMORY_MMAP;
    if (xioctl(fd, VIDIOC_REQBUFS, &req) < 0) {
        perror("VIDIOC_REQBUFS");
        close(fd);
        return 1;
    }

    void *bufs[8] = {0};
    size_t lens[8] = {0};
    for (unsigned i = 0; i < req.count; i++) {
        struct v4l2_buffer b;
        struct v4l2_plane pl;
        memset(&b, 0, sizeof(b));
        memset(&pl, 0, sizeof(pl));
        b.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        b.memory = V4L2_MEMORY_MMAP;
        b.index = i;
        b.m.planes = &pl;
        b.length = 1;
        if (xioctl(fd, VIDIOC_QUERYBUF, &b) < 0) { perror("QUERYBUF"); return 1; }
        lens[i] = pl.length;
        bufs[i] = mmap(NULL, pl.length, PROT_READ | PROT_WRITE, MAP_SHARED, fd, pl.m.mem_offset);
        if (bufs[i] == MAP_FAILED) { perror("mmap"); return 1; }
        if (xioctl(fd, VIDIOC_QBUF, &b) < 0) { perror("QBUF"); return 1; }
    }

    enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    if (xioctl(fd, VIDIOC_STREAMON, &type) < 0) {
        perror("VIDIOC_STREAMON");
        close(fd);
        return 1;
    }
    printf("STREAMON OK, waiting for %u frames...\n", nframes);

    int ret = 0;
    for (unsigned f = 0; f < nframes; f++) {
        struct pollfd pfd = { .fd = fd, .events = POLLIN };
        int pr = poll(&pfd, 1, 5000);
        if (pr <= 0) {
            printf("poll timeout/err on frame %u (pr=%d errno=%d)\n", f, pr, errno);
            ret = 2;
            break;
        }
        struct v4l2_buffer b;
        struct v4l2_plane pl;
        memset(&b, 0, sizeof(b));
        memset(&pl, 0, sizeof(pl));
        b.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        b.memory = V4L2_MEMORY_MMAP;
        b.m.planes = &pl;
        b.length = 1;
        if (xioctl(fd, VIDIOC_DQBUF, &b) < 0) { perror("DQBUF"); ret = 1; break; }
        uint8_t *p = (uint8_t *)bufs[b.index];
        size_t nb = pl.bytesused ? pl.bytesused : lens[b.index];
        if (out_path && strcmp(out_path, "bench") == 0) {
            if (f == 0 || f + 1 == nframes)
                printf("frame %u: seq=%u bytes=%zu ts=%ld.%06ld\n",
                       f, b.sequence, nb, (long)b.timestamp.tv_sec, (long)b.timestamp.tv_usec);
        } else {
            uint64_t sum = 0, nz = 0;
            uint8_t mn = 255, mx = 0;
            for (size_t k = 0; k < nb; k++) {
                uint8_t v = p[k];
                sum += v;
                if (v) nz++;
                if (v < mn) mn = v;
                if (v > mx) mx = v;
            }
            printf("frame %u: seq=%u bytes=%zu min=%u max=%u mean=%.2f nonzero=%.1f%%\n",
                   f, b.sequence, nb, mn, mx, nb ? (double)sum / nb : 0.0,
                   nb ? 100.0 * nz / nb : 0.0);
            if (f + 1 == nframes && out_path && strcmp(out_path, "-") != 0) {
                FILE *fp = fopen(out_path, "wb");
                if (fp) { fwrite(p, 1, nb, fp); fclose(fp); printf("saved %s (%zu B)\n", out_path, nb); }
            }
        }
        if (xioctl(fd, VIDIOC_QBUF, &b) < 0) { perror("re-QBUF"); ret = 1; break; }
    }

    xioctl(fd, VIDIOC_STREAMOFF, &type);
    for (unsigned i = 0; i < req.count; i++) if (bufs[i]) munmap(bufs[i], lens[i]);
    close(fd);
    return ret;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "usage:\n"
                "  cam-cap dump [/dev/media0]\n"
                "  cam-cap link <media> <src_e> <src_p> <dst_e> <dst_p> <0|1>\n"
                "  cam-cap sfmt <subdev> <pad> <w> <h> <code_hex>\n"
                "  cam-cap scrop <subdev> <pad> <l> <t> <w> <h>\n"
                "  cam-cap sctrl <subdev> <id_hex> <val>\n"
                "  cam-cap grab <video> <w> <h> <fourcc> <nframes> <out_path|->\n");
        return 1;
    }
    if (!strcmp(argv[1], "dump"))
        return cmd_dump(argc > 2 ? argv[2] : "/dev/media0");
    if (!strcmp(argv[1], "link") && argc == 8)
        return cmd_link(argv[2], atoi(argv[3]), atoi(argv[4]), atoi(argv[5]), atoi(argv[6]), atoi(argv[7]));
    if (!strcmp(argv[1], "sfmt") && argc == 7)
        return cmd_sfmt(argv[2], atoi(argv[3]), atoi(argv[4]), atoi(argv[5]), strtoul(argv[6], NULL, 0));
    if (!strcmp(argv[1], "scrop") && argc == 8)
        return cmd_scrop(argv[2], atoi(argv[3]), atoi(argv[4]), atoi(argv[5]), atoi(argv[6]), atoi(argv[7]));
    if (!strcmp(argv[1], "scomp") && argc == 8)
        return cmd_scomp(argv[2], atoi(argv[3]), atoi(argv[4]), atoi(argv[5]), atoi(argv[6]), atoi(argv[7]));
    if (!strcmp(argv[1], "sctrl") && argc == 5)
        return cmd_sctrl(argv[2], strtoul(argv[3], NULL, 0), strtoll(argv[4], NULL, 0));
    if (!strcmp(argv[1], "grab") && argc == 8)
        return cmd_grab(argv[2], atoi(argv[3]), atoi(argv[4]), argv[5], atoi(argv[6]), argv[7]);
    fprintf(stderr, "bad args\n");
    return 1;
}
