#!/usr/bin/env python3
"""Run a DOS program on an emulated PC whose IBM PGC runs IBM's firmware.

    python3 tests/ibmpgc.py --roms pgc_roms [options] PGCIMG.EXE [ARGS...]

Two CPUs run on the unicorn emulator (pip install unicorn):

- the PC, in real mode, with a minimal DOS (EXE loader, files, memory,
  keyboard, console), the BIOS timer tick and port 61h;
- the PGC's 8088, running the 1984 IBM firmware, with the board hardware
  that the firmware uses (LUT, display and mode registers, the write modes
  that fill up to 20 pels at once and the nibble write enables, a vertical
  interrupt every 1/60 s).

The PC reaches the PGC's 2 KB RAM through the communication area at
C6000h-C63FFh.  While the PC accesses it, the PGC's 8088 is held, as on the
real board; the PGC runs while the PC executes other instructions and I/O.
Files the program opens are looked up in the current directory.  The first
key the program waits for is answered after the board has finished what was
queued (--out saves the screen at that moment).

The ROMs are IBM copyright and are not included: put 6137323.u44 (CRC32
f564f342) and 6137322.u43 (5e6cc82f) in the --roms directory.  They match
MAME's "pgc" ROMs.

Options: --emu (CGA emulator jumper on: the PGC starts as the PC's display),
--stuck (leave the board inside an unfinished IMAGEW first), --wedged
(leave its reply ring full of unread replies, with commands still queued
behind them, so the firmware waits for the PC to read), --nowarm (writes
to the warm restart flag are lost), --race NS (an access that starts within
NS nanoseconds of the previous one is cut short: the write is lost, the read
returns FFh, as when a fast PC catches the PGC still giving its bus back;
instruction time is not counted, so this is the harshest case), --flaky N
(every Nth access is cut short the same way), --burst K (with --flaky, K
accesses in a row are cut short each time, as while the board is busy), --fail P
(each access is cut short with probability P percent; with --fail-from N, only
from the Nth access on), --esc-after N (Esc is pressed after N board
accesses), --rubbish ff|random|bus (what
a read that was cut short returns: FFh, a random byte, or the last value on
the data bus), --runs N (run the program N
times in a row; the PGC keeps its state between runs), --desync (the
firmware's record of the display, byte 4A8h, says "picture" while the
emulator is on show, as when a warm restart cuts a display switch short),
--shadow ro|rw
(BIOS shadowing of C0000h-C7FFFh: reads from a stale copy, writes lost too
with rw), --mips (PC speed, default 5: a 386), --seconds (give up after this
much simulated time), --log FILE (the program's standard output is sent to
FILE, as with "> FILE" in DOS; the screen and the file are shown at the end),
--env NAME=VALUE (add to the program's environment; may be repeated).
With --modes and no program, the PGC's 8088 instead makes the write mode and
nibble checks of IBM's display memory test on the model and reports them.

Each run ends with a summary, which also says how many command bytes the
board was handed that were not what the PC last wrote there, and how many
bytes the PC wrote over in the command ring before the board had run them.
Both must be 0.

Copyright (c) 2026 trguhq.  The PGC hardware model is adapted from
pgc-gremlin's verilog/pgc_trace.py, which is licensed under the Creative
Commons Attribution-ShareAlike 4.0 International License, and so is this
file.
"""
import argparse
import os
import random
import struct
import sys
from unicorn import (Uc, UcError, UC_ARCH_X86, UC_MODE_16, UC_HOOK_INTR, UC_HOOK_INSN,
                     UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE)
