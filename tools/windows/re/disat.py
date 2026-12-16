# Disassemble a Windows ARM (Thumb-2) driver from an address.
#   python -I disat.py <driver.sys> <hex address> <instructions>
# Windows driver binaries stay in dumps/ (gitignored), never in a commit. Needs capstone and
# pefile in .venv (tools/README.md). Use python -I (a script named dis.py would shadow a module).
import sys, pefile, capstone
pe = pefile.PE(sys.argv[1]); base = pe.OPTIONAL_HEADER.ImageBase
md = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB); md.skipdata = True
img = pe.get_memory_mapped_image()
a = int(sys.argv[2], 16); n = int(sys.argv[3])
for i in md.disasm(img[a-base:a-base+n*4], a):
    print('%08x %-8s %s' % (i.address, i.mnemonic, i.op_str))
