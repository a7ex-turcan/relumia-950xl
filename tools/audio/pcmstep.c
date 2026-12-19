// SPDX-License-Identifier: GPL-2.0
/*
 * pcmstep: play a 48 kHz 16-bit stereo WAV one ALSA step at a time (#14), to find which step a
 * fault comes from. Each step is announced on stdout and in the kernel log ("pcmstep: ..."), then
 * pcmstep waits, so the line reaches a kernel log stream before the next step runs:
 *   open     hw_params and sw_params (the back ends' and the amplifier's hw_params)
 *   prepare  the back ends' prepare (q6afe port start, q6adm COPP), then the front end's
 *            (q6asm memory map, stream open)
 *   fill     the whole buffer, the stream not started (its start threshold is above the buffer)
 *   start    the trigger: the front end runs its stream and hands the DSP the first periods
 *   rest     the rest of the file
 *   pcmstep <card> <device> <file.wav> [pause s] [last step: open|prepare|fill|start|rest]
 *           [period frames, default 1024] [periods, default 4]
 */
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <tinyalsa/asoundlib.h>

static int pause_s = 3;

static void mark(const char *fmt, ...)
{
	char buf[200];
	va_list ap;
	int fd;

	va_start(ap, fmt);
	vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	printf("%s\n", buf);
	fflush(stdout);
	fd = open("/dev/kmsg", O_WRONLY);
	if (fd >= 0) {
		dprintf(fd, "pcmstep: %s\n", buf);
		close(fd);
	}
	sleep(pause_s);
}

int main(int argc, char **argv)
{
	struct pcm_config cfg = {
		.channels = 2, .rate = 48000, .format = PCM_FORMAT_S16_LE,
		.period_size = 1024, .period_count = 4,
	};
	const char *last = "rest";
	unsigned int card, device, bytes;
	char *buf;
	struct pcm *pcm;
	FILE *f;
	size_t n;

	if (argc < 4) {
		fprintf(stderr, "usage: pcmstep <card> <device> <file.wav> [pause s] [open|prepare|fill|start|rest] [period frames] [periods]\n");
		return 2;
	}
	card = atoi(argv[1]);
	device = atoi(argv[2]);
	if (argc > 4)
		pause_s = atoi(argv[4]);
	if (argc > 5)
		last = argv[5];
	if (argc > 6)
		cfg.period_size = atoi(argv[6]);
	if (argc > 7)
		cfg.period_count = atoi(argv[7]);
	cfg.start_threshold = 2 * cfg.period_size * cfg.period_count;

	f = fopen(argv[3], "rb");
	if (!f || fseek(f, 44, SEEK_SET)) {	/* a plain 44-byte RIFF header */
		perror(argv[3]);
		return 1;
	}
	bytes = cfg.period_size * 4;	/* 2 channels x 16 bit */
	buf = calloc(1, bytes);

	mark("open card %u device %u", card, device);
	pcm = pcm_open(card, device, PCM_OUT, &cfg);
	if (!pcm || !pcm_is_ready(pcm)) {
		mark("open failed: %s", pcm ? pcm_get_error(pcm) : "no memory");
		return 1;
	}
	mark("opened");
	if (!strcmp(last, "open"))
		goto out;

	mark("prepare");
	if (pcm_prepare(pcm)) {
		mark("prepare failed: %s", pcm_get_error(pcm));
		goto out;
	}
	mark("prepared");
	if (!strcmp(last, "prepare"))
		goto out;

	mark("fill");
	for (unsigned int i = 0; i < cfg.period_count; i++) {
		n = fread(buf, 1, bytes, f);
		if (n < bytes)
			memset(buf + n, 0, bytes - n);
		if (pcm_writei(pcm, buf, cfg.period_size) < 0) {
			mark("fill %u failed: %s", i, pcm_get_error(pcm));
			goto out;
		}
	}
	mark("filled");
	if (!strcmp(last, "fill"))
		goto out;

	mark("start");
	if (pcm_start(pcm)) {
		mark("start failed: %s", pcm_get_error(pcm));
		goto out;
	}
	mark("started");
	if (!strcmp(last, "start"))
		goto out;

	mark("rest");
	while ((n = fread(buf, 1, bytes, f)) > 0) {
		if (n < bytes)
			memset(buf + n, 0, bytes - n);
		if (pcm_writei(pcm, buf, cfg.period_size) < 0) {
			mark("write failed: %s", pcm_get_error(pcm));
			goto out;
		}
	}
	mark("done");
out:
	pcm_close(pcm);
	mark("closed");
	return 0;
}