from unicorn.x86_const import (UC_X86_REG_AX, UC_X86_REG_BX, UC_X86_REG_CX, UC_X86_REG_DX,
                               UC_X86_REG_CS, UC_X86_REG_IP, UC_X86_REG_SP, UC_X86_REG_SS,
                               UC_X86_REG_DS, UC_X86_REG_ES, UC_X86_REG_EFLAGS,
                               UC_X86_INS_IN, UC_X86_INS_OUT)

ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
ap.add_argument("--roms", required=True)
ap.add_argument("--emu", action="store_true")
ap.add_argument("--stuck", action="store_true")
ap.add_argument("--wedged", action="store_true")
ap.add_argument("--nowarm", action="store_true")
ap.add_argument("--race", type=float, default=0.0)
ap.add_argument("--flaky", type=int, default=0)
ap.add_argument("--burst", type=int, default=1)
ap.add_argument("--fail", type=float, default=0.0)
ap.add_argument("--fail-from", type=int, default=0)
ap.add_argument("--esc-after", type=int, default=0)
ap.add_argument("--runs", type=int, default=1)
ap.add_argument("--desync", action="store_true")
ap.add_argument("--shadow", choices=("ro", "rw"))
ap.add_argument("--mips", type=float, default=5.0)
ap.add_argument("--seconds", type=float, default=120.0)
ap.add_argument("--log")
ap.add_argument("--rubbish", choices=("ff", "random", "bus"), default="ff")
ap.add_argument("--env", action="append", default=[])
ap.add_argument("--out")
ap.add_argument("--modes", action="store_true")
ap.add_argument("program", nargs="?")
ap.add_argument("args", nargs=argparse.REMAINDER)
a = ap.parse_args()
if not a.modes and not a.program:
    ap.error("the program to run is missing")

PGC_MIPS = 0.7                          # an 8 MHz 8088: instructions per us
FRAME = int(PGC_MIPS * 16683)           # instructions per 60 Hz frame


def say(*x):
    print("ibmpgc:", *x)
    sys.stdout.flush()


# ------------------------------------------------------------------ the PGC
lo = open(os.path.join(a.roms, "6137323.u44"), "rb").read()
hi = open(os.path.join(a.roms, "6137322.u43"), "rb").read()
pg = Uc(UC_ARCH_X86, UC_MODE_16)
pg.mem_map(0x00000, 0x10000)            # ROM: U44 then U43
pg.mem_write(0, lo + hi)
pg.mem_map(0x28000, 0x1000)             # 2 KB RAM; the PC sees 28000-283FF
pg.mem_map(0x80000, 0x80000)            # display memory, 1 KB a line,
for line in range(512):                 # except U43 at offsets 300-3FF
    base = 0x80000 + line * 1024 + 0x300
    pg.mem_write(base, bytes(hi[(base + i) & 0x7FFF] for i in range(0x100)))
pg.mem_map(0x18000, 0x8000)             # emulator RAM
P = {"mode": 0, "nibble": 6, "fix": None, "param": [0] * 16, "lut": bytearray(512),
     "func": 0, "since_irq": 0, "irq": False, "budget": 0.0, "dead": None}


def hw_read(u, off, size, base):
    addr = base + off
    v = 0xFF
    if 0x10000 <= addr < 0x10020:       # state length memory
        v = P["param"][(addr - 0x10000) >> 1]
    elif addr == 0x38001:               # bit 7: emulator jumper, bit 4: EM0H
        v = 0x80 if a.emu else 0xFF
    elif addr in (0x38000, 0x3C000, 0x3C001):
        v = 0
    return v | (v << 8) if size == 2 else v


def hw_write(u, off, size, val, base):
    addr = base + off
    if 0x10000 <= addr < 0x10020:
        P["param"][(addr - 0x10000) >> 1] = val & 0xFF
    for i in range(size):               # A14-13 = 01: MODE and NIBBLE
        if 0x32000 <= addr + i < 0x34000:
            if (addr + i) & 1:          # NIBBLE (odd): bit 2 = high nibble
                P["nibble"] = (val >> (8 * i)) & 0xFF   # written, bit 1 = low
            else:                       # MODE (even): the address is the data,
                P["mode"] = ((addr + i) >> 1) & 15  # A4-A1 (A5 = BOARDEN)
    if 0x30000 <= addr < 0x30200:       # LUT: even byte R<<4|G, odd byte B
        for i in range(size):
            P["lut"][addr - 0x30000 + i] = (val >> (8 * i)) & 0xFF
    if addr == 0x34000:                 # FUNCTION: bit 1 = high-function
        P["func"] = val & 0xFF


for base, size in [(0x10000, 0x1000), (0x30000, 0x10000)]:
    pg.mmio_map(base, size, hw_read, base, hw_write, base)

