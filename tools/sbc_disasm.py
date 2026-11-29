"""sbc_disasm.py <SLUS_213.44> <function name | 0xADDR> [byte count]: disassemble SLUS_213.44 with the symbol map.

The ELF is stripped: names come from recomp/sbc_symbols.txt (scripts/symbols.sh), or the map given by SBC_SYMBOLS.
A mapped name prints up to the next mapped function; an address prints `byte count` bytes (default 0x100). Calls and
jumps are annotated with the name of their target. Needs capstone (pip install capstone). From Shinobido's shino_disasm.py (itself from Onimusha's oni_disasm.py).
"""
import os
import struct
import sys

import capstone

BASE, FILE_OFFSET = 0x100000, 0x980  # the one LOAD segment
MAP = os.environ.get('SBC_SYMBOLS', os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
                                                   'recomp', 'sbc_symbols.txt'))


def symbols(_elf):
    entries = []
    for line in open(MAP, encoding='utf-8'):
        line = line.split('#', 1)[0].split()
        if len(line) >= 2 and line[1].startswith('0x'):
            entries.append((line[0], int(line[1], 16)))
    entries.sort(key=lambda e: e[1])
    for i, (name, value) in enumerate(entries):
        nxt = entries[i + 1][1] if i + 1 < len(entries) else value + 0x100
        yield name, value, min(nxt - value, 0x2000), 2

BC = 'xyzw'
SPECIAL1 = {0x1c: 'vmulq', 0x1d: 'vmaxi', 0x1e: 'vmuli', 0x1f: 'vminii', 0x20: 'vaddq', 0x21: 'vmaddq', 0x22: 'vaddi',
            0x23: 'vmaddi', 0x24: 'vsubq', 0x25: 'vmsubq', 0x26: 'vsubi', 0x27: 'vmsubi', 0x28: 'vadd', 0x29: 'vmadd',
            0x2a: 'vmul', 0x2b: 'vmax', 0x2c: 'vsub', 0x2d: 'vmsub', 0x2e: 'vopmsub', 0x2f: 'vmini', 0x30: 'viadd',
            0x31: 'visub', 0x32: 'viaddi', 0x34: 'viand', 0x35: 'vior', 0x38: 'vcallms', 0x39: 'vcallmsr'}
SPECIAL1_BC = ['vadd', 'vsub', 'vmadd', 'vmsub', 'vmax', 'vmini', 'vmul']
SPECIAL2 = {0x10: 'vitof0', 0x11: 'vitof4', 0x12: 'vitof12', 0x13: 'vitof15', 0x14: 'vftoi0', 0x15: 'vftoi4',
            0x16: 'vftoi12', 0x17: 'vftoi15', 0x1c: 'vmulaq', 0x1d: 'vabs', 0x1e: 'vmulai', 0x1f: 'vclipw',
            0x20: 'vaddaq', 0x21: 'vmaddaq', 0x22: 'vaddai', 0x23: 'vmaddai', 0x24: 'vsubaq', 0x25: 'vmsubaq',
            0x26: 'vsubai', 0x27: 'vmsubai', 0x28: 'vadda', 0x29: 'vmadda', 0x2a: 'vmula', 0x2c: 'vsuba', 0x2d: 'vmsuba',
            0x2e: 'vopmula', 0x2f: 'vnop', 0x30: 'vmove', 0x31: 'vmr32', 0x34: 'vlqi', 0x35: 'vsqi', 0x36: 'vlqd',
            0x37: 'vsqd', 0x38: 'vdiv', 0x39: 'vsqrt', 0x3a: 'vrsqrt', 0x3b: 'vwaitq', 0x3c: 'vmtir', 0x3d: 'vmfir',
            0x3e: 'vilwr', 0x3f: 'viswr', 0x40: 'vrnext', 0x41: 'vrget', 0x42: 'vrinit', 0x43: 'vrxor'}
SPECIAL2_BC = ['vadda', 'vsuba', 'vmadda', 'vmsuba', None, None, 'vmula']


