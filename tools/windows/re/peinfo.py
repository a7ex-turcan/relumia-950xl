# Print a PE driver's image base, imports (IAT addresses) and .rdata range.
#   python -I peinfo.py <driver.sys>
# Windows driver binaries stay in dumps/ (gitignored), never in a commit. Needs capstone and
# pefile in .venv (tools/README.md). Use python -I (a script named dis.py would shadow a module).
import sys, pefile, struct, uuid
pe = pefile.PE(sys.argv[1])
base = pe.OPTIONAL_HEADER.ImageBase
print("base %#x" % base)
for e in pe.DIRECTORY_ENTRY_IMPORT:
    for i in e.imports:
        print("imp %#x %s!%s" % (i.address, e.dll.decode(), (i.name or b'?').decode()))
d = pe.get_memory_mapped_image()
# GUID-like 16-byte blobs in .rdata
for s in pe.sections:
    if s.Name.startswith(b'.rdata'):
        print("rdata", hex(s.VirtualAddress), hex(s.Misc_VirtualSize))