# Write modes (pgc-gremlin's model of the memory card).  A line's pels form
# groups of 20: 5 banks of 4 lanes, pel x in bank (x / 4) mod 5, lane x mod 4.
# MODE bits 3-2 choose the banks a write goes to (the target's, all five, up
# to the target's, from the target's on) and bits 1-0 the lanes in each of
# them, the same way; every pel chosen gets the byte.  IBM's display memory
# test writes pel 6 in modes 1, 2, 3, 5, 9 and 13 and expects pels 4-7, 4-6,
# 6-7, 0-19, 0-7 and 4-19.  NIBBLE can keep either half of every pel chosen.
SPAN = ((0, 0), (1, 1), (1, 0), (0, 1))   # MODE field: (from 0?, to the end?)
KEEP = (0xFF, 0xF0, 0x0F, 0x00)         # bits kept, by NIBBLE bits 2-1


def pels(addr, d):
    """One byte written to display memory at addr, as the memory card does."""
    off = addr - 0x80000
    x, m = off & 1023, P["mode"]
    if x >= 640:                        # beyond the memory card's 640 pels
        m = 0
    keep = KEEP[(P["nibble"] >> 1) & 3]
    group = addr - x % 20
    bank, lane = (x >> 2) % 5, x & 3
    lo, hi = SPAN[m >> 2]
    banks = range(0 if lo else bank, 5 if hi else bank + 1)
    lo, hi = SPAN[m & 3]
    lanes = slice(0 if lo else lane, 4 if hi else lane + 1)
    for b in banks:
        word = bytearray(pg.mem_read(group + 4 * b, 4))
        word[lanes] = bytes(o & keep | d & ~keep for o in word[lanes])
        pg.mem_write(group + 4 * b, bytes(word))


def vram_fix(*_):
    """Unicorn stores the CPU's own value after vram_w: put the right one back
    before anything can see it."""
    if P["fix"]:
        pg.mem_write(*P["fix"])
        P["fix"] = None


def vram_w(u, access, addr, size, value, data):
    """Write modes and nibble enables: one CPU write can change up to 20 pels."""
    vram_fix()
    if P["mode"] == 0 and P["nibble"] & 6 == 6:
        return                          # one pel, all bits: a plain write
    for i in range(size):               # an 8088 writes a word as two bytes
        pels(addr + i, (value >> (8 * i)) & 0xFF)
    now = bytes(pg.mem_read(addr, size))
    if now != (value & ((1 << (8 * size)) - 1)).to_bytes(size, "little"):
        P["fix"] = (addr, now)


pg.hook_add(UC_HOOK_MEM_WRITE, vram_w, begin=0x80000, end=0xFFFFF)
pg.hook_add(UC_HOOK_MEM_READ, vram_fix, begin=0x80000, end=0xFFFFF)


def check_modes():
    """--modes: the PGC's 8088 makes the write mode and nibble checks of IBM's
    display memory test.  Returns the number that went wrong."""
    pg.mem_write(0x28000, b"\x88\x07\x8A\x07")    # mov [bx],al; mov al,[bx]
    pg.reg_write(UC_X86_REG_CS, 0x2800)

    def put(addr, v=0):
        pg.reg_write(UC_X86_REG_DS, addr >> 4)
        pg.reg_write(UC_X86_REG_BX, addr & 15)
        pg.reg_write(UC_X86_REG_AX, v)
        pg.emu_start(0x28000, 0x28002)

    def get(addr):
        pg.reg_write(UC_X86_REG_DS, addr >> 4)
        pg.reg_write(UC_X86_REG_BX, addr & 15)
        pg.emu_start(0x28002, 0x28004)
        return pg.reg_read(UC_X86_REG_AX) & 0xFF

    def run(reg, nib, under, d, line):
        put(0x32001, 6)                 # mode 0, both nibbles: set pels 0-23
        put(0x32000)
        for x in range(24):
            put(line + x, under)
        put(reg)
        put(0x32001, nib)
        put(line + 6, d)                # pel 6, as IBM's test
        pels = [get(line + x) for x in range(24)]
        vram_fix()
        return pels, bytes(pg.mem_read(line, 24))

    bad = 0
    for n, (mode, first, last) in enumerate(((1, 4, 7), (2, 4, 6), (3, 6, 7), (5, 0, 19),
                                             (9, 0, 7), (13, 4, 19))):
        for k, reg in enumerate((0x32000 + 2 * mode, 0x32020 + 2 * mode)):  # BOARDEN off, on
            line = 0x80000 + 1024 * (2 * n + k)
            got, mem = run(reg, 6, 0, 0xA5, line)
            ok = got == [0xA5 if first <= x <= last else 0 for x in range(24)] and got == list(mem)
            hit = [x for x in range(24) if got[x]]
            say("MODE %05X (mode %d): pels %d-%d written%s" % (
                reg, mode, hit[0], hit[-1], "" if ok else ", wrong: IBM's test expects %d-%d" % (first, last)))
            bad += not ok
    for nib, d, want in ((4, 0x55, 0x5F), (2, 0x55, 0xF5)):
        got, mem = run(0x32000, nib, 0xFF, d, 0x80000 + 1024 * 12)
        ok = got[6] == mem[6] == want and got[:6] + got[7:] == [0xFF] * 23
        say("NIBBLE %02X: %02X written over FF reads %02X%s" % (
            nib, d, got[6], "" if ok else ", wrong: expected %02X" % want))
        bad += not ok
    say("write modes and nibble enables: %s" % ("as IBM's test expects" if not bad else "%d wrong" % bad))
    return bad


