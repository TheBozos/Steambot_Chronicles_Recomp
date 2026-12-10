"""A port memory card as a PCSX2 folder memory card, so a save made in the port loads in PCSX2.

The port keeps a card as plain files (`--card-dir DIR`: DIR/mc0/BASLUS-21344/...). A PCSX2 folder card is a folder of
the same save folders plus `_pcsx2_superblock`, and PCSX2 loads the files only when that holds a formatted superblock
(an empty one reads as an unformatted card, and the game finds no save). This writes the folder with a standard 8 MB
card's superblock.

  python tools/sbc_card_to_pcsx2.py PORT_CARD_DIR PCSX2_FOLDER [--slot mc0]

PCSX2_FOLDER is created or replaced, e.g. %USERPROFILE%/Documents/PCSX2/memcards/sbc_story.ps2. Then point a slot at it in
PCSX2.ini ([MemoryCards] Slot1_Filename = sbc_story.ps2): PCSX2 takes a folder name as a folder card.
"""
import argparse, os, shutil, struct


def superblock():
    ifc = struct.pack('<32L', 8, *([0] * 31))     # the indirect FAT cluster list
    bad = struct.pack('<32l', *([-1] * 32))       # no bad blocks
    sb = struct.pack('<28s12sHHHHLLLLLL8x128s128sBBxx', b'Sony PS2 Memory Card Format ', b'1.2.0.0',
                     512, 2, 16, 0xFF00,          # page size, pages a cluster, pages an erase block
                     8192, 41, 8135, 0,           # clusters, first and last allocatable, the root's cluster
                     1023, 1022, ifc, bad, 2, 0x52)  # backup blocks, lists, card type (PS2), flags
    return sb.ljust(8192, b'\xff')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('card')
    ap.add_argument('folder')
    ap.add_argument('--slot', default='mc0')
    a = ap.parse_args()
    source = os.path.join(a.card, a.slot)
    if os.path.isdir(a.folder):
        shutil.rmtree(a.folder)
    os.makedirs(a.folder)
    with open(os.path.join(a.folder, '_pcsx2_superblock'), 'wb') as f:
        f.write(superblock())
    for name in os.listdir(source):
        shutil.copytree(os.path.join(source, name), os.path.join(a.folder, name))
        print('copied', name)


if __name__ == '__main__':
    main()
