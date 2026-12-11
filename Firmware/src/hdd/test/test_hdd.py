#!/usr/bin/env python3
"""End-to-end test of the Briel card hard disk: real 6502 code, real firmware.

* hdd/hddrom.h  (slot ROM) and hdd/hddutil.h (disk manager) run in py65.
* hdd.c + diskio.c + FatFs run natively (libhddhost.so, see Makefile) on a
  FAT32 image file standing in for the SD card.
* Monitor ROM routines used by the 6502 code are emulated in Python, with a
  real 40-column text page so the disk manager's screen can be checked.

Run:  make && python3 test_hdd.py      (needs py65, gcc, mkfs.fat)
"""
import ctypes
import os
import random
import re
import struct
import subprocess
import sys
import tempfile

from py65.devices.mpu6502 import MPU
from py65.memory import ObservableMemory

HERE = os.path.dirname(os.path.abspath(__file__))
SLOT = 7
IO = 0xC080 + SLOT * 16
ROMBASE = 0xC000 + SLOT * 256
STOP = 0xFFF0           # return-address trap

lib = ctypes.CDLL(os.path.join(HERE, 'libhddhost.so'))
lib.host_insert_card.argtypes = [ctypes.c_char_p]
lib.host_mkdir.argtypes = [ctypes.c_char_p]
lib.host_write_file.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_uint32]
lib.host_read_file.argtypes = [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32]
lib.host_bus.argtypes = [ctypes.c_uint16, ctypes.c_int, ctypes.c_uint8]
lib.host_bus.restype = ctypes.c_uint8
lib.host_peek.argtypes = [ctypes.c_uint16]
lib.host_peek.restype = ctypes.c_uint8

fails = 0


def check(name, cond, detail=''):
    global fails
    print(('PASS ' if cond else 'FAIL ') + name + ('' if cond else '   ' + str(detail)))
    if not cond:
        fails += 1


# ---------------------------------------------------------------------------
# SD card image
# ---------------------------------------------------------------------------

