// SPDX-License-Identifier: GPL-2.0
/*
 * Replay Android's v4l2_codec2 H.264 encoder setup on the Qualcomm Venus encoder (#42), step by
 * step, and report which ioctl fails; then, with -n, encode synthetic frames. v4l2_codec2's
 * V4L2Encoder::initialize() sets the bitrate mode and bitrate, the CAPTURE (bitstream) format,
 * the OUTPUT (raw) format (NV12M, then NV12), then REQBUFS on OUTPUT, where the kernel's
 * venc_queue_setup() opens the HFI session and sends all encoder properties.
 *
 *   venus-enc-probe [-d /dev/videoN] [-w W] [-h H] [-m mmap|dmabuf] [-r vbr|cbr] [-b bps]
 *                   [-n frames] [-o out.h264] [options below]
 *
 * Without -d it finds the encoder by its card name. -n encodes that many NV12 frames (a moving
 * gradient) with MMAP buffers, or DMABUFs with -i/-c, writes the bitstream to -o and counts the
 * bytes, H.264 start codes and key frames.
 *   -i heap|gem   input frames as DMABUFs from /dev/dma_heap/system or from msm GEM objects
 *                 (/dev/dri/renderD128, MSM_BO_WC, as minigbm's gralloc allocates them); needs
 *                 -m dmabuf
 *   -c heap|gem   the bitstream buffers as such DMABUFs too (as the HAL's)
 *   -z bytes      the bitstream size asked in S_FMT CAPTURE (default 1 MiB; the HAL asks 2 MiB)
 *   -O            the HAL's order: one input frame queued before STREAMON (capture, then output),
 *                 the bitstream buffers only after it
 *   -S            crop the input to -w x -h with S_SELECTION, as the HAL does
 *   -p n, -l n    V4L2_CID_MPEG_VIDEO_H264_PROFILE/LEVEL (e.g. -p 0 baseline, -l 12 for 4.1)
 *   -H n          V4L2_CID_MPEG_VIDEO_HEADER_MODE
 *   -L            set -p/-l/-H after REQBUFS, as the HAL does (STREAMON re-sends the properties)
 *   -X            after REQBUFS, the other controls the HAL sets there (frame RC, MB RC, GOP 0,
 *                 B frames 0, max QP 51) and S_PARM 1/-f fps (default 60)
 *   -T            timestamps from 1325987011 us, as the HAL's
 *   -R            random noise frames (the worst case for the bitstream size)
 *
 * On MSM8994 (HFI 1xx) "-m dmabuf -i heap -c heap -O" reproduces the firmware's Err_Fatal in
 * vbuffer.c: its encoder registers the bitstream buffers once, at STREAMON, and a DMABUF first
 * queued after it was never registered (v4l2_codec2 patch 0003 uses MMAP for them).
 * Static build: gcc -static -O2 in an arm64 Alpine container (the musl headers suffice).
 */
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <linux/videodev2.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <linux/dma-heap.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

static int step(int fd, unsigned long req, void *arg, const char *what)
{
	int r = ioctl(fd, req, arg);
	printf("%-40s %s", what, r < 0 ? "FAILED: " : "ok");
	if (r < 0)
		printf("%s (%d)", strerror(errno), errno);
	printf("\n");
	return r;
}

static int set_ctrl(int fd, unsigned id, int val, const char *what)
{
	struct v4l2_ext_control c = { .id = id, .value = val };
	struct v4l2_ext_controls cs = { .ctrl_class = V4L2_CTRL_CLASS_MPEG, .count = 1, .controls = &c };
	return step(fd, VIDIOC_S_EXT_CTRLS, &cs, what);
}

#define MAXB 8
struct mbuf { void *p; unsigned len; int fd; };
static int heap_input, heap_output, hal_order, big_ts, gem_input, gem_output, noise;

