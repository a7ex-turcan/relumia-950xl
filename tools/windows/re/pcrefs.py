# Find Thumb-2 pc-relative literal loads (ldr rX, [pc, #n]) of given addresses in a PE driver.
# Usage: .venv/Scripts/python -I tools/windows/re/pcrefs.py <driver.sys> <hexaddr[,hexaddr...]>
# Prints each load's address and instruction. Needs capstone, pefile (tools/README.md).
# Used for #9 to find which code loads the address of a string or a table in
# qcocmem8994.sys / qcsmmu8994.sys (literal pools are not reached by a plain grep).
import sys, pefile, capstone, re
pe = pefile.PE(sys.argv[1]); base = pe.OPTIONAL_HEADER.ImageBase
targets = {int(x, 16) for x in sys.argv[2].split(',')}
md = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB)
for s in pe.sections:
    if not (s.Characteristics & 0x20000000): continue
    code = s.get_data(); va = base + s.VirtualAddress; off = 0
    while off < len(code):
        got = False
        for i in md.disasm(code[off:], va + off):
            got = True; off = i.address - va + i.size
            m = re.search(r'\[pc, #(-?0x[0-9a-f]+|-?\d+)\]', i.op_str)
            if m and i.mnemonic.startswith('ldr'):
                t = ((i.address + 4) & ~3) + int(m.group(1), 0)
                if t in targets: print(hex(i.address), i.mnemonic, i.op_str, '->', hex(t))
        if not got: off += 2
