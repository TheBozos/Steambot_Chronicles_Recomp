"""Prepare Steambot Chronicles' resident and overlay code images for BozoEngine's ELF-based recompiler.

SLUS_213.44 is a stripped CodeWarrior link. Its one loadable section (index 4, 0x100000, filesz 0x45c580) holds the EE
code, then VU/VIF data, data and read-only data; the EE code ends at 0x3c5640 (docs/RECOMP_NOTES.md). The 70 empty
sections and program headers after it name the code overlays' slots, one per module id; their code is in CodeWarrior
MWo3 modules on the disc, already linked at their slot address and loaded with their 0x40-byte header:

  slot 0x642b00  ids 1-9    INST/INST_*.BIN
  slot 0x648000  ids 10-17  MENU/MN_*.BIN
  slot 0x664700  ids 20-69  MAP00|MAP10|MAP20/M_xx_yy.BIN, ETC/M_00_0x.BIN, ETC/E_0x_00.BIN

The header: 'MWo3', the module id, load address, text size (counted after the header), data size, bss size, the end
address (load + 0x40 + text + data), the file name at +0x20. Each module becomes its own ELF (tools/wrap_elf.py, from
Onimusha's: the same header) and its 64-byte header the identity the runtime selects it by. Nothing is executed.
Everything written is local game-derived data (never committed).

  python -I tools/sbc_prepare.py <game dir> <out dir>

Writes <out>/sbc.elf, <out>/<module>.elf, <out>/<module>.identity, <out>/<module>_entries.txt (resident calls into
functions the recompiler would fold into a neighbour), <out>/sbc_modules.txt (one line per module: name load end) and
<out>/sbc_modules.cmake (the list CMake generates code for).
"""
from pathlib import Path
import hashlib
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from wrap_elf import wrap  # noqa: E402

ELF_SHA1 = 'f9cc145772481c9232d5970682d822367969be4b'  # SLUS_213.44, NTSC-U 1.00
MAIN_SECTION = 4
MAIN_CODE = (0x100000, 0x3C5640)
IDENTITY_BYTES = 64
MODULE_DIRS = ('INST', 'MENU', 'MAP00', 'MAP10', 'MAP20', 'ETC')

SH = struct.Struct('<10I')


def headers(blob):
    off = struct.unpack_from('<I', blob, 0x20)[0]
    count = struct.unpack_from('<H', blob, 0x30)[0]
    return [list(SH.unpack_from(blob, off + i * 40)) for i in range(count)]


def finish(blob, sections):
    """The section table rewritten at the end of the file."""
    out = bytearray(blob)
    off = struct.unpack_from('<I', blob, 0x20)[0]
    del out[off:off + struct.unpack_from('<H', blob, 0x30)[0] * 40]
    out += bytes((-len(out)) % 4)
    struct.pack_into('<I', out, 0x20, len(out))
    struct.pack_into('<H', out, 0x30, len(sections))
    out += b''.join(SH.pack(*s) for s in sections)
    return out


def find_modules(game):
    """Every MWo3 module file: [(name, raw bytes, source)] in disc order."""
    found = []
    for folder in MODULE_DIRS:
        for path in sorted((game / folder).glob('*.BIN')):
            blob = path.read_bytes()
            if blob[:4] != b'MWo3':
                raise ValueError(f'{folder}/{path.name}: not an MWo3 module')
            mid, load, text, data, _bss, end = struct.unpack_from('<6I', blob, 4)
            if end != load + 0x40 + text + data:
                raise ValueError(f'{path.name}: MWo3 module with an unexpected end address')
            name = blob[0x20:0x40].split(b'\0')[0].decode('latin-1')
            found.append((name, blob[:0x40 + text + data], f'{folder}/{path.name}', mid))
    return found


def resident_targets(elf, main_sec):
    """Every address past the first slot that the resident code's jal / j instructions name."""
    code = elf[main_sec[4]:main_sec[4] + MAIN_CODE[1] - MAIN_CODE[0]]
    found = set()
    for off in range(0, len(code) - 3, 4):
        word = struct.unpack_from('<I', code, off)[0]
        if word >> 26 in (2, 3):
            target = ((MAIN_CODE[0] + off + 4) & 0xF0000000) | ((word & 0x3FFFFFF) << 2)
            if 0x642B00 <= target < 0x2000000:
                found.add(target)
    return found


