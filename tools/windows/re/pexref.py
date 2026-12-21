"""Cross-references and disassembly for a Windows ARM (Thumb-2) PE driver, by function.

  python -I pexref.py <driver.sys> strings <regex>       strings (ASCII/UTF-16) matching, their RVA, the functions using them
  python -I pexref.py <driver.sys> func <rva|string>     disassemble the function holding an RVA (or using a string)
  python -I pexref.py <driver.sys> fstrings <rva> ...    the strings each function uses (a quick guess at what it is)
  python -I pexref.py <driver.sys> callers <rva>         the BL/B.W sites that call the function at <rva>
  python -I pexref.py <driver.sys> grep <regex>          instructions matching, with the function they are in
  python -I pexref.py <driver.sys> ctx <regex> [n]       like grep, with the n instructions that follow (default 6)
  python -I pexref.py <driver.sys> names                 functions named by the assert/trace name strings they pass

Addresses are RVAs. Functions come from .pdata; movw/movt address pairs and 32-bit pointers
are resolved through the relocation table (types 7 and 3), so string uses are found even
where a plain grep for the address fails. Functions get a name from the first identifier-like
string they use (usually their own name in an assert or trace call): a hint, not a fact.

Used for #49 on oempanel.sys (the panel driver). Windows driver binaries stay in dumps/
(gitignored), never in a commit. Needs capstone and pefile in .venv (tools/README.md).
"""
import bisect
import re
import sys

import pefile
from capstone import CS_ARCH_ARM, CS_MODE_THUMB, Cs

pe = pefile.PE(sys.argv[1])
base = pe.OPTIONAL_HEADER.ImageBase
img = pe.get_memory_mapped_image()
md = Cs(CS_ARCH_ARM, CS_MODE_THUMB)

# Functions from .pdata (ARM RUNTIME_FUNCTION: BeginAddress | 1, then packed unwind data or an xdata RVA).
funcs = []
pd = pe.OPTIONAL_HEADER.DATA_DIRECTORY[3]
for i in range(0, pd.Size, 8):
    b = pe.get_dword_at_rva(pd.VirtualAddress + i)
    u = pe.get_dword_at_rva(pd.VirtualAddress + i + 4)
    if u & 3:   # packed: the length in bits 2..12, in halfwords
        length = ((u >> 2) & 0x7ff) * 2
    else:       # xdata: its first word holds the length in bits 0..17, in halfwords
        length = (pe.get_dword_at_rva(u) & 0x3ffff) * 2
    funcs.append((b & ~1, length))
funcs.sort()
starts = [f[0] for f in funcs]


def func_of(rva):
    i = bisect.bisect_right(starts, rva) - 1
    if i >= 0 and funcs[i][0] <= rva < funcs[i][0] + funcs[i][1]:
        return funcs[i]
    return None


def movw_imm(hw1, hw2):
    return ((hw1 & 0xf) << 12) | (((hw1 >> 10) & 1) << 11) | (((hw2 >> 12) & 7) << 8) | (hw2 & 0xff)


refs = {}       # target RVA -> [site RVA]
reloc_at = {}   # site RVA -> target RVA
for blk in getattr(pe, 'DIRECTORY_ENTRY_BASERELOC', []):
    for e in blk.entries:
        if e.type == 7:     # IMAGE_REL_BASED_THUMB_MOV32: a movw/movt pair
            w = [int.from_bytes(img[e.rva + k:e.rva + k + 2], 'little') for k in (0, 2, 4, 6)]
            tgt = ((movw_imm(w[2], w[3]) << 16) | movw_imm(w[0], w[1])) - base
        elif e.type == 3:   # IMAGE_REL_BASED_HIGHLOW
            tgt = pe.get_dword_at_rva(e.rva) - base
        else:
            continue
        refs.setdefault(tgt, []).append(e.rva)
        reloc_at[e.rva] = tgt