/* the msm DRM and PRIME uapi this needs (Alpine ships no drm headers) */
struct msm_gem_new { uint64_t size; uint32_t flags; uint32_t handle; };
struct prime_handle { uint32_t handle; uint32_t flags; int32_t fd; };
#define MSM_IOCTL_GEM_NEW _IOWR('d', 0x40 + 0x02, struct msm_gem_new)
#define PRIME_HANDLE_TO_FD _IOWR('d', 0x2d, struct prime_handle)
#define MSM_BO_WC 0x00020000

static int dmabuf_alloc(int gem, unsigned len)
{
	static int h = -1, r = -1;

	if (!gem) {
		struct dma_heap_allocation_data a = { .len = len, .fd_flags = O_RDWR | O_CLOEXEC };
		if (h < 0 && (h = open("/dev/dma_heap/system", O_RDWR)) < 0)
			return perror("/dev/dma_heap/system"), -1;
		if (ioctl(h, DMA_HEAP_IOCTL_ALLOC, &a) < 0)
			return perror("DMA_HEAP_IOCTL_ALLOC"), -1;
		return a.fd;
	} else {
		struct msm_gem_new n = { .size = (len + 4095) & ~4095u, .flags = MSM_BO_WC };
		struct prime_handle ph = { .flags = O_RDWR | O_CLOEXEC };
		if (r < 0 && (r = open("/dev/dri/renderD128", O_RDWR)) < 0)
			return perror("/dev/dri/renderD128"), -1;
		if (ioctl(r, MSM_IOCTL_GEM_NEW, &n) < 0)
			return perror("MSM_GEM_NEW"), -1;
		ph.handle = n.handle;
		if (ioctl(r, PRIME_HANDLE_TO_FD, &ph) < 0)
			return perror("PRIME_HANDLE_TO_FD"), -1;
		return ph.fd;
	}
}

static int map_queue(int fd, unsigned type, struct mbuf *b, unsigned *count)
{
	struct v4l2_requestbuffers rb = { .type = type, .memory = V4L2_MEMORY_MMAP };
	unsigned i;

	/* the count REQBUFS settled on */
	rb.count = 0;
	for (i = 0; i < MAXB; i++) {
		struct v4l2_plane pl[1];
		struct v4l2_buffer q = { .type = type, .memory = V4L2_MEMORY_MMAP, .index = i,
					 .m.planes = pl, .length = 1 };
		if (ioctl(fd, VIDIOC_QUERYBUF, &q) < 0)
			break;
		b[i].len = pl[0].length;
		b[i].p = mmap(NULL, pl[0].length, PROT_READ | PROT_WRITE, MAP_SHARED, fd,
			      pl[0].m.mem_offset);
		if (b[i].p == MAP_FAILED)
			return perror("mmap"), -1;
	}
	*count = i;
	(void)rb;
	return 0;
}

static struct mbuf *heap_bufs, *heap_obufs;

static int heap_alloc(struct mbuf *b, unsigned n, unsigned len, struct mbuf **where, int gem)
{
	int i;

	for (i = 0; i < (int)n; i++) {
		b[i].fd = dmabuf_alloc(gem, len);
		if (b[i].fd < 0)
			return -1;
		b[i].len = len;
		b[i].p = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, b[i].fd, 0);
		if (b[i].p == MAP_FAILED)
			return perror("mmap dmabuf"), -1;
	}
	*where = b;
	return 0;
}

static int qbuf(int fd, unsigned type, unsigned i, unsigned used, unsigned frame)
{
	struct v4l2_plane pl[1] = { { .bytesused = used } };
	struct v4l2_buffer q = { .type = type, .memory = V4L2_MEMORY_MMAP, .index = i,
				 .m.planes = pl, .length = 1 };
	if (heap_bufs && type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		q.memory = V4L2_MEMORY_DMABUF;
		pl[0].m.fd = heap_bufs[i].fd;
		pl[0].length = heap_bufs[i].len;
	}
	if (heap_obufs && type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		q.memory = V4L2_MEMORY_DMABUF;
		pl[0].m.fd = heap_obufs[i].fd;
		pl[0].length = heap_obufs[i].len;
	}
	/* 30 fps timestamps: the firmware's rate control needs them to increase */
	q.timestamp.tv_sec = frame / 30;
	q.timestamp.tv_usec = (frame % 30) * 33333;
	if (big_ts && type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		unsigned long long us = 1325987011ULL + frame * 16667ULL;
		q.timestamp.tv_sec = us / 1000000;
		q.timestamp.tv_usec = us % 1000000;
	}
	return ioctl(fd, VIDIOC_QBUF, &q);
}

