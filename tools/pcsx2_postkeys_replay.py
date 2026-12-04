"""Replay a Bozo route pad script in PCSX2 by posting key messages to its windows (no focus taken, no
virtual pad, no elevation), capturing the window with PrintWindow. PCSX2's Pad 1 keyboard bindings are
used (its PCSX2.ini: Cross K, Circle L, Square J, Triangle I, Start Return, Select Backspace, the D-pad
the arrow keys, the left stick W A S D, the right stick T F G H). Frames are real time (1/59.94 s) from launch, shifted by --offset (PCSX2's boot).
  python tools/pcsx2_postkeys_replay.py SCRIPT OUTDIR --until F [--offset 0]
         [--capture-from A --capture-to B --capture-every N]
"""
import argparse, ctypes, os, subprocess, sys, time
from ctypes import wintypes
sys.path.insert(0, os.path.dirname(__file__))
from pcsx2_vpad_replay import capture, PCSX2, ISO, FRAME

user32 = ctypes.windll.user32
user32.PostMessageW.argtypes = (wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM)
# Pad button -> (virtual key, scan code, extended)
KEYS = {'CROSS': (0x4B, 0x25, 0), 'CIRCLE': (0x4C, 0x26, 0), 'SQUARE': (0x4A, 0x24, 0), 'TRIANGLE': (0x49, 0x17, 0),
        'START': (0x0D, 0x1C, 0), 'SELECT': (0x08, 0x0E, 0), 'UP': (0x26, 0x48, 1), 'DOWN': (0x28, 0x50, 1),
        'LEFT': (0x25, 0x4B, 1), 'RIGHT': (0x27, 0x4D, 1), 'L1': (0x51, 0x10, 0), 'R1': (0x45, 0x12, 0),
        'L2': (0x31, 0x02, 0), 'R2': (0x33, 0x04, 0), 'L3': (0x32, 0x03, 0), 'R3': (0x34, 0x05, 0),
        'LUP': (0x57, 0x11, 0), 'LLEFT': (0x41, 0x1E, 0), 'LDOWN': (0x53, 0x1F, 0), 'LRIGHT': (0x44, 0x20, 0),
        'RUP': (0x54, 0x14, 0), 'RLEFT': (0x46, 0x21, 0), 'RDOWN': (0x47, 0x22, 0), 'RRIGHT': (0x48, 0x23, 0)}

def parse(text):
    """A Bozo pad script (frame:NAME[+NAME]/duration, ...) as (frame, duration, name) presses."""
    presses = []
    for item in text.replace('\n', ',').split(','):
        item = item.strip()
        if not item or item.startswith('#'):
            continue
        frame, rest = item.split(':')
        names, _, duration = rest.partition('/')
        for name in names.split('+'):
            if name not in KEYS:
                raise ValueError(f'no key for {name!r} in {item!r}')
            presses.append((int(frame), int(duration or 1), name))
    return presses

def windows_of(pid):
    found = []
    @ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    def child(h, _):
        found.append(h)
        return True
    @ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    def top(h, _):
        p = wintypes.DWORD(); user32.GetWindowThreadProcessId(h, ctypes.byref(p))
        if p.value == pid and user32.IsWindowVisible(h):
            found.append(h)
            user32.EnumChildWindows(h, child, 0)
        return True
    user32.EnumWindows(top, 0)
    return found

def main_window(pid):
    for h in windows_of(pid):
        if user32.GetParent(h) == 0 and user32.GetWindowTextLengthW(h) > 0:
            return h
    return None

def post(hwnds, name, down):
    vk, scan, ext = KEYS[name]
    lparam = 1 | (scan << 16) | (ext << 24) | (0 if down else 0xC0000000)
    for h in hwnds:
        user32.PostMessageW(h, 0x100 if down else 0x101, vk, lparam)

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('script'); ap.add_argument('outdir')
    ap.add_argument('--until', type=int, required=True)
    ap.add_argument('--offset', type=int, default=0)
    ap.add_argument('--capture-from', type=int, default=0); ap.add_argument('--capture-to', type=int, default=None)
    ap.add_argument('--capture-every', type=int, default=60)
    a = ap.parse_args()
    os.makedirs(a.outdir, exist_ok=True)
    presses = [p for p in parse(open(a.script, encoding='utf-8').read()) if p[0] < a.until]
    events = []
    for start, duration, name in presses:
        events += [(start, name, True), (start + duration, name, False)]
    to = a.capture_to if a.capture_to is not None else a.until
    events += [(f, None, None) for f in range(a.capture_from, to + 1, a.capture_every)]
    events.sort(key=lambda e: (e[0], e[1] is None))
    proc = subprocess.Popen([PCSX2, '-fastboot', '--', ISO]); t0 = time.perf_counter()
    try:
        for frame, name, down in events:
            due = t0 + (frame + a.offset) * FRAME
            while (now := time.perf_counter()) < due: time.sleep(min(0.005, due - now))
            if name is None:
                h = main_window(proc.pid)
                if h: capture(h, os.path.join(a.outdir, f'pcsx2_{frame:06d}.png'))
                continue
            post(windows_of(proc.pid), name, down)
    finally:
        proc.kill()
    print('done', a.outdir)

if __name__ == '__main__':
    main()
