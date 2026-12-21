"""Run one of oempanel.sys's DSI sequence builders in Unicorn and print the panel commands it emits.

  python -I oempanel-seq.py <oempanel.sys> <builder rva> [key=value ...]

    init=VENDOR:PANEL  fill the panel properties first with the driver's own InitDisplayProperties
                       (default 0xfe:0xdc: Samsung "Sergej", the panel that reports ID fe 87 dc;
                       0xfe:0xdd is "Duke"); init=0 skips it and leaves them zero
    r0= r1= r2= r3=    the builder's arguments: ctx (the device context, default r0), props (the
                       panel properties at ctx+0x1640, default r1) or a number
    s0= s1=            its stack arguments (the Glance entry: s0 = brightness 0..0xffff)
    set=OFF:VAL[:SIZE] write the device context before the run (comma separated, SIZE in bytes)
    dump=OFF:LEN       print the device context after the run
    trace=1            print every call the code makes

Builders in oempanel.sys 14.29.4.581 (the W10M 10.0.15254 image), by RVA:
    0227cc FillDisplayOn (switches on the panel; Sergej's part is 01c3b4)
    022fa4 the Glance (screen saver) entry: r2/r3 = the first and last row of the lit band
    023830 the Glance exit
Other versions of the driver move these and the helpers below: find them again with pexref.py.

The builders append records to a list through three helpers that are emulated here: 0404c4
(new record), 040648 (append a byte) and 040774 (the current record's length byte). A record
is [length, type, ...]: type 1 send [mode, DSI data type, DCS command, parameters...],
5 delay [ms lo, ms hi], 6 custom (Qualcomm's pseudo-commands: F0 send a frame, FC leave DSI
low-power mode), 9 PMIC state (a PmSetPmicConfig bit mask for the PMI8994 IBB/LAB).
Asserts, traces, the frame prologue/epilogue and free are stubbed out; any other memory the
code reads is mapped as zeros, so a branch on state the emulation lacks takes its zero path.

Used for #49. Windows driver binaries stay in dumps/ (gitignored), never in a commit.
Needs pefile, capstone and unicorn in .venv (tools/README.md).
"""
import struct
import sys

import pefile
from unicorn import UC_ARCH_ARM, UC_HOOK_CODE, UC_HOOK_MEM_UNMAPPED, UC_HOOK_MEM_WRITE, UC_MODE_THUMB, Uc, UcError
from unicorn.arm_const import (UC_ARM_REG_C1_C0_2, UC_ARM_REG_FPEXC, UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0,
                               UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_SP)

INIT_PROPS = 0x1a194        # InitDisplayProperties(vendor, flag, panel, props)
NEW_REC, APPEND, CUR_LEN = 0x404c4, 0x40648, 0x40774
STUB_RET0 = {0x2cc20, 0x2128, 0xc950, 0x19980}   # assert, two traces, free
STUB_KEEP = {0x1b40, 0x1b58}                     # stack-frame helpers
PROPS = 0x1640              # the panel properties in the device context

pe = pefile.PE(sys.argv[1])
BASE = pe.OPTIONAL_HEADER.ImageBase
img = pe.get_memory_mapped_image()
entry = int(sys.argv[2], 16)
opts = dict(a.split('=', 1) for a in sys.argv[3:])

STACK, CTX, LIST, RET = 0x10000000, 0x20000000, 0x50000000, 0x30000000
mu = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
mu.reg_write(UC_ARM_REG_C1_C0_2, mu.reg_read(UC_ARM_REG_C1_C0_2) | (0xf << 20))   # CPACR: the FPU (vpush)
mu.reg_write(UC_ARM_REG_FPEXC, 0x40000000)
size = (len(img) + 0xfff) & ~0xfff
mu.mem_map(BASE, size)
mu.mem_write(BASE, bytes(img))
mu.mem_map(STACK - 0x100000, 0x100000)
mu.mem_map(CTX, 0x40000)
mu.mem_map(LIST, 0x10000)
mu.mem_map(RET, 0x1000)

stream = bytearray()
rec_start = [0]
fresh = [True]


def ret(uc):
    uc.reg_write(UC_ARM_REG_PC, uc.reg_read(UC_ARM_REG_LR))


