// SPDX-License-Identifier: GPL-2.0-only
/*
 * mhz: measure the clock of the CPU it runs on (issue #19). Pin it: taskset -c <cpu> mhz
 * A chain of dependent 64-bit adds retires one per cycle on both Cortex-A53 and Cortex-A57
 * (latency 1), so adds per second = core clock. Timed with the arch timer (CNTVCT_EL0 /
 * CNTFRQ_EL0, readable from EL0 on Linux). Freestanding: the builder image has no arm64 libc.
 * Build: aarch64-linux-gnu-gcc -static -nostdlib -ffreestanding -O2 -o mhz mhz.c
 */
typedef unsigned long u64;

static u64 cntvct(void) { u64 v; __asm__ volatile("isb; mrs %0, cntvct_el0" : "=r"(v)); return v; }
static u64 cntfrq(void) { u64 v; __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(v)); return v; }

static long sys3(long n, long a, long b, long c)
{
	register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c;
	__asm__ volatile("svc 0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2) : "memory");
	return x0;
}

#define A8 "add %0, %0, #1\n\t" "add %0, %0, #1\n\t" "add %0, %0, #1\n\t" "add %0, %0, #1\n\t" \
	   "add %0, %0, #1\n\t" "add %0, %0, #1\n\t" "add %0, %0, #1\n\t" "add %0, %0, #1\n\t"
#define A64 A8 A8 A8 A8 A8 A8 A8 A8

static u64 run(u64 loops)		/* returns kHz */
{
	u64 x = 0, t0 = cntvct();
	for (u64 i = 0; i < loops; i++)
		__asm__ volatile(A64 A64 A64 A64 : "+r"(x));	/* 256 dependent adds */
	u64 dt = cntvct() - t0;
	return x / 1000 * cntfrq() / dt;
}

void _start(void)
{
	char buf[32];
	u64 best = 0;
	int n = 0;

	run(20000);
	for (int k = 0; k < 5; k++) {
		u64 m = run(200000);
		if (m > best)
			best = m;
	}
	u64 mhz = (best + 500) / 1000;
	char tmp[20];
	int t = 0;
	do { tmp[t++] = '0' + mhz % 10; mhz /= 10; } while (mhz);
	while (t) buf[n++] = tmp[--t];
	const char *s = " MHz\n";
	while (*s) buf[n++] = *s++;
	sys3(64, 1, (long)buf, n);	/* write */
	sys3(93, 0, 0, 0);		/* exit */
	for (;;);
}
