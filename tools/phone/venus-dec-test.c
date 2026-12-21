/*
 * Minimal V4L2 M2M stateful hardware video decoder test for Qualcomm Venus (MSM8994).
 *
 * Usage:
 *   venus-dec-test [-d /dev/video0] [-c h264|hevc|vp8] [stream_file]
 *
 * Without stream_file: enumerates device capabilities, OUTPUT/CAPTURE formats, and frame sizes.
 * With stream_file: feeds Annex-B (H.264/HEVC) or IVF (VP8) access units to the decoder,
 * handles V4L2_EVENT_SOURCE_CHANGE, drains via V4L2_DEC_CMD_STOP, verifies decoded NV12
 * pixels (non-zero count, luma min/max/mean, FNV-1a checksum), and reports decode FPS.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <linux/videodev2.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define MAX_BUFS 16
#define MAX_PLANES 2

struct buf_info {
	void *ptr[MAX_PLANES];
	size_t len[MAX_PLANES];
	int nplanes;
};

static int xioctl(int fd, unsigned long req, void *arg)
{
	int r;
	do {
		r = ioctl(fd, req, arg);
	} while (r == -1 && errno == EINTR);
	return r;
}

static double now_sec(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static void fourcc_str(uint32_t f, char out[5])
{
	out[0] = (char)(f & 0xff);
	out[1] = (char)((f >> 8) & 0xff);
	out[2] = (char)((f >> 16) & 0xff);
	out[3] = (char)((f >> 24) & 0xff);
	out[4] = '\0';
}

static void enum_formats(int fd, uint32_t type, const char *label)
{
	struct v4l2_fmtdesc fm = {0};
	fm.type = type;
	printf("  %s formats:\n", label);
	while (xioctl(fd, VIDIOC_ENUM_FMT, &fm) == 0) {
		char cc[5];
		fourcc_str(fm.pixelformat, cc);
		printf("    [%u] %s (%s) flags=%#x", fm.index, cc, fm.description, fm.flags);
		struct v4l2_frmsizeenum fs = {0};
		fs.pixel_format = fm.pixelformat;
		if (xioctl(fd, VIDIOC_ENUM_FRAMESIZES, &fs) == 0) {
			if (fs.type == V4L2_FRMSIZE_TYPE_STEPWISE || fs.type == V4L2_FRMSIZE_TYPE_CONTINUOUS) {
				printf("  [%ux%u..%ux%u step %ux%u]",
				       fs.stepwise.min_width, fs.stepwise.min_height,
				       fs.stepwise.max_width, fs.stepwise.max_height,
				       fs.stepwise.step_width, fs.stepwise.step_height);
			} else if (fs.type == V4L2_FRMSIZE_TYPE_DISCRETE) {
				printf("  [%ux%u]", fs.discrete.width, fs.discrete.height);
			}
		}
		printf("\n");
		fm.index++;
	}
}

struct chunk {
	const uint8_t *data;
	size_t size;
};

/* Split Annex-B H.264/HEVC stream into chunks of ~1 AU (or NAL groups) */
static size_t split_annexb(const uint8_t *buf, size_t len, int is_hevc,
			   struct chunk **out_chunks)
{
	size_t cap = 256, n = 0;
	struct chunk *ch = calloc(cap, sizeof(*ch));
	size_t starts[65536];
	size_t nstarts = 0;

	for (size_t i = 0; i + 3 < len; i++) {
		if (buf[i] == 0 && buf[i+1] == 0 &&
		    (buf[i+2] == 1 || (buf[i+2] == 0 && i + 3 < len && buf[i+3] == 1))) {
			if (nstarts < 65536)
				starts[nstarts++] = i;
			i += (buf[i+2] == 1) ? 2 : 3;
		}
	}
	if (nstarts == 0) {
		ch[0].data = buf;
		ch[0].size = len;
		*out_chunks = ch;
		return 1;
	}