static int dqbuf(int fd, unsigned type, unsigned *i, unsigned *used, unsigned *flags)
{
	struct v4l2_plane pl[1];
	struct v4l2_buffer q = { .type = type, .memory = V4L2_MEMORY_MMAP, .m.planes = pl,
				 .length = 1 };
	if (heap_bufs && type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE)
		q.memory = V4L2_MEMORY_DMABUF;
	if (heap_obufs && type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE)
		q.memory = V4L2_MEMORY_DMABUF;
	if (ioctl(fd, VIDIOC_DQBUF, &q) < 0)
		return -1;
	*i = q.index;
	*used = pl[0].bytesused;
	*flags = q.flags;
	return 0;
}

static void fill(unsigned char *y, unsigned w, unsigned h, unsigned bpl, unsigned size,
		 unsigned n)
{
	if (noise) {
		static unsigned x = 2463534242u;
		for (unsigned i = 0; i < size; i++) {
			x ^= x << 13; x ^= x >> 17; x ^= x << 5;
			y[i] = (unsigned char)x;
		}
		return;
	}
	for (unsigned yy = 0; yy < h; yy++)
		for (unsigned xx = 0; xx < w; xx++)
			y[yy * bpl + xx] = (unsigned char)(xx + yy + n * 4);
	memset(y + bpl * h, 128, size - bpl * h);
}