if a.modes:
    sys.exit(1 if check_modes() else 0)
pg.reg_write(UC_X86_REG_CS, 0xF000)     # reset vector
pg.reg_write(UC_X86_REG_IP, 0xFFF0)


def pgc_run(n):
    """Run the PGC n instructions, with a vertical interrupt each frame."""
    while n > 0 and P["dead"] is None:
        k = min(n, FRAME - P["since_irq"])
        cs, ip = pg.reg_read(UC_X86_REG_CS), pg.reg_read(UC_X86_REG_IP)
        try:
            pg.emu_start(cs * 16 + ip, 0xFFFFFF, count=k)
            vram_fix()
        except UcError as e:
            P["dead"] = "%s at %04x:%04x" % (e, pg.reg_read(UC_X86_REG_CS), pg.reg_read(UC_X86_REG_IP))
            say("PGC firmware stopped:", P["dead"])
            return
        n -= k
        P["since_irq"] += k
        if P["since_irq"] >= FRAME:
            P["since_irq"] = 0
            P["irq"] = True
        if P["irq"]:
            fl = pg.reg_read(UC_X86_REG_EFLAGS)
            if fl & 0x200:
                cs, ip = pg.reg_read(UC_X86_REG_CS), pg.reg_read(UC_X86_REG_IP)
                sp, ss = pg.reg_read(UC_X86_REG_SP), pg.reg_read(UC_X86_REG_SS)
                for w in (fl, cs, ip):
                    sp = (sp - 2) & 0xFFFF
                    pg.mem_write(ss * 16 + sp, w.to_bytes(2, "little"))
                pg.reg_write(UC_X86_REG_SP, sp)
                pg.reg_write(UC_X86_REG_EFLAGS, fl & ~0x300)
                vec = pg.mem_read(0x40 * 4, 4)
                pg.reg_write(UC_X86_REG_CS, int.from_bytes(vec[2:4], "little"))
                pg.reg_write(UC_X86_REG_IP, int.from_bytes(vec[0:2], "little"))
                P["irq"] = False


def comm(o):
    return pg.mem_read(0x28000 + (o & 0x3FF), 1)[0]


pgc_run(int(PGC_MIPS * 1500000))        # power-up: self-test and start-up
say("PGC ready: 300-30F", bytes(pg.mem_read(0x28300, 16)).hex(" "),
    " 3F8-3FF", bytes(pg.mem_read(0x283F8, 8)).hex(" "))
if a.stuck:                             # an earlier program stopped mid-IMAGEW
    wp = comm(0x300)
    for b in (0x43, 0x58, 0x20, 0xD9, 0, 0, 0, 0, 0x7F, 0x02, 0x83, 1, 2, 3, 4):
        pg.mem_write(0x28000 + wp, bytes([b]))
        wp = (wp + 1) & 255
    pg.mem_write(0x28300, bytes([wp]))
    pgc_run(int(PGC_MIPS * 200000))