	/* Group parameter sets (SPS/PPS/VPS/SEI) with the following VCL NAL */
	size_t cur_start = starts[0];
	int have_vcl = 0;
	for (size_t k = 0; k < nstarts; k++) {
		size_t s = starts[k];
		size_t hdr = s + ((buf[s+2] == 1) ? 3 : 4);
		if (hdr >= len)
			break;
		int is_vcl = 0;
		if (!is_hevc) {
			uint8_t nt = buf[hdr] & 0x1f;
			is_vcl = (nt >= 1 && nt <= 5);
		} else {
			uint8_t nt = (buf[hdr] >> 1) & 0x3f;
			is_vcl = (nt <= 31);
		}
		if (have_vcl && k > 0) {
			/* Flush previous AU */
			if (n == cap) {
				cap *= 2;
				ch = realloc(ch, cap * sizeof(*ch));
			}
			ch[n].data = buf + cur_start;
			ch[n].size = s - cur_start;
			n++;
			cur_start = s;
			have_vcl = 0;
		}
		if (is_vcl)
			have_vcl = 1;
	}
	if (cur_start < len) {
		if (n == cap) {
			cap *= 2;
			ch = realloc(ch, cap * sizeof(*ch));
		}
		ch[n].data = buf + cur_start;
		ch[n].size = len - cur_start;
		n++;
	}
	*out_chunks = ch;
	return n;
}

/* Split IVF VP8 file into individual frame chunks */
static size_t split_ivf(const uint8_t *buf, size_t len, struct chunk **out_chunks)
{
	if (len < 32 || memcmp(buf, "DKIF", 4) != 0)
		return 0;
	size_t cap = 256, n = 0;
	struct chunk *ch = calloc(cap, sizeof(*ch));
	size_t pos = 32;
	while (pos + 12 <= len) {
		uint32_t fsz = (uint32_t)buf[pos] | ((uint32_t)buf[pos+1] << 8) |
			       ((uint32_t)buf[pos+2] << 16) | ((uint32_t)buf[pos+3] << 24);
		pos += 12;
		if (pos + fsz > len)
			break;
		if (n == cap) {
			cap *= 2;
			ch = realloc(ch, cap * sizeof(*ch));
		}
		ch[n].data = buf + pos;
		ch[n].size = fsz;
		n++;
		pos += fsz;
	}
	*out_chunks = ch;
	return n;
}

static int setup_capture(int fd, struct buf_info *cap_bufs, int *cap_count,
			 uint32_t *out_w, uint32_t *out_h, uint32_t *out_stride,
			 uint32_t *out_pixfmt)
{
	struct v4l2_format fmt = {0};
	fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
	if (xioctl(fd, VIDIOC_G_FMT, &fmt) < 0) {
		perror("VIDIOC_G_FMT capture");
		return -1;
	}
	/* Prefer NV12 if driver supports it */
	char cc[5];
	fourcc_str(fmt.fmt.pix_mp.pixelformat, cc);
	*out_w = fmt.fmt.pix_mp.width;
	*out_h = fmt.fmt.pix_mp.height;
	*out_stride = fmt.fmt.pix_mp.plane_fmt[0].bytesperline;
	*out_pixfmt = fmt.fmt.pix_mp.pixelformat;
	printf("CAPTURE G_FMT: %ux%u %s planes=%u stride=%u sizeimage=%u\n",
	       *out_w, *out_h, cc, fmt.fmt.pix_mp.num_planes,
	       *out_stride, fmt.fmt.pix_mp.plane_fmt[0].sizeimage);

	struct v4l2_control ctrl = { .id = V4L2_CID_MIN_BUFFERS_FOR_CAPTURE };
	int min_bufs = 6;
	if (xioctl(fd, VIDIOC_G_CTRL, &ctrl) == 0 && ctrl.value > 0)
		min_bufs = ctrl.value + 2;
	if (min_bufs > MAX_BUFS)
		min_bufs = MAX_BUFS;

	struct v4l2_requestbuffers req = {0};
	req.count = min_bufs;
	req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
	req.memory = V4L2_MEMORY_MMAP;
	if (xioctl(fd, VIDIOC_REQBUFS, &req) < 0) {
		perror("VIDIOC_REQBUFS capture");
		return -1;
	}
	*cap_count = (int)req.count;
	printf("CAPTURE REQBUFS: got %d buffers (min_req=%d)\n", *cap_count, min_bufs);

	for (int i = 0; i < *cap_count; i++) {
		struct v4l2_plane planes[MAX_PLANES] = {0};
		struct v4l2_buffer b = {0};
		b.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
		b.memory = V4L2_MEMORY_MMAP;
		b.index = i;
		b.length = fmt.fmt.pix_mp.num_planes;
		b.m.planes = planes;
		if (xioctl(fd, VIDIOC_QUERYBUF, &b) < 0) {
			perror("VIDIOC_QUERYBUF capture");
			return -1;
		}
		cap_bufs[i].nplanes = b.length;
		for (unsigned p = 0; p < b.length; p++) {
			cap_bufs[i].len[p] = planes[p].length;
			cap_bufs[i].ptr[p] = mmap(NULL, planes[p].length,
						  PROT_READ | PROT_WRITE, MAP_SHARED,
						  fd, planes[p].m.mem_offset);
			if (cap_bufs[i].ptr[p] == MAP_FAILED) {
				perror("mmap capture");
				return -1;
			}
		}
		if (xioctl(fd, VIDIOC_QBUF, &b) < 0) {
			perror("VIDIOC_QBUF capture");
			return -1;
		}
	}

	uint32_t type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
	if (xioctl(fd, VIDIOC_STREAMON, &type) < 0) {
		perror("VIDIOC_STREAMON capture");
		return -1;
	}
	return 0;
}

