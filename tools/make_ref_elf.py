"""make_ref_elf.py <stripped.elf> <symbols.txt> [<more symbols.txt>...] --out <ref.elf>

Turns another port's stripped executable plus its reviewed symbol map ("name 0xADDR" lines) into a reference ELF with a
.symtab, so BozoEngine's symbol matcher (tools/symbolmap, `match --ref`) can use it like an executable that kept its
symbols. Made for Shinobido's SCES_539.31 (CodeWarrior, SDK 3.0, the same library versions as SLUS_213.44).

A function's size is not in the map: it runs up to the next function start, where the starts are the mapped addresses
plus every jal target in the code, and the zero padding before the next start is left out. Local data only: the output
derives from the player's own disc and is never committed.
"""
import argparse
import struct
from pathlib import Path

SH = struct.Struct('<10I')


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument('elf')
    ap.add_argument('maps', nargs='+')
    ap.add_argument('--out', required=True)
    a = ap.parse_args()
    elf = bytearray(Path(a.elf).read_bytes())
    shoff = struct.unpack_from('<I', elf, 0x20)[0]
    shnum = struct.unpack_from('<H', elf, 0x30)[0]
    shstrndx = struct.unpack_from('<H', elf, 0x32)[0]
    sections = [list(SH.unpack_from(elf, shoff + i * 40)) for i in range(shnum)]
    code = [(i, s) for i, s in enumerate(sections) if s[1] == 1 and s[2] & 4 and s[5]]

    def where(addr):
        for i, s in code:
            if s[3] <= addr < s[3] + s[5]:
                return i, s
        return None, None

    def word(addr):
        i, s = where(addr)
        return struct.unpack_from('<I', elf, s[4] + addr - s[3])[0] if s else None

    names = {}
    for m in a.maps:
        for line in Path(m).read_text(encoding='utf-8').splitlines():
            parts = line.split('#', 1)[0].split()
            if len(parts) >= 2 and parts[1].startswith('0x'):
                names.setdefault(int(parts[1], 16), parts[0])
    starts = set(names)
    for _i, s in code:
        for addr in range(s[3], s[3] + s[5], 4):
            w = struct.unpack_from('<I', elf, s[4] + addr - s[3])[0]
            if w >> 26 == 3:
                starts.add(((addr + 4) & 0xF0000000) | ((w & 0x3FFFFFF) << 2))
    starts = sorted(starts)
    strtab = bytearray(b'\0')
    symtab = bytearray(16)
    kept = 0
    for k, addr in enumerate(starts):
        if addr not in names:
            continue
        index, s = where(addr)
        if s is None:
            continue
        end = starts[k + 1] if k + 1 < len(starts) else s[3] + s[5]
        end = min(end, s[3] + s[5])
        while end > addr + 8 and word(end - 4) == 0:
            end -= 4
        if word(end - 4) is not None and word(end - 8) == 0x03E00008:
            pass  # ends with jr ra and its delay slot
        size = end - addr
        off = len(strtab)
        strtab += names[addr].encode() + b'\0'
        symtab += struct.pack('<IIIBBH', off, addr, size, 0x12, 0, index)
        kept += 1
    # Append .strtab and .symtab, rewrite the section table at the end of the file.
    shstr = sections[shstrndx]
    shnames = bytearray(elf[shstr[4]:shstr[4] + shstr[5]])
    del elf[shoff:shoff + shnum * 40]
    n_str = len(shnames)
    shnames += b'.strtab\0'
    n_sym = len(shnames)
    shnames += b'.symtab\0'
    elf += bytes((-len(elf)) % 4)
    str_off = len(elf)
    elf += strtab
    elf += bytes((-len(elf)) % 4)
    sym_off = len(elf)
    elf += symtab
    shstr_off = len(elf)
    elf += shnames
    elf += bytes((-len(elf)) % 4)
    sections[shstrndx][4], sections[shstrndx][5] = shstr_off, len(shnames)
    str_index = len(sections)
    sections.append([n_str, 3, 0, 0, str_off, len(strtab), 0, 0, 1, 0])
    sections.append([n_sym, 2, 0, 0, sym_off, len(symtab), str_index, 1, 4, 16])
    struct.pack_into('<I', elf, 0x20, len(elf))
    struct.pack_into('<H', elf, 0x30, len(sections))
    elf += b''.join(SH.pack(*s) for s in sections)
    Path(a.out).parent.mkdir(parents=True, exist_ok=True)
    Path(a.out).write_bytes(elf)
    print(f'{a.out}: {kept} named functions of {len(names)} mapped')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