def make_card(path, files):
    with open(path, 'wb') as f:
        f.truncate(64 * 1024 * 1024)
    subprocess.run(['mkfs.fat', '-F', '32', '-S', '512', path],
                   check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    assert lib.host_insert_card(path.encode()) == 0
    assert lib.host_mount() == 0
    assert lib.host_mkdir(b'/A2') == 0
    assert lib.host_mkdir(b'/A2/SUBDIR.PO') == 0     # directories are ignored
    for name, data in files:
        assert lib.host_write_file(name.encode(), data, len(data)) == 0, name


def read_file(path, offset=0, length=512):
    buf = ctypes.create_string_buffer(length)
    n = lib.host_read_file(path.encode(), offset, buf, length)
    return None if n < 0 else buf.raw[:n]


def prodos_image(blocks, seed):
    rnd = random.Random(seed)
    data = bytearray(rnd.getrandbits(8) for _ in range(blocks * 512))
    data[0] = 0x01
    return data


def two_mg(body, locked):
    hdr = bytearray(64)
    hdr[0:4] = b'2IMG'
    hdr[4:8] = b'TEST'
    struct.pack_into('<HHIIIII', hdr, 8, 64, 1, 1, 0x80000000 if locked else 0,
                     len(body) // 512, 64, len(body))
    return bytes(hdr) + bytes(body)


# ---------------------------------------------------------------------------
# Apple II model: memory, card registers, monitor ROM routines
# ---------------------------------------------------------------------------

def text_addr(row):
    return 0x400 + (row & 7) * 0x80 + (row >> 3) * 0x28


class Apple:
    def __init__(self):
        mem = ObservableMemory()
        self.mem = mem
        for i in range(256):
            mem[ROMBASE + i] = lib.host_peek(ROMBASE + i)
        self.keys = []
        self.armed_reads = 0

        def on_read(addr):
            if self.in_write:
                return None
            v = lib.host_bus(addr, 0, 0)
            if addr == IO + 0xC and v & 0x80:
                lib.hdd_task()        # "core 0" finishes while we poll
            return v

        def on_write(addr, val):
            # NMOS 6502 "STA abs,X" dummy read first
            self.in_write = True
            lib.host_bus(addr, 0, 0)
            self.in_write = False
            lib.host_bus(addr, 1, val)
            return None

        self.in_write = False
        mem.subscribe_to_read(range(IO + 0xC, IO + 0x10), on_read)
        mem.subscribe_to_write(range(IO + 0xC, IO + 0x10), on_write)
        self.mpu = MPU(memory=mem)
        self.home()

        self.traps = {
            0xFF58: lambda: None,            # IORTS
            0xFE93: lambda: None,            # SETVID
            0xFE89: lambda: None,            # SETKBD
            0xFB2F: self.home,               # INIT (text mode, full window)
            0xFC58: self.home,               # HOME
            0xFC22: self.vtab,               # VTAB
            0xFC9C: self.clreol,             # CLREOL
            0xFDED: self.cout,               # COUT
            0xFD8E: lambda: self.cout(0x8D),  # CROUT
            0xFDDA: self.prbyte,             # PRBYTE
            0xFD0C: self.rdkey,              # RDKEY
        }

    # --- monitor routines -------------------------------------------------
    def home(self):
        for r in range(24):
            for c in range(40):
                self.mem[text_addr(r) + c] = 0xA0
        self.mem[0x24] = 0
        self.mem[0x25] = 0

    def vtab(self):
        pass

    def clreol(self):
        r, c = self.mem[0x25], self.mem[0x24]
        for x in range(c, 40):
            self.mem[text_addr(r) + x] = 0xA0

    def cout(self, a=None):
        if a is None:
            a = self.mpu.a
        r, c = self.mem[0x25], self.mem[0x24]
        if a == 0x8D:
            c, r = 0, min(r + 1, 23)
        else:
            self.mem[text_addr(r) + c] = a | 0x80
            c += 1
            if c >= 40:
                c, r = 0, min(r + 1, 23)
        self.mem[0x24], self.mem[0x25] = c, r

    def prbyte(self):
        for ch in '%02X' % self.mpu.a:
            self.cout(ord(ch) | 0x80)

    def rdkey(self):
        if not self.keys:
            raise WaitingForKey()
        self.mpu.a = ord(self.keys.pop(0)) | 0x80

    def screen(self):
        return [''.join(chr(self.mem[text_addr(r) + c] & 0x7F) for c in range(40)).rstrip()
                for r in range(24)]

    # --- running ----------------------------------------------------------
    def run(self, stops, limit=3_000_000):
        mpu = self.mpu
        for _ in range(limit):
            pc = mpu.pc
            if pc in stops:
                return pc
            trap = self.traps.get(pc)
            if trap:
                trap()
                # RTS
                lo = self.mem[0x100 + ((mpu.sp + 1) & 0xFF)]
                hi = self.mem[0x100 + ((mpu.sp + 2) & 0xFF)]
                mpu.sp = (mpu.sp + 2) & 0xFF
                mpu.pc = ((hi << 8) | lo) + 1
                continue
            mpu.step()
        raise RuntimeError('timeout at PC=%04X' % mpu.pc)

    def call(self, addr, stops):
        """JSR to addr with a return trap at STOP."""
        mpu = self.mpu
        mpu.sp = 0xFF
        ret = STOP - 1
        self.mem[0x1FF] = ret >> 8
        self.mem[0x1FE] = ret & 0xFF
        mpu.sp = 0xFD
        mpu.pc = addr
        return self.run(stops | {STOP})

    def driver(self, cmd, unit, buf, block):
        m = self.mem
        m[0x42], m[0x43] = cmd, unit
        m[0x44], m[0x45] = buf & 0xFF, buf >> 8
        m[0x46], m[0x47] = block & 0xFF, block >> 8
        self.call(ROMBASE + m[ROMBASE + 0xFF], set())
        return self.mpu.p & 1, self.mpu.a, self.mpu.x, self.mpu.y

    def boot(self):
        self.mem[0x00], self.mem[0x01] = 0x00, 0xC0 + SLOT
        self.mpu.sp = 0xFF
        self.mpu.pc = ROMBASE
        return self.run({0x0801, 0xFABA, 0xE000})


class WaitingForKey(Exception):
    pass


def run_ui(apple, keys, start=False):
    """Feed keys to the disk manager until it waits for more input.

    The manager itself is entered at $0801, so $0801 only counts as
    "booted something" once it is running (start=False).
    """
    apple.keys.extend(keys)
    stops = {0xFABA, 0xE000, STOP} | (set() if start else {0x0801})
    try:
        return apple.run(stops)
    except WaitingForKey:
        return None


def start_manager(apple):
    """CALL $Cn09 from BASIC."""
    apple.mpu.sp = 0xFF
    ret = STOP - 1
    apple.mem[0x1FF], apple.mem[0x1FE] = ret >> 8, ret & 0xFF
    apple.mpu.sp = 0xFD
    apple.mpu.pc = ROMBASE + 9
    return run_ui(apple, [], start=True)


# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------

def main():
    tmp = tempfile.mkdtemp()
    card = os.path.join(tmp, 'sd.img')

    hdd1 = prodos_image(280, 1)
    games = prodos_image(1600, 2)
    ro_body = prodos_image(100, 3)
    big = prodos_image(65535, 4)
    make_card(card, [
        ('/A2/HDD1.PO', bytes(hdd1)),
        ('/A2/Games Collection.hdv', bytes(games)),
        ('/A2/Locked.2mg', two_mg(ro_body, locked=True)),
        ('/A2/README.TXT', b'not an image'),
        ('/A2/._HDD1.PO', b'macos junk'),
        ('/A2/Big Volume.po', bytes(big)),
    ])

    lib.hdd_rom_install()
    lib.hdd_init()
    apple = Apple()

    m = apple.mem
    check('ROM signature', [m[ROMBASE + i] for i in (1, 3, 5, 7)] == [0x20, 0x00, 0x03, 0x3C])
    check('ROM CnFF entry', m[ROMBASE + 0xFF] < 0xEC)

    # ---- boot and block driver against the real firmware ---------------
    check('boot -> $0801', apple.boot() == 0x0801)
    check('boot block = HDD1.PO block 0', bytes(m[0x800:0xA00]) == bytes(hdd1[:512]))
    check('boot X = slot*16', apple.mpu.x == SLOT * 16)

    c, a, x, y = apple.driver(0, SLOT * 16, 0, 0)
    check('STATUS drive 1 = 280 blocks', (c, a, x | y << 8) == (0, 0, 280), (c, a, x, y))

    c, a, _, _ = apple.driver(1, SLOT * 16, 0x2000, 279)
    check('READ last block', c == 0 and bytes(m[0x2000:0x2200]) == bytes(hdd1[279 * 512:]))

    data = bytes(random.Random(9).getrandbits(8) for _ in range(512))
    for i, b in enumerate(data):
        m[0x3000 + i] = b
    c, a, _, _ = apple.driver(2, SLOT * 16, 0x3000, 42)
    check('WRITE block 42', (c, a) == (0, 0), (c, a))
    c, a, _, _ = apple.driver(1, SLOT * 16, 0x4000, 42)
    check('READ back block 42', c == 0 and bytes(m[0x4000:0x4200]) == data)
    check('block 42 on the SD card', read_file('/A2/HDD1.PO', 42 * 512) == data)

    c, a, _, _ = apple.driver(1, SLOT * 16, 0x2000, 280)
    check('READ past end -> $27', (c, a) == (1, 0x27), (c, a))
    c, a, _, _ = apple.driver(1, 0x80 | SLOT * 16, 0x2000, 0)
    check('drive 2 empty -> $28', (c, a) == (1, 0x28), (c, a))

    # A one-off SD glitch is retried transparently
    lib.host_fail_after(0, 1)
    c, a, _, _ = apple.driver(1, SLOT * 16, 0x2000, 7)
    check('transient SD error is retried', c == 0 and bytes(m[0x2000:0x2200]) == bytes(hdd1[7 * 512:8 * 512]), (c, a))
    c, a, _, _ = apple.driver(1, SLOT * 16, 0x2000, 8)
    check('drive fine after a glitch', c == 0 and bytes(m[0x2000:0x2200]) == bytes(hdd1[8 * 512:9 * 512]), (c, a))

    # A persistent failure reports an I/O error; rescanning recovers
    lib.host_fail_after(0, 0)
    c, a, _, _ = apple.driver(1, SLOT * 16, 0x2000, 7)
    lib.host_fail_after(-1, 0)
    check('persistent SD error -> $27', (c, a) == (1, 0x27), (c, a))
    lib.hdd_init()
    c, a, _, _ = apple.driver(1, SLOT * 16, 0x2000, 8)
    check('remount recovers', c == 0 and bytes(m[0x2000:0x2200]) == bytes(hdd1[8 * 512:9 * 512]), (c, a))

    # ---- disk manager ----------------------------------------------------
    start_manager(apple)
    scr = apple.screen()
    print('\n'.join('    |' + l for l in scr[:12]))
    check('manager title', scr[0].startswith('BRIEL CARD DISK MANAGER') and scr[0].endswith('SLOT 7'), scr[0])
    check('manager D1', scr[1].startswith('D1: HDD1.PO') and scr[1].endswith('140K'), scr[1])
    check('manager D2 empty', scr[2] == 'D2: -', scr[2])
    names = [l[5:33].rstrip() for l in scr[4:20] if l.strip()]
    check('image list (filtered, directory order)',
          names == ['HDD1.PO', 'GAMES COLLECTION.HDV', 'LOCKED.2MG', 'BIG VOLUME.PO'], names)
    check('D1 marker on HDD1.PO', scr[4][:5] == ' A 1 ', scr[4])
    check('size column', scr[5].endswith('800K') and scr[7].endswith('32767K'), (scr[5], scr[7]))

    # Put "Games Collection.hdv" in drive 2
    run_ui(apple, ['b', '2'])
    scr = apple.screen()
    check('mount B in drive 2', scr[2].startswith('D2: GAMES COLLECTION.HDV'), scr[2])
    check('D2 marker', scr[5][:5] == ' B 2 ', scr[5])
    cfg = read_file('/A2/CONFIG.TXT')
    check('CONFIG.TXT saved',
          cfg == b'HDD1=/A2/HDD1.PO\r\nHDD2=/A2/Games Collection.hdv\r\n', cfg)

    # Moving HDD1.PO to drive 2 must not leave it open twice
    run_ui(apple, ['A', '2'])
    scr = apple.screen()
    check('move A to drive 2', scr[1] == 'D1: -' and scr[2].startswith('D2: HDD1.PO'), scr[1:3])

    # Locked 2MG in drive 1, eject drive 2
    run_ui(apple, ['C', '1', 'X', '2'])
    scr = apple.screen()
    check('locked 2MG shows R/O', scr[1].startswith('D1: LOCKED.2MG (R/O)'), scr[1])
    check('eject drive 2', scr[2] == 'D2: -', scr[2])
    check('CONFIG.TXT after eject', read_file('/A2/CONFIG.TXT') == b'HDD1=/A2/Locked.2mg\r\nHDD2=\r\n')

    # Cancel and invalid keys change nothing
    run_ui(apple, ['A', '\x1b', 'Z', '9'])
    check('cancel keeps drives', apple.screen()[1].startswith('D1: LOCKED.2MG'))

    # ESC: disarm and boot drive 1 (the 2MG, data after its 64-byte header)
    pc = run_ui(apple, ['\x1b'])
    check('ESC boots drive 1', pc == 0x0801, '%s' % pc)
    check('boot block from 2MG payload', bytes(m[0x800:0xA00]) == bytes(ro_body[:512]))

    c, a, _, _ = apple.driver(2, SLOT * 16, 0x3000, 1)
    check('write to locked 2MG -> $2B', (c, a) == (1, 0x2B), (c, a))

    # ---- persistence across a power cycle -------------------------------
    lib.hdd_init()
    c, a, x, y = apple.driver(0, SLOT * 16, 0, 0)
    check('power cycle: D1 from CONFIG.TXT', (c, x | y << 8) == (0, 100), (c, a, x, y))
    c, a, _, _ = apple.driver(0, 0x80 | SLOT * 16, 0, 0)
    check('power cycle: D2 stays ejected', (c, a) == (1, 0x28), (c, a))

    # ---- reset while the manager is armed -------------------------------
    start_manager(apple)
    lib.hdd_apple_reset()
    check('reset disarms the manager', apple.boot() == 0x0801 and bytes(m[0x800:0xA00]) == bytes(ro_body[:512]))

    # ---- rescan with no card -------------------------------------------
    start_manager(apple)
    lib.host_remove_card()
    run_ui(apple, ['R'])
    scr = apple.screen()
    check('rescan without card', 'NO SD CARD' in scr[5] and scr[1] == 'D1: -', scr[:6])
    pc = run_ui(apple, ['\r'])
    check('boot with no card -> next slot', pc == 0xFABA, '%s' % pc)

    # ---- card inserted later is picked up --------------------------------
    lib.host_insert_card(card.encode())
    lib.host_advance_ms(2500)
    lib.hdd_task()
    c, a, x, y = apple.driver(0, SLOT * 16, 0, 0)
    check('late card insert mounts', (c, x | y << 8) == (0, 100), (c, a, x, y))

    print('\n%d failure(s)' % fails)
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())
