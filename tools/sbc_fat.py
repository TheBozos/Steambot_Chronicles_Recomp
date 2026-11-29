"""sbc_fat.py <file.FAT | pack.DAT> [--extract <out dir>]: list (or extract) one of Steambot Chronicles' FAT packs.

The disc's archives are indexed by a 'FAT ' table: either a .FAT file beside its .DAT (ROOT, COMMON, PLAYER, SE, STR,
the maps' DATA/MAP*/M_xx_yy), or a table at the start of the pack itself (IOP/IOP.DAT). The table:
  +0x00 'FAT ', +0x04 entry count, +0xF4 entries offset, +0xF8 names offset, +0xFC the data's offset in the pack;
  each entry 16 bytes: data offset (from the pack's data offset), size, a flags word (-1, or 4 for a nested pack),
  the name's offset in the table.
Read-only on the disc's files; extraction writes into the given folder (game data: never commit it).
"""
import struct
import sys
from pathlib import Path


def entries(table: bytes):
    if table[:4] != b'FAT ':
        raise ValueError('not a FAT table')
    count = struct.unpack_from('<I', table, 4)[0]
    first, _names, data = struct.unpack_from('<3I', table, 0xF4)
    for i in range(count):
        off, size, flags, name = struct.unpack_from('<4I', table, first + 16 * i)
        yield table[name:table.index(b'\0', name)].decode('latin-1'), data + off, size, flags


def main() -> int:
    if len(sys.argv) not in (2, 4) or (len(sys.argv) == 4 and sys.argv[2] != '--extract'):
        print(__doc__, file=sys.stderr)
        return 2
    path = Path(sys.argv[1])
    table = path.read_bytes() if path.suffix.upper() == '.FAT' or path.stat().st_size < 0x100000 else \
        path.open('rb').read(0x10000)
    pack = path.with_suffix('.DAT') if path.suffix.upper() == '.FAT' else path
    out = Path(sys.argv[3]) if len(sys.argv) == 4 else None
    with pack.open('rb') as f:
        for name, off, size, flags in entries(table):
            print(f'{off:#010x} {size:#09x} {flags & 0xFFFFFFFF:#010x} {name}')
            if out:
                out.mkdir(parents=True, exist_ok=True)
                f.seek(off)
                (out / name).write_bytes(f.read(size))
    return 0


if __name__ == '__main__':
    sys.exit(main())
