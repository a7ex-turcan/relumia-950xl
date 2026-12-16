# Find movw/movt pairs that build given 4-character ACPI names in a Windows ARM driver.
#   python -I find4cc.py <driver.sys> <NAME,NAME,...> [lines after]
# Windows driver binaries stay in dumps/ (gitignored), never in a commit. Needs capstone and
# pefile in .venv (tools/README.md). Use python -I (a script named dis.py would shadow a module).
import sys, pefile, capstone
pe = pefile.PE(sys.argv[1]); base = pe.OPTIONAL_HEADER.ImageBase
names = sys.argv[2].split(','); after = int(sys.argv[3]) if len(sys.argv) > 3 else 30
want = {int.from_bytes(n.encode(), 'little'): n for n in names}
md = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB); md.skipdata = True
L = []
for s in pe.sections:
    if s.Characteristics & 0x20000000:
        L += [(i.address, i.mnemonic, i.op_str) for i in md.disasm(s.get_data()[:s.Misc_VirtualSize], base + s.VirtualAddress)]
mw = {}
for n, (a, m, o) in enumerate(L):
    if m.startswith('movw'):
        r, v = o.split(', #'); mw[r] = int(v, 0)
    elif m.startswith('movt'):
        r, v = o.split(', #')
        if r in mw:
            full = (int(v, 0) << 16) | mw[r]
            if full in want:
                print('==== %s at %08x' % (want[full], a))
                for x in L[max(0, n - 6):n + after]: print('%08x %-8s %s' % x)
