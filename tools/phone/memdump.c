// SPDX-License-Identifier: GPL-2.0-only
/*
 * memdump: copy a window of physical address space to stdout through an mmap of /dev/mem, with
 * aligned 32-bit reads only (device memory and on-chip SRAM such as IMEM). `dd` on /dev/mem
 * goes through the kernel's linear map, which does not cover MMIO.
 *
 *   memdump <phys> <bytes> > out.bin       phys and bytes multiples of 4; hex with 0x
 *
 * Only for addresses known to be readable from the normal world: a read of a TrustZone-protected
 * register (an XPU, the SMMUs' global space, the SLIMbus BAM) resets this phone.
 *
 * Build (static, aarch64; needs libc6-dev-arm64-cross in the builder):
 *   aarch64-linux-gnu-gcc -O2 -static -o memdump memdump.c
 */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>

int main(int argc, char **argv)
{
	unsigned long long phys, len, base, off;
	volatile uint32_t *p;
	uint32_t *buf;
	long pg = sysconf(_SC_PAGESIZE);
	size_t i, n;
	void *m;
	int fd;

	if (argc != 3) {
		fprintf(stderr, "usage: memdump <phys> <bytes>\n");
		return 2;
	}
	phys = strtoull(argv[1], NULL, 0);
	len = strtoull(argv[2], NULL, 0);
	if ((phys | len) & 3 || !len) {
		fprintf(stderr, "phys and bytes must be multiples of 4\n");
		return 2;
	}
	base = phys & ~(unsigned long long)(pg - 1);
	off = phys - base;
	fd = open("/dev/mem", O_RDONLY | O_SYNC);
	if (fd < 0) {
		perror("/dev/mem");
		return 1;
	}
	m = mmap(NULL, off + len, PROT_READ, MAP_SHARED, fd, base);
	if (m == MAP_FAILED) {
		perror("mmap");
		return 1;
	}
	n = len / 4;
	buf = malloc(len);
	p = (volatile uint32_t *)((char *)m + off);
	for (i = 0; i < n; i++)
		buf[i] = p[i];
	fwrite(buf, 4, n, stdout);
	return 0;
}
