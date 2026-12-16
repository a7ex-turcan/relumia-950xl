# Disassemble a Windows ARM (Thumb-2) driver, resolve movw/movt address pairs, and print the
# code around each use of the given addresses (e.g. an import's IAT slot).
#   python -I armdis.py <driver.sys> <addr,addr,...> [lines before]
# Windows driver binaries stay in dumps/ (gitignored), never in a commit. Needs capstone and
# pefile in .venv (tools/README.md). Use python -I (a script named dis.py would shadow a module).
import sys, pefile, capstone
pe = pefile.PE(sys.argv[1]); base = pe.OPTIONAL_HEADER.ImageBase
targets = [int(x, 16) for x in sys.argv[2].split(',')]
ctx = int(sys.argv[3]) if len(sys.argv) > 3 else 40
md = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB)
md.skipdata = True
lines = []
for s in pe.sections:
    if s.Characteristics & 0x20000000:  # executable
        code = s.get_data()[:s.Misc_VirtualSize]
        for i in md.disasm(code, base + s.VirtualAddress):
            lines.append((i.address, i.mnemonic, i.op_str))
movw = {}
hits = []
for n, (a, m, o) in enumerate(lines):
    if m.startswith('movw'):
        r, v = o.split(', #'); movw[r] = int(v, 0)
    elif m.startswith('movt'):
        r, v = o.split(', #')
        if r in movw:
            full = (int(v, 0) << 16) | movw[r]
            lines[n] = (a, m, o + '   ; =%#x' % full)
            if full in targets: hits.append(n)
for n in hits:
    print('=' * 20)
    for a, m, o in lines[max(0, n - ctx):n + 8]:
        print('%08x %-8s %s' % (a, m, o))
