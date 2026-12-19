// SPDX-License-Identifier: GPL-2.0-only
/*
 * klogsync: copy the kernel's log to a file record by record, each write synchronous, so the
 * last lines before a hard reset are on the storage (the SD card) and not lost in the page cache
 * or on the USB network link. RAM does not survive this phone's resets (no pstore).
 *
 *   klogsync <file> [all]     from now on (or the whole buffer with "all"); runs until killed
 *
 * The file is opened O_APPEND|O_SYNC: every record reaches the card before the next is read.
 * A line is "<seconds since boot> <the record's text>".
 *
 * Build (static, aarch64; needs libc6-dev-arm64-cross in the builder):
 *   aarch64-linux-gnu-gcc -O2 -static -o klogsync klogsync.c
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int main(int argc, char **argv)
{
	char rec[8192], line[8400];
	int in, out;

	if (argc < 2) {
		fprintf(stderr, "usage: klogsync <file> [all]\n");
		return 2;
	}
	in = open("/dev/kmsg", O_RDONLY);
	if (in < 0) {
		perror("/dev/kmsg");
		return 1;
	}
	if (argc < 3 || strcmp(argv[2], "all"))
		lseek(in, 0, SEEK_END);
	out = open(argv[1], O_WRONLY | O_CREAT | O_APPEND | O_SYNC, 0644);
	if (out < 0) {
		perror(argv[1]);
		return 1;
	}
	for (;;) {
		ssize_t n = read(in, rec, sizeof(rec) - 1);
		unsigned long long usec = 0;
		char *text, *end;
		int len;

		if (n < 0) {
			if (errno == EPIPE || errno == EINTR)
				continue;	/* records overwritten before we read them */
			perror("read");
			return 1;
		}
		rec[n] = 0;
		/* "<prio>,<seq>,<usec>,<flags>;<text>\n" */
		text = strchr(rec, ';');
		if (!text)
			continue;
		sscanf(rec, "%*u,%*u,%llu", &usec);
		text++;
		end = strchr(text, '\n');
		if (end)
			*end = 0;
		len = snprintf(line, sizeof(line), "%llu.%06llu %s\n", usec / 1000000, usec % 1000000, text);
		if (write(out, line, len) != len) {
			perror("write");
			return 1;
		}
	}
}
