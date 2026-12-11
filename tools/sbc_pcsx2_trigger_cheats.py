"""PCSX2 cheat lines for the port's two test moves, each fired by a button, so a PCSX2 replay can follow a port run that
used them: SBC_WARP (a stage change) on SELECT, and SBC_CHEAT_TELEPORT_AT (Vanilla on foot moved) on CIRCLE.

  python tools/sbc_pcsx2_trigger_cheats.py [--warp AREA:MAP:ENTRANCE --warp-from AREA]
                                           [--teleport X:Y:Z --teleport-in AREA]
                                           [--hold-hp HP --hold-hp-in AREA[,AREA...]] >> <the game's .pnach>

- The buttons: the game's held-buttons word at 0x5d4a40 (0x0100 SELECT, 0x0020 CIRCLE; L3 and R3 posted as keys never
  reached it in PCSX2). Each block runs only while its button is held, through E codes (skip the next n lines unless
  the 16-bit word equals the value).
- The warp: area, map and entrance at 0x57c170 / 0x57c178 / 0x57c180 and the request at 0x57c2e8, written only while
  the stage's area is --warp-from (so it fires once) and no request is pending, as the port's warp waits for one.
- The teleport: the position (x, y, z floats) in each of the ten copies the character keeps, through the player
  character's pointer at 0x58f640 (6-type pointer writes), only while the stage's area is --teleport-in.
- The HP hold (as SBC_CHEAT_HEALTH=1, which keeps HP at its maximum): the player's Trotmobile is slot 0 of the machine
  list, at 0x58f6a0; HP is at +0x54 (the maximum at +0x50). Written every frame while the area is one of --hold-hp-in.
"""
import argparse, struct

PAD, AREA, REQUEST, PLAYER = 0x5D4A40, 0x57C170, 0x57C2E8, 0x58F640
MACHINE_HP = 0x58F6A0 + 0x54
SELECT, CIRCLE = 0x0100, 0x0020
COPIES = [0x10, 0x270, 0x2b0, 0x2d0, 0x330, 0x350, 0x440, 0x800, 0x840, 0x860]


def line(a, d): return 'patch=1,EE,%08X,extended,%08X' % (a, d)
def only_if(n, value, at): return line(0xE0000000 | n << 16 | value, at)  # the next n lines only if *(u16 *)at == value
def bits(v): return struct.unpack('<I', struct.pack('<f', v))[0]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--warp')
    ap.add_argument('--warp-from', type=int)
    ap.add_argument('--teleport')
    ap.add_argument('--teleport-in', type=int)
    ap.add_argument('--hold-hp', type=float)
    ap.add_argument('--hold-hp-in', default='')
    a = ap.parse_args()
    out = []
    if a.warp:
        area, sub, entry = (int(v) for v in a.warp.split(':'))
        writes = [line(0x20000000 | AREA, area), line(0x20000000 | AREA + 8, sub), line(0x20000000 | AREA + 0x10, entry),
                  line(0x20000000 | REQUEST, 1)]
        out += [only_if(len(writes) + 2, SELECT, PAD), only_if(len(writes) + 1, a.warp_from, AREA),
                only_if(len(writes), 0, REQUEST)] + writes
    if a.teleport:
        to = [float(v) for v in a.teleport.split(':')]
        writes = []
        for c in COPIES:
            for k in range(3):
                writes += [line(0x60000000 | PLAYER, bits(to[k])), line(0x00020001, c + 4 * k)]
        out += [only_if(len(writes) + 1, CIRCLE, PAD), only_if(len(writes), a.teleport_in, AREA)] + writes
    if a.hold_hp:
        for area in (int(v) for v in a.hold_hp_in.split(',')):
            out += [only_if(1, area, AREA), line(0x20000000 | MACHINE_HP, bits(a.hold_hp))]
    print('\n'.join(out))


if __name__ == '__main__':
    main()