static int encode(int fd, int frames, const char *outpath)
{
	struct mbuf in[MAXB], out[MAXB];
	unsigned nin, nout, i, sent = 0, got = 0, bytes = 0, starts = 0, keys = 0;
	struct v4l2_format f = { .type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE };
	unsigned w, h, bpl, size, t1 = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE,
		 t2 = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
	FILE *o = outpath ? fopen(outpath, "wb") : NULL;
	int k;

	if (ioctl(fd, VIDIOC_G_FMT, &f) < 0)
		return perror("G_FMT"), 1;
	w = f.fmt.pix_mp.width; h = f.fmt.pix_mp.height;
	bpl = f.fmt.pix_mp.plane_fmt[0].bytesperline; size = f.fmt.pix_mp.plane_fmt[0].sizeimage;
	if (heap_input) {
		struct v4l2_requestbuffers rb = { .type = t1, .memory = V4L2_MEMORY_DMABUF, .count = 4 };
		if (ioctl(fd, VIDIOC_REQBUFS, &rb) < 0)
			return perror("REQBUFS OUTPUT dmabuf"), 1;
		nin = rb.count > MAXB ? MAXB : rb.count;
		if (heap_alloc(in, nin, size, &heap_bufs, gem_input))
			return 1;
		if (heap_output) {
			struct v4l2_format cf = { .type = t2 };
			struct v4l2_requestbuffers ro = { .type = t2, .memory = V4L2_MEMORY_DMABUF,
							  .count = 4 };
			if (ioctl(fd, VIDIOC_G_FMT, &cf) < 0 || ioctl(fd, VIDIOC_REQBUFS, &ro) < 0)
				return perror("REQBUFS CAPTURE dmabuf"), 1;
			nout = ro.count > MAXB ? MAXB : ro.count;
			if (heap_alloc(out, nout, cf.fmt.pix_mp.plane_fmt[0].sizeimage, &heap_obufs,
				       gem_output))
				return 1;
		} else if (map_queue(fd, t2, out, &nout))
			return 1;
	} else if (map_queue(fd, t1, in, &nin) || map_queue(fd, t2, out, &nout))
		return 1;
	printf("encode: %u input buffers (%u B), %u output buffers (%u B)\n", nin, in[0].len, nout,
	       out[0].len);
	if (hal_order) {
		fill(in[0].p, w, h, bpl, size, sent);
		if (qbuf(fd, t1, 0, size, sent) < 0)
			return perror("QBUF output"), 1;
		sent++;
		if (step(fd, VIDIOC_STREAMON, &t2, "STREAMON CAPTURE") ||
		    step(fd, VIDIOC_STREAMON, &t1, "STREAMON OUTPUT"))
			return 1;
	}
	for (i = 0; i < nout; i++)
		if (qbuf(fd, t2, i, 0, 0) < 0)
			return perror("QBUF capture"), 1;
	if (!hal_order &&
	    (step(fd, VIDIOC_STREAMON, &t1, "STREAMON OUTPUT") ||
	     step(fd, VIDIOC_STREAMON, &t2, "STREAMON CAPTURE")))
		return 1;
	for (i = hal_order; i < nin && (int)sent < frames; i++, sent++) {
		fill(in[i].p, w, h, bpl, size, sent);
		if (qbuf(fd, t1, i, size, sent) < 0)
			return perror("QBUF output"), 1;
	}
	/* up to 10 s for the bitstream: 200 waits of 50 ms */
	for (k = 0; k < 200 && got < (unsigned)frames; k++) {
		struct pollfd p = { .fd = fd,
				    .events = POLLIN | ((int)sent < frames ? POLLOUT : 0) };
		unsigned idx, used, fl;
		if (poll(&p, 1, 50) <= 0)
			continue;
		if (!dqbuf(fd, t2, &idx, &used, &fl)) {
			printf("  out %u: buffer %u, %u B, flags 0x%x\n", got, idx, used, fl);
			unsigned char *b = out[idx].p;
			for (unsigned j = 0; j + 3 < used; j++)
				if (!b[j] && !b[j + 1] && b[j + 2] == 1)
					starts++;
			if (fl & V4L2_BUF_FLAG_KEYFRAME)
				keys++;
			bytes += used;
			if (o)
				fwrite(b, 1, used, o);
			got++;
			qbuf(fd, t2, idx, 0, 0);
		}
		if ((int)sent < frames && !dqbuf(fd, t1, &idx, &used, &fl)) {
			fill(in[idx].p, w, h, bpl, size, sent);
			qbuf(fd, t1, idx, size, sent);
			sent++;
		}
	}
	printf("encoded: %u frames in, %u buffers out, %u bytes, %u start codes, %u key frames\n",
	       sent, got, bytes, starts, keys);
	if (o)
		fclose(o);
	step(fd, VIDIOC_STREAMOFF, &t1, "STREAMOFF OUTPUT");
	step(fd, VIDIOC_STREAMOFF, &t2, "STREAMOFF CAPTURE");
	close(fd);
	return got ? 0 : 1;
}

static int find_encoder(char *path, size_t n)
{
	glob_t g;
	size_t i;
	int found = -1;

	if (glob("/dev/video*", 0, NULL, &g))
		return -1;
	for (i = 0; i < g.gl_pathc && found < 0; i++) {
		struct v4l2_capability cap;
		int fd = open(g.gl_pathv[i], O_RDWR);
		if (fd < 0)
			continue;
		if (!ioctl(fd, VIDIOC_QUERYCAP, &cap) && strstr((char *)cap.card, "encoder")) {
			snprintf(path, n, "%s", g.gl_pathv[i]);
			printf("encoder: %s (%s, driver %s)\n", path, cap.card, cap.driver);
			found = 0;
		}
		close(fd);
	}
	globfree(&g);
	return found;
}