if a.wedged:                            # reply ring full, commands still queued
    wp = comm(0x300)
    stream = b"CX " + b"\xD8\x00\x00\x00\x00\x7F\x02" * 40   # IMAGER: read back a line
    for b in stream:
        while ((wp + 1) & 255) == comm(0x301):
            pg.mem_write(0x28300, bytes([wp])); pgc_run(5000)
        pg.mem_write(0x28000 + wp, bytes([b]))
        wp = (wp + 1) & 255
    pg.mem_write(0x28300, bytes([wp]))
    pgc_run(int(PGC_MIPS * 300000))
    say("wedged: 300-30F", bytes(pg.mem_read(0x28300, 16)).hex(" "))
if a.desync:                            # the firmware believes its picture
    pg.mem_write(0x284A8, b"\x00")      # is shown (byte 4A8h = 0) while
    say("desync: 4A8h = 00 with the emulator on show")  # the emulator is
shadow = bytearray(pg.mem_read(0x28000, 0x400))  # what a BIOS shadow would hold

# ------------------------------------------------------------------- the PC
H = {"time": 0.0, "exit": None, "tick": 0, "accesses": 0, "keys": 0, "last": -1.0, "cut": 0,
     "screen": "", "commits": 0, "bus": 0xFF, "burst": 0, "wrong": 0, "overwrote": 0,
     "esc": 0}
want = bytearray(256)                   # what the PC meant to write in the command ring
RNG = random.Random(1)


def advance(us, pgc_runs=True):
    """Simulated time passes: the PGC runs and the BIOS tick advances."""
    H["time"] += us
    if pgc_runs:
        P["budget"] += us * PGC_MIPS
        if P["budget"] >= 48:
            n = int(P["budget"])
            P["budget"] -= n
            pgc_run(n)
    t = int(H["time"] / 54925.0)
    if t != H["tick"]:
        H["tick"] = t
        pc.mem_write(0x46C, struct.pack("<I", t & 0xFFFFFFFF))


def too_soon():
    """--race: an access that starts within a.race ns of the previous one
    ending finds the 8088 still answering the last HOLD, and is cut short."""
    soon = a.race and (H["time"] - H["last"]) * 1000.0 < a.race
    if a.flaky and H["accesses"] % a.flaky == 0:
        H["burst"] = a.burst                    # this and the next burst-1
    soon = soon or H["burst"] > 0 or (a.fail and H["accesses"] >= a.fail_from and
                                      RNG.random() * 100 < a.fail)
    H["burst"] -= 1
    H["cut"] += bool(soon)
    return soon


def cut_read():
    """What a read that was cut short returns (--rubbish)."""
    if a.rubbish == "random":
        return RNG.randrange(256)
    if a.rubbish == "bus":                      # the last value on the data bus
        return H["bus"]
    return 0xFF


def comm_read(u, off, size, data):
    if off >= 0x400:                    # nothing at C6400-C6FFF
        return 0xFF if size == 1 else 0xFFFF
    v = 0
    for i in range(size):               # an 8-bit card: a bus cycle a byte,
        H["accesses"] += 1              # with the PGC's 8088 held
        cut = too_soon()
        advance(1.0, pgc_runs=False)
        o = (off + i) & 0x3FF
        b = cut_read() if cut else shadow[o] if a.shadow else comm(o)
        H["bus"] = b
        v |= b << (8 * i)
        H["last"] = H["time"]
    return v


def comm_write(u, off, size, value, data):
    if off >= 0x400:
        return
    for i in range(size):
        H["accesses"] += 1
        cut = too_soon()
        advance(1.0, pgc_runs=False)
        H["last"] = H["time"]
        o, b = (off + i) & 0x3FF, (value >> (8 * i)) & 0xFF
        H["bus"] = b
        if o < 0x100:                   # the command ring: a byte the board
            r, w = comm(0x301), comm(0x300)     # has not run yet must not
            if (o - r) & 255 < (w - r) & 255:   # be written over
                H["overwrote"] += 1
            want[o] = b
        elif o == 0x300 and not cut and not a.shadow:
            for k in range(comm(0x300), comm(0x300) + ((b - comm(0x300)) & 255)):
                if comm(k & 255) != want[k & 255]:      # a byte handed over
                    H["wrong"] += 1                     # is not the PC's
        if cut or (a.nowarm and o == 0x307):    # lost
            continue
        if a.shadow == "rw":
            shadow[o] = b
        else:
            pg.mem_write(0x28000 + o, bytes([b]))