int main(int argc, char **argv)
{
	const char *dev = "/dev/video0";
	const char *codec = "h264";
	const char *infile = NULL;

	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "-d") && i + 1 < argc)
			dev = argv[++i];
		else if (!strcmp(argv[i], "-c") && i + 1 < argc)
			codec = argv[++i];
		else
			infile = argv[i];
	}

	int fd = open(dev, O_RDWR | O_NONBLOCK);
	if (fd < 0) {
		perror(dev);
		return 1;
	}

	struct v4l2_capability cap = {0};
	if (xioctl(fd, VIDIOC_QUERYCAP, &cap) < 0) {
		perror("VIDIOC_QUERYCAP");
		close(fd);
		return 1;
	}
	printf("Device %s: driver=%s card=%s bus=%s caps=%#x\n",
	       dev, cap.driver, cap.card, cap.bus_info, cap.device_caps);
	enum_formats(fd, V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE, "OUTPUT");
	enum_formats(fd, V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE, "CAPTURE");

	if (!infile) {
		close(fd);
		return 0;
	}

	uint32_t pixfmt = V4L2_PIX_FMT_H264;
	int is_hevc = 0, is_vp8 = 0;
	if (!strcmp(codec, "hevc") || !strcmp(codec, "h265")) {
		pixfmt = V4L2_PIX_FMT_HEVC;
		is_hevc = 1;
	} else if (!strcmp(codec, "vp8")) {
		pixfmt = V4L2_PIX_FMT_VP8;
		is_vp8 = 1;
	}

	/* Load input file */
	FILE *fp = fopen(infile, "rb");
	if (!fp) {
		perror(infile);
		close(fd);
		return 1;
	}
	fseek(fp, 0, SEEK_END);
	size_t fsize = (size_t)ftell(fp);
	fseek(fp, 0, SEEK_SET);
	uint8_t *fbuf = malloc(fsize);
	if (!fbuf || fread(fbuf, 1, fsize, fp) != fsize) {
		fprintf(stderr, "failed reading %s\n", infile);
		fclose(fp);
		close(fd);
		return 1;
	}
	fclose(fp);

	struct chunk *chunks = NULL;
	size_t nchunks = is_vp8 ? split_ivf(fbuf, fsize, &chunks)
				: split_annexb(fbuf, fsize, is_hevc, &chunks);
	printf("Loaded %s: %zu bytes, %zu chunks (%s)\n", infile, fsize, nchunks, codec);
	if (nchunks == 0) {
		fprintf(stderr, "no chunks parsed\n");
		close(fd);
		return 1;
	}

	/* Subscribe to SOURCE_CHANGE and EOS events */
	struct v4l2_event_subscription sub = {0};
	sub.type = V4L2_EVENT_SOURCE_CHANGE;
	xioctl(fd, VIDIOC_SUBSCRIBE_EVENT, &sub);
	sub.type = V4L2_EVENT_EOS;
	xioctl(fd, VIDIOC_SUBSCRIBE_EVENT, &sub);

	/* Set OUTPUT format */
	struct v4l2_format ofmt = {0};
	ofmt.type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
	ofmt.fmt.pix_mp.pixelformat = pixfmt;
	ofmt.fmt.pix_mp.width = 1920;
	ofmt.fmt.pix_mp.height = 1080;
	ofmt.fmt.pix_mp.num_planes = 1;
	ofmt.fmt.pix_mp.plane_fmt[0].sizeimage = 1024 * 1024;
	if (xioctl(fd, VIDIOC_S_FMT, &ofmt) < 0) {
		perror("VIDIOC_S_FMT output");
		close(fd);
		return 1;
	}

	/* Request & mmap OUTPUT buffers */
	struct v4l2_requestbuffers oreq = {0};
	oreq.count = 6;
	oreq.type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
	oreq.memory = V4L2_MEMORY_MMAP;
	if (xioctl(fd, VIDIOC_REQBUFS, &oreq) < 0) {
		perror("VIDIOC_REQBUFS output");
		close(fd);
		return 1;
	}
	int out_count = (int)oreq.count;
	struct buf_info out_bufs[MAX_BUFS] = {0};
	for (int i = 0; i < out_count; i++) {
		struct v4l2_plane pl = {0};
		struct v4l2_buffer b = {0};
		b.type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
		b.memory = V4L2_MEMORY_MMAP;
		b.index = i;
		b.length = 1;
		b.m.planes = &pl;
		if (xioctl(fd, VIDIOC_QUERYBUF, &b) < 0) {
			perror("VIDIOC_QUERYBUF output");
			close(fd);
			return 1;
		}
		out_bufs[i].nplanes = 1;
		out_bufs[i].len[0] = pl.length;
		out_bufs[i].ptr[0] = mmap(NULL, pl.length, PROT_READ | PROT_WRITE,
					  MAP_SHARED, fd, pl.m.mem_offset);
		if (out_bufs[i].ptr[0] == MAP_FAILED) {
			perror("mmap output");
			close(fd);
			return 1;
		}
	}

	/* Queue initial OUTPUT chunks before STREAMON */
	size_t next_chunk = 0;
	int out_queued = 0;
	for (int i = 0; i < out_count && next_chunk < nchunks; i++) {
		size_t sz = chunks[next_chunk].size;
		if (sz > out_bufs[i].len[0])
			sz = out_bufs[i].len[0];
		memcpy(out_bufs[i].ptr[0], chunks[next_chunk].data, sz);
		struct v4l2_plane pl = {0};
		pl.bytesused = (uint32_t)sz;
		struct v4l2_buffer b = {0};
		b.type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
		b.memory = V4L2_MEMORY_MMAP;
		b.index = i;
		b.length = 1;
		b.m.planes = &pl;
		b.timestamp.tv_sec = (long)(next_chunk / 30);
		b.timestamp.tv_usec = (long)((next_chunk % 30) * 33333);
		if (xioctl(fd, VIDIOC_QBUF, &b) < 0) {
			perror("VIDIOC_QBUF output init");
			close(fd);
			return 1;
		}
		next_chunk++;
		out_queued++;
	}

	double t0 = now_sec();
	uint32_t otype = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
	if (xioctl(fd, VIDIOC_STREAMON, &otype) < 0) {
		perror("VIDIOC_STREAMON output");
		close(fd);
		return 1;
	}

	struct buf_info cap_bufs[MAX_BUFS] = {0};
	int cap_count = 0, cap_ready = 0, eos_sent = 0, done = 0;
	uint32_t dec_w = 0, dec_h = 0, dec_stride = 0, dec_fmt = 0;
	int frames_decoded = 0;
	uint64_t hash = 14695981039346656037ULL;
	uint64_t total_nonzero = 0;
	uint64_t y_sum = 0;
	uint64_t y_cnt = 0;
	int y_min = 255, y_max = 0;

	if (next_chunk >= nchunks && !eos_sent) {
		/* Will send STOP once source change completes or right away */
	}

	int idle_polls = 0;
	while (!done && idle_polls < 50) {
		struct pollfd pfd = { .fd = fd, .events = POLLIN | POLLOUT | POLLPRI };
		int pr = poll(&pfd, 1, 200);
		if (pr < 0) {
			if (errno == EINTR) continue;
			perror("poll");
			break;
		}
		if (pr == 0) {
			idle_polls++;
			if (cap_ready && next_chunk >= nchunks && !eos_sent) {
				struct v4l2_decoder_cmd cmd = { .cmd = V4L2_DEC_CMD_STOP };
				xioctl(fd, VIDIOC_DECODER_CMD, &cmd);
				eos_sent = 1;
			}
			continue;
		}
		idle_polls = 0;

		if (pfd.revents & POLLPRI) {
			struct v4l2_event ev = {0};
			while (xioctl(fd, VIDIOC_DQEVENT, &ev) == 0) {
				if (ev.type == V4L2_EVENT_SOURCE_CHANGE) {
					printf("EVENT: SOURCE_CHANGE (changes=%#x)\n",
					       ev.u.src_change.changes);
					if (!cap_ready) {
						if (setup_capture(fd, cap_bufs, &cap_count,
								  &dec_w, &dec_h, &dec_stride, &dec_fmt) < 0) {
							done = 1;
							break;
						}
						cap_ready = 1;
						if (next_chunk >= nchunks && !eos_sent) {
							struct v4l2_decoder_cmd cmd = { .cmd = V4L2_DEC_CMD_STOP };
							xioctl(fd, VIDIOC_DECODER_CMD, &cmd);
							eos_sent = 1;
						}
					}
				} else if (ev.type == V4L2_EVENT_EOS) {
					printf("EVENT: EOS\n");
					done = 1;
				}
			}
		}

		if (pfd.revents & POLLOUT) {
			while (1) {
				struct v4l2_plane pl = {0};
				struct v4l2_buffer b = {0};
				b.type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
				b.memory = V4L2_MEMORY_MMAP;
				b.length = 1;
				b.m.planes = &pl;
				if (xioctl(fd, VIDIOC_DQBUF, &b) < 0)
					break;
				out_queued--;
				if (next_chunk < nchunks) {
					size_t sz = chunks[next_chunk].size;
					if (sz > out_bufs[b.index].len[0])
						sz = out_bufs[b.index].len[0];
					memcpy(out_bufs[b.index].ptr[0], chunks[next_chunk].data, sz);
					pl.bytesused = (uint32_t)sz;
					b.timestamp.tv_sec = (long)(next_chunk / 30);
					b.timestamp.tv_usec = (long)((next_chunk % 30) * 33333);
					if (xioctl(fd, VIDIOC_QBUF, &b) == 0) {
						next_chunk++;
						out_queued++;
					}
				} else if (!eos_sent && cap_ready) {
					struct v4l2_decoder_cmd cmd = { .cmd = V4L2_DEC_CMD_STOP };
					xioctl(fd, VIDIOC_DECODER_CMD, &cmd);
					eos_sent = 1;
				}
			}
		}

		if (cap_ready && (pfd.revents & POLLIN)) {
			while (1) {
				struct v4l2_plane planes[MAX_PLANES] = {0};
				struct v4l2_buffer b = {0};
				b.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
				b.memory = V4L2_MEMORY_MMAP;
				b.length = cap_bufs[0].nplanes;
				b.m.planes = planes;
				if (xioctl(fd, VIDIOC_DQBUF, &b) < 0)
					break;
				uint32_t used = planes[0].bytesused;
				if (used > 0) {
					frames_decoded++;
					/* Sample luma plane on frames 1, mid, last for verification */
					if (frames_decoded <= 3 || (frames_decoded % 15) == 0) {
						const uint8_t *y = (const uint8_t *)cap_bufs[b.index].ptr[0];
						uint32_t rows = dec_h;
						uint32_t stride = dec_stride ? dec_stride : dec_w;
						for (uint32_t r = 0; r < rows && (r * stride + dec_w) <= used; r += 8) {
							for (uint32_t c = 0; c < dec_w; c += 8) {
								uint8_t v = y[r * stride + c];
								if (v) total_nonzero++;
								if (v < y_min) y_min = v;
								if (v > y_max) y_max = v;
								y_sum += v;
								y_cnt++;
								hash ^= v;
								hash *= 1099511628211ULL;
							}
						}
					}
				}
				if (b.flags & V4L2_BUF_FLAG_LAST) {
					done = 1;
					break;
				}
				if (xioctl(fd, VIDIOC_QBUF, &b) < 0)
					break;
			}
		}
	}

	double dt = now_sec() - t0;
	printf("RESULT: decoded=%d frames (%ux%u) in %.3f s (%.1f fps), sampled_y=%llu nonzero=%llu min=%d max=%d mean=%.1f hash=%016llx\n",
	       frames_decoded, dec_w, dec_h, dt, dt > 0 ? frames_decoded / dt : 0.0,
	       (unsigned long long)y_cnt, (unsigned long long)total_nonzero,
	       y_cnt ? y_min : 0, y_cnt ? y_max : 0,
	       y_cnt ? (double)y_sum / (double)y_cnt : 0.0,
	       (unsigned long long)hash);

	uint32_t ctype = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
	if (cap_ready)
		xioctl(fd, VIDIOC_STREAMOFF, &ctype);
	xioctl(fd, VIDIOC_STREAMOFF, &otype);
	close(fd);
	free(chunks);
	free(fbuf);
	return frames_decoded > 0 ? 0 : 2;
}