def strings(rx):
    out = []
    for m in re.finditer(rb'[\x20-\x7e]{4,}\x00', img):
        s = m.group()[:-1].decode()
        if re.search(rx, s):
            out.append((m.start(), s))
    for m in re.finditer(rb'(?:[\x20-\x7e]\x00){4,}\x00\x00', img):
        s = m.group()[:-2].decode('utf-16le')
        if re.search(rx, s):
            out.append((m.start(), 'U:' + s))
    return out


def users(rva):
    return sorted({func_of(s)[0] for s in refs.get(rva, []) if func_of(s)})


def label(rva):
    m = re.match(rb'[\x20-\x7e]{3,}\x00', img[rva:rva + 200])
    if m:
        return '"' + m.group()[:-1].decode()[:70] + '"'
    m = re.match(rb'(?:[\x20-\x7e]\x00){3,}\x00\x00', img[rva:rva + 300])
    if m:
        return 'L"' + m.group()[:-2].decode('utf-16le')[:70] + '"'
    return ''


class _Raw:
    def __init__(self, a, hw):
        self.address, self.size, self.mnemonic, self.op_str = a, 2, '.hword', f'0x{hw:04x}'


def insns(start, length):
    """The Thumb instructions of [start, start+length), stepping over halfwords capstone can't decode."""
    a, end = start, start + length
    while a < end:
        for ins in md.disasm(bytes(img[a:end]), a):
            yield ins
            a = ins.address + ins.size
        if a < end:
            yield _Raw(a, int.from_bytes(img[a:a + 2], 'little'))
            a += 2


names = {}
for rva, s in strings(r'^[A-Za-z_][A-Za-z0-9_]{5,}$'):
    for f in users(rva):
        names.setdefault(f, s)


def call_target(ins):
    if ins.mnemonic in ('bl', 'blx', 'b.w') and ins.op_str.startswith('#'):
        return int(ins.op_str[1:], 16)
    return None


def line(ins):
    s = f'{ins.address:06x}: {ins.mnemonic:8s} {ins.op_str}'
    r = reloc_at.get(ins.address)
    if r is not None:
        s += f'    ; -> {r:06x} {label(r)}'
    t = call_target(ins)
    if t is not None:
        s += f'    ; call {t:06x} {names.get(t, "")}'
    return s


cmd = sys.argv[2]
if cmd == 'strings':
    for rva, s in strings(sys.argv[3]):
        print(f'{rva:06x} {s[:90]!r:95s} used by: ' + ', '.join(f'{f:06x}({names.get(f, "")})' for f in users(rva)))
elif cmd == 'func':
    a = sys.argv[3]
    rva = int(a, 16) if re.fullmatch(r'[0-9a-fA-F]+', a) else users(strings(re.escape(a))[0][0])[0]
    f = func_of(rva)
    print(f'function {f[0]:06x}..{f[0] + f[1]:06x} {names.get(f[0], "")}')
    for ins in insns(*f):
        print(line(ins))
elif cmd == 'fstrings':
    for a in sys.argv[3:]:
        f = func_of(int(a, 16))
        labs = []
        for s in range(f[0], f[0] + f[1]):
            lab = label(reloc_at[s]) if s in reloc_at else ''
            if lab and lab not in labs:
                labs.append(lab)
        print(f'{f[0]:06x} {names.get(f[0], "")}: ' + ' | '.join(labs)[:600])
elif cmd == 'callers':
    t = int(sys.argv[3], 16)
    for start, length in funcs:
        for ins in insns(start, length):
            if call_target(ins) == t:
                print(f'{ins.address:06x} in {start:06x} {names.get(start, "")}')
elif cmd in ('grep', 'ctx'):
    rx = re.compile(sys.argv[3])
    after = int(sys.argv[4]) if cmd == 'ctx' and len(sys.argv) > 4 else 1
    for start, length in funcs:
        lst = list(insns(start, length))
        for i, ins in enumerate(lst):
            if rx.search(f'{ins.mnemonic} {ins.op_str}'):
                print(f'-- in {start:06x} {names.get(start, "")}')
                for x in lst[i:i + after]:
                    print('   ' + line(x))
elif cmd == 'names':
    for f, s in sorted(names.items()):
        print(f'{f:06x} {s}')
else:
    sys.exit(__doc__)