def module_entries(raw, targets):
    """The resident calls that land on a function start in this module: CodeWarrior gives small functions one shared
    return (MN_PITEM's 0x6504d0 ends with `j 0x6504c0`, the jr ra of the function before it), so the recompiler folds
    them into their neighbour unless named. A start here: a real instruction, 8-aligned, after nop padding that follows
    a function's end (jr ra or j, with its delay slot). The slots are shared, so a call meant for another module that
    lands mid-function here fails the test and is left out."""
    load, text = struct.unpack_from('<2I', raw, 8)
    lo, hi = load + 0x40, load + 0x40 + text

    def word(address):
        return struct.unpack_from('<I', raw, address - load)[0]

    def ends(w):
        return w == 0x03E00008 or w >> 26 == 2

    entries = []
    for target in sorted(targets):
        if not lo + 8 <= target < hi or target % 8 or word(target) == 0 or word(target - 4) != 0:
            continue
        address = target - 4
        while address > lo and word(address) == 0:
            address -= 4
        if ends(word(address)) or (address > lo and ends(word(address - 4))):
            entries.append(target)
    return entries


def main(game, out):
    game = Path(game)
    out = Path(out)
    out.mkdir(parents=True, exist_ok=True)
    elf = (game / 'SLUS_213.44').read_bytes()
    if hashlib.sha1(elf).hexdigest() != ELF_SHA1:
        raise ValueError('SLUS_213.44: not the NTSC-U Steambot Chronicles executable this port is built against')
    flags = struct.unpack_from('<I', elf, 0x24)[0]
    sections = headers(elf)
    main_sec = sections[MAIN_SECTION]
    if main_sec[3] != MAIN_CODE[0] or main_sec[2] & 4 == 0:
        raise ValueError(f'section {MAIN_SECTION} at {main_sec[3]:#x}: expected the executable section at {MAIN_CODE[0]:#x}')
    # The resident program: only its EE code is executable. The overlay slots' empty sections are dropped (SHT_NULL):
    # their code is translated per module. The load image (program headers) is unchanged.
    resident = [list(s) for s in sections]
    resident[MAIN_SECTION][5] = MAIN_CODE[1] - MAIN_CODE[0]
    for i, s in enumerate(resident):
        if i != MAIN_SECTION and s[1] == 1 and s[2] & 4 and s[5] == 0:
            resident[i] = [s[0], 0, 0, 0, 0, 0, 0, 0, 0, 0]
    # The slots' empty program headers (filesz 0) would zero their ranges at load; the game's loader fills them.
    image = bytearray(finish(elf, resident))
    phoff = struct.unpack_from('<I', image, 0x1c)[0]
    phnum = struct.unpack_from('<H', image, 0x2c)[0]
    for i in range(1, phnum):
        kind, _off, vaddr, _pa, filesz, _memsz = struct.unpack_from('<6I', image, phoff + i * 32)
        if kind == 1 and filesz == 0 and vaddr >= 0x642B00:
            struct.pack_into('<I', image, phoff + i * 32, 0)
    (out / 'sbc.elf').write_bytes(image)

    identities = {}
    listing = []
    targets = resident_targets(elf, main_sec)
    for name, raw, source, mid in find_modules(game):
        image_name = name.split('.')[0].lower()  # inst_ac, mn_pitem, m_01_01, e_00_00
        identity = raw[:IDENTITY_BYTES]
        if identity in identities:
            raise ValueError(f'{image_name}: same {IDENTITY_BYTES}-byte header as {identities[identity]}')
        identities[identity] = image_name
        load, text, data, bss = struct.unpack_from('<4I', raw, 8)
        (out / f'{image_name}.elf').write_bytes(wrap(raw, flags))
        (out / f'{image_name}.identity').write_bytes(identity)
        entries = module_entries(raw, targets)
        (out / f'{image_name}_entries.txt').write_text(''.join(f'{e:#x}\n' for e in entries))
        if entries:
            print(f'{image_name}: resident calls into folded functions at {", ".join(f"{e:#x}" for e in entries)}')
        end = load + len(raw) + bss
        listing.append((image_name, load, end))
        print(f'{image_name:12s} id {mid:2d} load {load:#x} end {end:#x} text {text:#x} data {data:#x} from {source}')

    (out / 'sbc_modules.txt').write_text(''.join(f'{n} {l:#x} {e:#x}\n' for n, l, e in listing))
    (out / 'sbc_modules.cmake').write_text('set(sbc_modules ' + ' '.join(n for n, _, _ in listing) + ')\n')
    print(f'sbc.elf + {len(listing)} overlay modules -> {out}')


if __name__ == '__main__':
    main(*sys.argv[1:])
