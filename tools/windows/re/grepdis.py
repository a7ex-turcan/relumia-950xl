# Disassemble all executable sections of a Windows ARM (Thumb-2) driver and print the lines
# matching a regex, with context.
#   python -I grepdis.py <driver.sys> <regex> [before] [after]
# Windows driver binaries stay in dumps/ (gitignored), never in a commit. Needs capstone and
# pefile in .venv (tools/README.md). Use python -I (a script named dis.py would shadow a module).
import sys, re, pefile, capstone
pe = pefile.PE(sys.argv[1]); base = pe.OPTIONAL_HEADER.ImageBase
rx = re.compile(sys.argv[2]); B = int(sys.argv[3]) if len(sys.argv) > 3 else 3; A = int(sys.argv[4]) if len(sys.argv) > 4 else 3
md = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB); md.skipdata = True
L = []
for s in pe.sections:
    if s.Characteristics & 0x20000000:
        L += ['%08x %-8s %s' % (i.address, i.mnemonic, i.op_str) for i in md.disasm(s.get_data()[:s.Misc_VirtualSize], base + s.VirtualAddress)]
last = -1
for n, l in enumerate(L):
    if rx.search(l):
        lo = max(n - B, last + 1)
        if lo > last + 1: print('--')
        for x in L[lo:n + A + 1]: print(x)
        last = n + A