int main(int argc, char **argv)
{
	char dev[64] = "";
	unsigned w = 720, h = 1280, bps = 20000000;
	int mem = V4L2_MEMORY_DMABUF, vbr = 1, o, fd, frames = 0;
	const char *outpath = NULL;
	int profile = -1, level = -1, header = -1, crop = 0, extras = 0, fps = 60;
	unsigned bsize = 1024 * 1024;
	int late = 0;
	struct v4l2_format f;
	struct v4l2_requestbuffers rb;

	setvbuf(stdout, NULL, _IONBF, 0);
	while ((o = getopt(argc, argv, "d:w:h:m:r:b:n:o:p:l:i:OH:SXTf:z:c:LR")) != -1) {
		switch (o) {
		case 'd': snprintf(dev, sizeof(dev), "%s", optarg); break;
		case 'w': w = atoi(optarg); break;
		case 'h': h = atoi(optarg); break;
		case 'm': mem = strcmp(optarg, "mmap") ? V4L2_MEMORY_DMABUF : V4L2_MEMORY_MMAP; break;
		case 'r': vbr = !strcmp(optarg, "vbr"); break;
		case 'b': bps = atoi(optarg); break;
		case 'n': frames = atoi(optarg); break;
		case 'o': outpath = optarg; break;
		case 'p': profile = atoi(optarg); break;
		case 'l': level = atoi(optarg); break;
		case 'i':
			gem_input = !strcmp(optarg, "gem");
			heap_input = gem_input || !strcmp(optarg, "heap");
			break;
		case 'c':
			gem_output = !strcmp(optarg, "gem");
			heap_output = gem_output || !strcmp(optarg, "heap");
			break;
		case 'O': hal_order = 1; break;
		case 'S': crop = 1; break;
		case 'X': extras = 1; break;
		case 'L': late = 1; break;
		case 'R': noise = 1; break;
		case 'T': big_ts = 1; break;
		case 'f': fps = atoi(optarg); break;
		case 'z': bsize = strtoul(optarg, NULL, 0); break;
		case 'H': header = atoi(optarg); break;
		default: return 2;
		}
	}
	if (!dev[0] && find_encoder(dev, sizeof(dev)))
		return printf("no encoder found\n"), 1;
	fd = open(dev, O_RDWR | O_NONBLOCK);
	if (fd < 0)
		return perror(dev), 1;
	printf("%ux%u, %s, %s %u bps\n", w, h, mem == V4L2_MEMORY_MMAP ? "mmap" : "dmabuf",
	       vbr ? "VBR" : "CBR", bps);

	set_ctrl(fd, V4L2_CID_MPEG_VIDEO_BITRATE_MODE,
		 vbr ? V4L2_MPEG_VIDEO_BITRATE_MODE_VBR : V4L2_MPEG_VIDEO_BITRATE_MODE_CBR,
		 "S_EXT_CTRLS bitrate mode");
	set_ctrl(fd, V4L2_CID_MPEG_VIDEO_BITRATE, bps, "S_EXT_CTRLS bitrate");
	if (vbr)
		set_ctrl(fd, V4L2_CID_MPEG_VIDEO_BITRATE_PEAK, bps * 2, "S_EXT_CTRLS peak bitrate");

	if (profile >= 0 && !late)
		set_ctrl(fd, V4L2_CID_MPEG_VIDEO_H264_PROFILE, profile, "S_EXT_CTRLS H.264 profile");
	if (level >= 0 && !late)
		set_ctrl(fd, V4L2_CID_MPEG_VIDEO_H264_LEVEL, level, "S_EXT_CTRLS H.264 level");
	if (header >= 0 && !late)
		set_ctrl(fd, V4L2_CID_MPEG_VIDEO_HEADER_MODE, header, "S_EXT_CTRLS header mode");

	memset(&f, 0, sizeof(f));
	f.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
	f.fmt.pix_mp.width = w;
	f.fmt.pix_mp.height = h;
	f.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_H264;
	f.fmt.pix_mp.num_planes = 1;
	f.fmt.pix_mp.plane_fmt[0].sizeimage = bsize;
	if (!step(fd, VIDIOC_S_FMT, &f, "S_FMT CAPTURE H264"))
		printf("  -> %ux%u sizeimage %u\n", f.fmt.pix_mp.width, f.fmt.pix_mp.height,
		       f.fmt.pix_mp.plane_fmt[0].sizeimage);

	memset(&f, 0, sizeof(f));
	f.type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
	f.fmt.pix_mp.width = w;
	f.fmt.pix_mp.height = h;
	f.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_NV12M;
	f.fmt.pix_mp.num_planes = 2;
	step(fd, VIDIOC_S_FMT, &f, "S_FMT OUTPUT NV12M (expected to fail)");
	if (f.fmt.pix_mp.pixelformat != V4L2_PIX_FMT_NV12M)
		printf("  -> driver chose %.4s\n", (char *)&f.fmt.pix_mp.pixelformat);
	memset(&f, 0, sizeof(f));
	f.type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
	f.fmt.pix_mp.width = w;
	f.fmt.pix_mp.height = h;
	f.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_NV12;
	f.fmt.pix_mp.num_planes = 1;
	if (!step(fd, VIDIOC_S_FMT, &f, "S_FMT OUTPUT NV12"))
		printf("  -> %.4s %ux%u planes %u bpl %u sizeimage %u\n",
		       (char *)&f.fmt.pix_mp.pixelformat, f.fmt.pix_mp.width, f.fmt.pix_mp.height,
		       f.fmt.pix_mp.num_planes, f.fmt.pix_mp.plane_fmt[0].bytesperline,
		       f.fmt.pix_mp.plane_fmt[0].sizeimage);

	if (crop) {
		struct v4l2_selection sel = { .type = V4L2_BUF_TYPE_VIDEO_OUTPUT,
					      .target = V4L2_SEL_TGT_CROP,
					      .r = { 0, 0, w, h } };
		if (!step(fd, VIDIOC_S_SELECTION, &sel, "S_SELECTION OUTPUT crop"))
			printf("  -> %ux%u at %d,%d\n", sel.r.width, sel.r.height, sel.r.left,
			       sel.r.top);
	}

	memset(&rb, 0, sizeof(rb));
	rb.type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
	rb.memory = mem;
	rb.count = 2;
	if (!step(fd, VIDIOC_REQBUFS, &rb, "REQBUFS OUTPUT 2"))
		printf("  -> count %u\n", rb.count);

	memset(&rb, 0, sizeof(rb));
	rb.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
	rb.memory = V4L2_MEMORY_MMAP;
	rb.count = 4;
	if (!step(fd, VIDIOC_REQBUFS, &rb, "REQBUFS CAPTURE 4 (mmap)"))
		printf("  -> count %u\n", rb.count);
	if (late) {
		if (profile >= 0)
			set_ctrl(fd, V4L2_CID_MPEG_VIDEO_H264_PROFILE, profile,
				 "S_EXT_CTRLS H.264 profile (late)");
		if (level >= 0)
			set_ctrl(fd, V4L2_CID_MPEG_VIDEO_H264_LEVEL, level,
				 "S_EXT_CTRLS H.264 level (late)");
		if (header >= 0)
			set_ctrl(fd, V4L2_CID_MPEG_VIDEO_HEADER_MODE, header,
				 "S_EXT_CTRLS header mode (late)");
	}
	if (extras) {
		struct v4l2_streamparm sp = { .type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE };
		set_ctrl(fd, V4L2_CID_MPEG_VIDEO_FRAME_RC_ENABLE, 1, "S_EXT_CTRLS frame RC");
		set_ctrl(fd, V4L2_CID_MPEG_VIDEO_MB_RC_ENABLE, 1, "S_EXT_CTRLS MB RC");
		set_ctrl(fd, V4L2_CID_MPEG_VIDEO_GOP_SIZE, 0, "S_EXT_CTRLS GOP 0");
		set_ctrl(fd, V4L2_CID_MPEG_VIDEO_B_FRAMES, 0, "S_EXT_CTRLS B frames 0");
		set_ctrl(fd, V4L2_CID_MPEG_VIDEO_H264_MAX_QP, 51, "S_EXT_CTRLS max QP 51");
		sp.parm.output.timeperframe.numerator = 1;
		sp.parm.output.timeperframe.denominator = fps;
		step(fd, VIDIOC_S_PARM, &sp, "S_PARM");
	}
	if (frames > 0 && (mem == V4L2_MEMORY_MMAP || heap_input))
		return encode(fd, frames, outpath);
	close(fd);
	return 0;
}