def cop2(word, regs):
    """The R5900's VU0 macro instructions and COP2 moves (capstone reads them as other ISAs' opcodes)."""
    op, rs, rt = word >> 26, (word >> 21) & 31, (word >> 16) & 31
    imm = word & 0xFFFF
    simm = imm - 0x10000 if imm & 0x8000 else imm
    if op == 0x36:
        return f'{"lqc2":8s} $vf{rt}, {simm:#x}(${regs[rs]})'
    if op == 0x3E:
        return f'{"sqc2":8s} $vf{rt}, {simm:#x}(${regs[rs]})'
    if op != 0x12:
        return None
    fs, fd = (word >> 11) & 31, (word >> 6) & 31
    if not word & (1 << 25):
        names = {1: 'qmfc2', 2: 'cfc2', 5: 'qmtc2', 6: 'ctc2'}
        if rs in names:
            return f'{names[rs]:8s} ${regs[rt]}, $vf{fs}' if rs in (1, 5) else f'{names[rs]:8s} ${regs[rt]}, $vi{fs}'
        if rs == 8:
            return f'{"bc2":8s} {word & 0xFFFF:#x}'
        return None
    dest = ''.join(c for i, c in enumerate('xyzw') if word & (1 << (24 - i)))
    funct = word & 0x3F
    if funct < 0x3C:
        if funct < 0x1C:
            name = SPECIAL1_BC[funct >> 2] + BC[funct & 3]
        else:
            name = SPECIAL1.get(funct, f'cop2.{funct:#x}')
        return f'{name + "." + dest:12s} $vf{fd}, $vf{fs}, $vf{rt}'
    code = ((word >> 6) & 31) << 2 | (word & 3)
    if code < 0x1C and SPECIAL2_BC[code >> 2] if code < 0x1C else False:
        name = SPECIAL2_BC[code >> 2] + BC[code & 3]
    else:
        name = SPECIAL2.get(code, f'cop2s2.{code:#x}')
    if name.startswith(('vmove', 'vmr32', 'vitof', 'vftoi', 'vabs')):
        return f'{name + "." + dest:12s} $vf{rt}, $vf{fs}'  # ft <- fs
    return f'{name + "." + dest:12s} $vf{fs}, $vf{rt}'


def main():
    elf = open(sys.argv[1], 'rb').read()
    by_addr, by_name = {}, {}
    for name, value, size, kind in symbols(elf):
        if name and not name.startswith('.'):
            if kind == 2 or value not in by_addr:
                by_addr[value] = name
            by_name.setdefault(name, (value, size))
    what = sys.argv[2]
    if what in by_name:
        lo, size = by_name[what]
    else:
        lo, size = int(what, 16), 0x100
    if len(sys.argv) > 3:
        size = int(sys.argv[3], 16)
    md = capstone.Cs(capstone.CS_ARCH_MIPS, capstone.CS_MODE_MIPS64 | capstone.CS_MODE_LITTLE_ENDIAN)
    off = lo - BASE + FILE_OFFSET
    def label(t):
        if t in by_addr:
            return by_addr[t]
        base = max((a for a in by_addr if a <= t), default=None)
        return f'{by_addr[base]}+{t - base:#x}' if base is not None else '?'
    regs = ['zero', 'at', 'v0', 'v1', 'a0', 'a1', 'a2', 'a3', 't0', 't1', 't2', 't3', 't4', 't5', 't6', 't7', 's0', 's1',
            's2', 's3', 's4', 's5', 's6', 's7', 't8', 't9', 'k0', 'k1', 'gp', 'sp', 'fp', 'ra']
    for addr in range(lo, lo + size, 4):
        word, = struct.unpack_from('<I', elf, addr - BASE + FILE_OFFSET)
        if addr in by_addr:
            print(f'{by_addr[addr]}:')
        op = word >> 26
        rs, rt, imm = (word >> 21) & 31, (word >> 16) & 31, word & 0xFFFF
        if op in (0x1E, 0x1F):  # lq / sq (capstone reads these as MIPS64r2 SPECIAL3)
            simm = imm - 0x10000 if imm & 0x8000 else imm
            print(f'  {addr:08x}  {"lq" if op == 0x1E else "sq":8s} ${regs[rt]}, {simm:#x}(${regs[rs]})')
            continue
        if op in (0x12, 0x36, 0x3E):
            text = cop2(word, regs)
            if text:
                print(f'  {addr:08x}  {text}')
                continue
        if op == 0x1C:  # MMI
            print(f'  {addr:08x}  {"mmi":8s} {word:#010x}')
            continue
        decoded = list(md.disasm(struct.pack('<I', word), addr, 1))
        if not decoded:
            print(f'  {addr:08x}  {".word":8s} {word:#010x}')
            continue
        ins = decoded[0]
        ops = ins.op_str
        if ins.mnemonic in ('jal', 'j', 'b', 'beq', 'bne', 'beqz', 'bnez', 'bgez', 'bltz', 'blez', 'bgtz', 'beql', 'bnel',
                            'beqzl', 'bnezl'):
            last = ops.split(', ')[-1]
            if last.startswith('0x'):
                ops += f'  <{label(int(last, 16))}>'
        print(f'  {ins.address:08x}  {ins.mnemonic:8s} {ops}')


if __name__ == '__main__':
    main()