def port_in(u, port, size, data):
    advance(1.0)                        # an ISA I/O cycle; the PGC runs
    H["bus"] = 0x20 if port == 0x61 else 0xFF
    return H["bus"]


def port_out(u, port, size, value, data):
    advance(1.0)



def r(reg): return pc.reg_read(reg)
def w(reg, v): pc.reg_write(reg, v & 0xFFFF)


def carry(on, ax=None):
    fl = r(UC_X86_REG_EFLAGS)
    pc.reg_write(UC_X86_REG_EFLAGS, (fl | 1) if on else (fl & ~1))
    if ax is not None:
        w(UC_X86_REG_AX, ax)


def asciiz(seg, off):
    s, ad = b"", seg * 16 + off
    while pc.mem_read(ad, 1)[0]:
        s += bytes(pc.mem_read(ad, 1)); ad += 1
    return s.decode("latin1")


def keypress():
    """The user looks at the screen, then presses Enter."""
    H["keys"] += 1
    if H["keys"] > 1:
        return
    for _ in range(4000):               # let the board take what is queued
        if comm(0x300) == comm(0x301):
            break
        pgc_run(int(PGC_MIPS * 5000))
    pgc_run(int(PGC_MIPS * 100000))
    say("key pressed at %.1f s; PGC showing %s; 300-30F %s" % (
        H["time"] / 1e6, "its picture" if P["func"] & 2 else "the emulator",
        bytes(pg.mem_read(0x28300, 16)).hex(" ")))
    if a.out:
        fb = pg.mem_read(0x80000, 0x80000)
        pal = [bytes(((P["lut"][2 * i] >> 4) * 17, (P["lut"][2 * i] & 15) * 17,
                      (P["lut"][2 * i + 1] & 15) * 17)) for i in range(256)]
        with open(a.out, "wb") as f:
            f.write(b"P6 640 480 255\n")
            for y in range(480):
                f.write(b"".join(pal[p] for p in fb[y * 1024:y * 1024 + 640]))


def esc_due():
    """--esc-after N: Esc is pressed once N board accesses have been made."""
    return a.esc_after and not H["esc"] and H["accesses"] >= a.esc_after