def hook_code(uc, addr, sz, _):
    rva = addr - BASE
    if rva == NEW_REC:                  # called twice in a row for each record
        if not fresh[0]:
            rec_start[0] = len(stream)
            fresh[0] = True
        uc.reg_write(UC_ARM_REG_R0, LIST)
    elif rva == APPEND:                 # append the byte at r1
        stream.append(uc.mem_read(uc.reg_read(UC_ARM_REG_R1), 1)[0])
        uc.mem_write(LIST + 0x100, bytes(stream))
        fresh[0] = False
        uc.reg_write(UC_ARM_REG_R0, LIST)
    elif rva == CUR_LEN:                # the builder bumps this byte for each parameter
        uc.reg_write(UC_ARM_REG_R0, LIST + 0x100 + rec_start[0])
    elif rva in STUB_RET0:
        uc.reg_write(UC_ARM_REG_R0, 0)
    elif rva not in STUB_KEEP:
        return
    ret(uc)


def sync_stream(uc, access, addr, sz, value, _):
    i = addr - (LIST + 0x100)
    if 0 <= i < len(stream):
        stream[i:i + sz] = value.to_bytes(sz, 'little')[:len(stream) - i]


def unmapped(uc, access, addr, sz, value, _):
    try:
        uc.mem_map(addr & ~0xfff, 0x1000)
        return True
    except UcError:
        return False


mu.hook_add(UC_HOOK_CODE, hook_code, begin=BASE, end=BASE + size)
mu.hook_add(UC_HOOK_MEM_WRITE, sync_stream, begin=LIST + 0x100, end=LIST + 0x10000)
mu.hook_add(UC_HOOK_MEM_UNMAPPED, unmapped)
if opts.get('trace'):
    from capstone import CS_ARCH_ARM, CS_MODE_THUMB, Cs
    md = Cs(CS_ARCH_ARM, CS_MODE_THUMB)

    def trace(uc, addr, sz, _):
        for ins in md.disasm(bytes(uc.mem_read(addr, sz)), addr):
            if ins.mnemonic in ('bl', 'blx'):
                print(f'  {addr - BASE:06x}: {ins.mnemonic} {ins.op_str}')
    mu.hook_add(UC_HOOK_CODE, trace, begin=BASE, end=BASE + size)


def run(rva, regs, stack_args):
    sp = STACK - 0x1000
    mu.mem_write(sp, struct.pack('<II', *stack_args))
    mu.reg_write(UC_ARM_REG_SP, sp)
    for r, v in zip((UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3), regs):
        mu.reg_write(r, v)
    mu.reg_write(UC_ARM_REG_LR, RET | 1)
    try:
        mu.emu_start(BASE + rva | 1, RET, count=2_000_000)
    except UcError as e:
        print(f'stopped: {e} at {mu.reg_read(UC_ARM_REG_PC) - BASE:06x}')


init = opts.get('init', '0xfe:0xdc')
if init != '0':
    vendor, panel = (int(x, 0) for x in init.split(':'))
    run(INIT_PROPS, (vendor, 0, panel, CTX + PROPS), (0, 0))
    stream.clear()
    rec_start[0] = 0
    fresh[0] = True
for item in filter(None, opts.get('set', '').split(',')):
    p = item.split(':')
    mu.mem_write(CTX + int(p[0], 0), int(p[1], 0).to_bytes(int(p[2]) if len(p) > 2 else 1, 'little'))


def arg(v):
    return {'ctx': CTX, 'props': CTX + PROPS}.get(v) or int(v, 0)


run(entry, [arg(opts.get(k, d)) for k, d in (('r0', 'ctx'), ('r1', 'props'), ('r2', '0'), ('r3', '0'))],
    (int(opts.get('s0', '0xffff'), 0), int(opts.get('s1', '0'), 0)))

TYPES = {1: 'send', 2: 'read', 3: 'disable-lpm', 4: 'update', 5: 'delay', 6: 'custom', 7: 'reset',
         8: 'wait-vsync', 9: 'pmic'}
i = 0
while i < len(stream):
    n = stream[i]
    rec = stream[i:i + max(n, 1)]
    t = rec[1] if len(rec) > 1 else None
    if t == 1 and len(rec) >= 5:
        print(f'  send   dt {rec[3]:02x}: ' + ' '.join(f'{b:02X}' for b in rec[4:]))
    elif t == 5 and len(rec) >= 4:
        print(f'  delay  {rec[2] | rec[3] << 8} ms')
    elif t in (6, 9) and len(rec) >= 3:
        print(f'  {TYPES[t]:6s} {rec[2]:02X}')
    else:
        print(f'  {TYPES.get(t, t)}: ' + ' '.join(f'{b:02x}' for b in rec))
    if n == 0:
        break
    i += n

if opts.get('dump'):
    a, n = (int(x, 0) for x in opts['dump'].split(':'))
    d = mu.mem_read(CTX + a, n)
    for o in range(0, n, 16):
        print(f'  ctx+{a + o:04x}: ' + ' '.join(f'{b:02x}' for b in d[o:o + 16]))
