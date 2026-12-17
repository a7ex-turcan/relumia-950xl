// SPDX-License-Identifier: GPL-2.0
/*
 * cityman-kexec: load a kernel and ramdisk with kexec_file_load() and jump into it (#29).
 *
 *   cityman-kexec [-n] <Image> <ramdisk> <command line>
 *
 * -n loads only (check /sys/kernel/kexec_loaded; a later "kexec -e" or reboot(KEXEC) jumps).
 * The Linux shell's initramfs uses it to boot Android from xbootldr. The kernel builds the new
 * kernel's device tree from the one it booted with (its EFI system table and memory map included),
 * as kexec-tools' kexec_load path does with /sys/firmware/fdt. Needs CONFIG_KEXEC_FILE; arm64
 * takes an uncompressed Image.
 *
 * Built against the kernel tree's nolibc, static and freestanding (a few kB in the initramfs):
 *   aarch64-linux-gnu-gcc -Os -static -nostdlib -fno-stack-protector \
 *     -include $KSRC/tools/include/nolibc/nolibc.h -o cityman-kexec cityman-kexec.c -lgcc
 */
#include <linux/reboot.h>

#ifndef __NR_kexec_file_load
#define __NR_kexec_file_load 294	/* asm-generic */
#endif

static void say(const char *s)
{
	write(2, s, strlen(s));
}

/* "<what> failed: error <n>" with the errno in decimal */
static void fail(const char *what, long ret)
{
	char num[24];
	int i = sizeof(num);
	unsigned long v = -ret;

	num[--i] = 0;
	do {
		num[--i] = '0' + v % 10;
		v /= 10;
	} while (v && i > 0);
	say("cityman-kexec: ");
	say(what);
	say(" failed: error ");
	say(num + i);
	say("\n");
}

int main(int argc, char **argv)
{
	int kfd, ifd, load_only = 0;
	unsigned long len;
	long ret;

	if (argc == 5 && !strcmp(argv[1], "-n")) {
		load_only = 1;
		argv++;
		argc--;
	}
	if (argc != 4) {
		say("usage: cityman-kexec [-n] <Image> <ramdisk> <command line>\n");
		return 2;
	}
	kfd = open(argv[1], O_RDONLY, 0);
	if (kfd < 0) {
		fail("open kernel", -errno);
		return 1;
	}
	ifd = open(argv[2], O_RDONLY, 0);
	if (ifd < 0) {
		fail("open ramdisk", -errno);
		return 1;
	}
	/*
	 * The command line length counts its terminating NUL. Computed before the call: nolibc's
	 * my_syscallN binds each argument to its register as it is evaluated, so a function call in
	 * the argument list clobbers the registers bound before it (kernel_fd came out as EBADF).
	 */
	len = strlen(argv[3]) + 1;
	ret = my_syscall5(__NR_kexec_file_load, kfd, ifd, len, argv[3], 0);
	if (ret < 0) {
		fail("kexec_file_load", ret);
		return 1;
	}
	if (load_only) {
		say("cityman-kexec: loaded\n");
		return 0;
	}
	say("cityman-kexec: loaded, jumping\n");
	my_syscall0(__NR_sync);
	ret = my_syscall4(__NR_reboot, LINUX_REBOOT_MAGIC1, LINUX_REBOOT_MAGIC2,
			  LINUX_REBOOT_CMD_KEXEC, 0);
	fail("reboot(KEXEC)", ret);
	return 1;
}