def dos(ah):
    al = r(UC_X86_REG_AX) & 0xFF
    bx, cx, dx = r(UC_X86_REG_BX), r(UC_X86_REG_CX), r(UC_X86_REG_DX)
    ds, es = r(UC_X86_REG_DS), r(UC_X86_REG_ES)
    if ah == 0x30:                                  # version: DOS 5
        w(UC_X86_REG_AX, 0x0005); w(UC_X86_REG_BX, 0); w(UC_X86_REG_CX, 0)
    elif ah == 0x25:                                # set vector
        pc.mem_write(al * 4, struct.pack("<HH", dx, ds))
    elif ah == 0x35:                                # get vector
        o, s = struct.unpack("<HH", pc.mem_read(al * 4, 4))
        w(UC_X86_REG_BX, o); pc.reg_write(UC_X86_REG_ES, s)
    elif ah == 0x4A:                                # resize block
        others = [s for s in blocks if s > es]
        limit = (min(others) if others else 0xA000) - es
        if bx <= limit:
            blocks[es] = bx; carry(False)
        else:
            blocks[es] = limit; w(UC_X86_REG_BX, limit); carry(True, 8)
    elif ah == 0x48:                                # allocate
        ends = sorted((s, s + n) for s, n in blocks.items())
        found, best = None, 0
        for i, (s, e) in enumerate(ends):
            gap = (ends[i + 1][0] if i + 1 < len(ends) else 0xA000) - e
            if gap >= bx and found is None:
                found = e
            best = max(best, gap)
        if found is not None and bx:
            blocks[found] = bx; carry(False, found)
        else:
            w(UC_X86_REG_BX, best); carry(True, 8)
    elif ah == 0x49:                                # free
        blocks.pop(es, None); carry(False)
    elif ah == 0x44:                                # IOCTL
        if al == 0:                                 # (--log: handle 1 is a file)
            w(UC_X86_REG_DX, 0x80D3 if bx < 5 and not (a.log and bx == 1) else 0x0002)
        carry(False)
    elif ah == 0x45:                                # duplicate a handle
        dups[nexth[0]] = bx
        carry(False, nexth[0]); nexth[0] += 1
    elif ah == 0x3D:                                # open
        name = asciiz(ds, dx).replace("\\", "/").split("/")[-1].upper()
        hits = [n for n in os.listdir(".") if n.upper() == name]
        if not hits:
            carry(True, 2); return
        files[nexth[0]] = open(hits[0], "rb")
        carry(False, nexth[0]); nexth[0] += 1
    elif ah == 0x3E:                                # close
        if dups.pop(bx, None) is not None:          # (the log is up to date)
            H["commits"] += 1; carry(False); return
        f = files.pop(bx, None)
        if f: f.close()
        carry(False)
    elif ah == 0x3F:                                # read
        b = files[bx].read(cx) if bx in files else b""
        pc.mem_write(ds * 16 + dx, b); carry(False, len(b))
    elif ah == 0x40:                                # write
        b = bytes(pc.mem_read(ds * 16 + dx, cx))
        if bx == 1 and a.log:                       # stdout sent to a file
            with open(a.log, "ab") as f:
                f.write(b)
        elif a.log:                                 # the screen, shown at the end
            H["screen"] += b.decode("latin1").replace("\r\n", "\n")
        elif bx in (1, 2):
            sys.stdout.write(b.decode("latin1").replace("\r\n", "\n"))
            sys.stdout.flush()
        carry(False, cx)
    elif ah == 0x42:                                # seek
        if bx not in files:
            carry(True, 6); return
        off = (cx << 16) | dx
        files[bx].seek(off - (1 << 32) if off & 0x80000000 else off, al)
        p = files[bx].tell()
        w(UC_X86_REG_DX, p >> 16); carry(False, p & 0xFFFF)
    elif ah == 0x0B:                                # key waiting? (--esc-after)
        w(UC_X86_REG_AX, (r(UC_X86_REG_AX) & 0xFF00) | (0xFF if esc_due() else 0))
    elif ah in (0x01, 0x06, 0x07, 0x08):            # read a key: Enter, or Esc
        if esc_due():
            H["esc"] = 1
            say("Esc pressed at %.1f s" % (H["time"] / 1e6))
            w(UC_X86_REG_AX, (r(UC_X86_REG_AX) & 0xFF00) | 27)
            return
        keypress()
        w(UC_X86_REG_AX, (r(UC_X86_REG_AX) & 0xFF00) | 13)
    elif ah == 0x4C:                                # exit
        H["exit"] = al; pc.emu_stop()
    else:                                           # (others are not needed)
        carry(True, 1)


def intr(u, intno, data):
    if intno == 0x21:
        dos(r(UC_X86_REG_AX) >> 8)
    elif intno == 0x20:
        H["exit"] = 0; pc.emu_stop()
    elif intno == 0x16:
        keypress(); w(UC_X86_REG_AX, 0x1C0D)
    else:
        say("unhandled INT %02X AX=%04X" % (intno, r(UC_X86_REG_AX)))


def run_program(n):
    """Load the program on a fresh PC (the PGC keeps its state) and run it."""
    global pc, blocks, files, nexth, dups
    H["exit"], H["keys"] = None, 0
    pc = Uc(UC_ARCH_X86, UC_MODE_16)
    pc.mem_map(0x00000, 0xC6000)
    pc.mem_map(0xC7000, 0x100000 - 0xC7000)
    pc.mmio_map(0xC6000, 0x1000, comm_read, None, comm_write, None)
    pc.hook_add(UC_HOOK_INSN, port_in, None, 1, 0, UC_X86_INS_IN)
    pc.hook_add(UC_HOOK_INSN, port_out, None, 1, 0, UC_X86_INS_OUT)
    # Load the EXE after a PSP and an environment.
    data = open(a.program, "rb").read()
    (sig, last, pages, nrel, hdrpar, minalloc, maxalloc, ss0, sp0, csum, ip0, cs0,
     reloff) = struct.unpack("<2sHHHHHHHHHHHH", data[:26])
    img = data[hdrpar * 16:(pages - (1 if last else 0)) * 512 + (last or 512)]
    ENV, PSP = 0x0700, 0x0800
    LOAD = PSP + 0x10
    pc.mem_write(LOAD * 16, img)
    for i in range(nrel):
        o, s = struct.unpack("<HH", data[reloff + 4 * i:reloff + 4 * i + 4])
        ad = (LOAD + s) * 16 + o
        v = struct.unpack("<H", pc.mem_read(ad, 2))[0]
        pc.mem_write(ad, struct.pack("<H", (v + LOAD) & 0xFFFF))
    env = "".join("%s=%s\0" % kv for kv in (("PATH", "C:\\"), ("COMSPEC", "C:\\COMMAND.COM")) +
                  tuple((k, os.environ[k]) for k in ("PG1281",) if k in os.environ) +
                  tuple(tuple(e.split("=", 1)) for e in a.env))
    pc.mem_write(ENV * 16, env.encode() + b"\0\1\0C:\\PROGRAM.EXE\0")
    tail = (" " + " ".join(a.args)).encode() if a.args else b""
    psp = bytearray(256)
    psp[0:2] = b"\xCD\x20"
    psp[2:4] = struct.pack("<H", 0xA000)    # first segment after the program
    psp[0x2C:0x2E] = struct.pack("<H", ENV)
    psp[0x80] = len(tail)
    psp[0x81:0x81 + len(tail) + 1] = tail + b"\r"
    pc.mem_write(PSP * 16, bytes(psp))
    blocks = {PSP: 0xA000 - PSP}            # memory blocks: segment -> paragraphs
    files, nexth, dups = {}, [5], {}
    pc.hook_add(UC_HOOK_INTR, intr)
    pc.reg_write(UC_X86_REG_DS, PSP); pc.reg_write(UC_X86_REG_ES, PSP)
    pc.reg_write(UC_X86_REG_SS, LOAD + ss0); pc.reg_write(UC_X86_REG_SP, sp0)
    pc.reg_write(UC_X86_REG_CS, LOAD + cs0); pc.reg_write(UC_X86_REG_IP, ip0)
    SLICE = 20000
    while H["exit"] is None and H["time"] < a.seconds * 1e6:
        try:
            pc.emu_start(r(UC_X86_REG_CS) * 16 + r(UC_X86_REG_IP), 0x100000, count=SLICE)
        except UcError as e:
            say("PC CPU error %s at %04x:%04x" % (e, r(UC_X86_REG_CS), r(UC_X86_REG_IP)))
            break
        advance(SLICE / a.mips)
    pgc_run(int(PGC_MIPS * 100000))    # the board's next few frames
    if H["exit"] is None:
        say("still running after %.0f simulated seconds, at %04x:%04x" %
            (H["time"] / 1e6, r(UC_X86_REG_CS), r(UC_X86_REG_IP)))
    say("run %d: exit %s at %.1f simulated seconds; %d board accesses (%d cut short); "
        "command ring: %d wrong bytes handed over, %d unrun bytes written over; PGC showing %s; 300-30F %s" % (
        n, H["exit"], H["time"] / 1e6, H["accesses"], H["cut"], H["wrong"], H["overwrote"],
        "its picture" if P["func"] & 2 else "the emulator", bytes(pg.mem_read(0x28300, 16)).hex(" ")))
    return H["exit"]


status = 0
if a.log:
    open(a.log, "wb").close()
for n in range(1, a.runs + 1):
    status = run_program(n)
    if status is None:
        break
if a.log:                               # --log: what the screen and the file got
    for line in H["screen"].splitlines():
        say("screen: " + line)
    for line in open(a.log, "rb").read().decode("latin1").replace("\r\n", "\n").splitlines():
        say("log: " + line)
    say("the log was brought up to date on the disk %d times" % H["commits"])
sys.exit(2 if status is None else status)
