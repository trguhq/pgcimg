#!/usr/bin/env python3
"""Run a DOS program on an emulated PC with a Verticom M-series board.

    python3 tests/verticom.py --roms DIR --board m16e [options] PGCIMG.EXE [ARGS...]

Two CPUs run on the unicorn emulator (pip install unicorn):

- the PC, in real mode, with a minimal DOS (the same as tests/ibmpgc.py's),
  the BIOS timer tick, port 61h and the BIOS's copy of the CGA mode
  register (byte 40:65, 29h);
- the board's 68000, running the board's own ROM, with the hardware that
  the ROM and PGCIMG's program use: the mailbox, the two CGA port bits,
  the colour table and the drawing engine's pel port, position registers,
  fills and clip window.  The rest (the display chips) takes writes and
  reads back what the ROM's tests expect.

The PC reaches the board through the mailbox at BC000h (byte k is at
60001h + 2k for the M-16E's 68000, 68001h + 2k for the M-16's) and two
bits of the CGA ports: bit 6 of 3D8h is the PC's request, bit 4 of 3DAh
the board's answer.  How those bits reach the 68000 is inferred from the
ROMs (see hardware.md): on the M-16E the request is bit 5 of A0005h and
the answer bit 4 of A0001h; on the M-16 the request raises interrupt 254
and a write to 40000h sets the answer, which the request's end clears.

--board m16 (ROM 2.1), m16e or m256e (the M-16E's ROM with 8 bit planes).
The ROMs are Verticom's and are not included: put M-16-2.1-even.bin and
M-16-2.1-odd.bin (CRC32 60873cb3, bf764b43), or M-16e-even.bin and
M-16e-odd.bin (1196cfa1, 1dbddfb9), in the --roms directory.

Options: --mailbox N (the mailbox's size, default 256; both sides see it
repeated after that), --graphics (the M-16E shows its graphics at the start,
not its text emulation), --mips (PC speed, default 5: a 386), --seconds
(give up after this much simulated time), --out FILE (the screen when the
program waits for a key, as a PPM), --runs N (run the program N times in a
row; the board keeps its state), --log FILE (the program's standard output
goes to FILE), --env NAME=VALUE (may be repeated).

Each run ends with a summary: where the 68000 is (the ROM's command loop,
or PGCIMG's program), what the board shows, and the problems found, such
as the 68000 reading past the mailbox or drawing in a mode that is not
modelled.  There must be none.

Copyright (c) 2026 trguhq.  MIT License: see LICENSE.
"""
import argparse
import os
import struct
import sys
from unicorn import (Uc, UcError, UC_ARCH_X86, UC_MODE_16, UC_ARCH_M68K, UC_MODE_BIG_ENDIAN,
                     UC_HOOK_INTR, UC_HOOK_INSN, UC_HOOK_BLOCK,
                     UC_HOOK_CODE)
from unicorn.x86_const import (UC_X86_REG_AX, UC_X86_REG_BX, UC_X86_REG_CX, UC_X86_REG_DX,
                               UC_X86_REG_CS, UC_X86_REG_IP, UC_X86_REG_SP, UC_X86_REG_SS,
                               UC_X86_REG_DS, UC_X86_REG_ES, UC_X86_REG_EFLAGS,
                               UC_X86_INS_IN, UC_X86_INS_OUT)
from unicorn.m68k_const import UC_CPU_M68K_M68000, UC_M68K_REG_PC, UC_M68K_REG_SR, UC_M68K_REG_A7

ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
ap.add_argument("--roms", required=True)
ap.add_argument("--board", choices=("m16", "m16e", "m256e"), default="m16e")
ap.add_argument("--mailbox", type=int, default=256)
ap.add_argument("--graphics", action="store_true")
ap.add_argument("--mips", type=float, default=5.0)
ap.add_argument("--seconds", type=float, default=300.0)
ap.add_argument("--out")
ap.add_argument("--runs", type=int, default=1)
ap.add_argument("--log")
ap.add_argument("--env", action="append", default=[])
ap.add_argument("program")
ap.add_argument("args", nargs=argparse.REMAINDER)
a = ap.parse_args()

M16 = a.board == "m16"
VT_MIPS = 1.0                           # the 68000: instructions per us
LEVEL = 5                               # the M-16's interrupt 254 (> 2)


def say(*x):
    print("verticom:", *x)
    sys.stdout.flush()


# ----------------------------------------------------------- the board
name = "M-16-2.1" if M16 else "M-16e"
even = open(os.path.join(a.roms, name + "-even.bin"), "rb").read()
odd = open(os.path.join(a.roms, name + "-odd.bin"), "rb").read()
rom = bytes(b for pair in zip(even, odd) for b in pair)
B = {"req": 0, "ans": 0, "ctrl": 0, "irq": False, "budget": 0.0, "dead": None, "problems": [],
     "box": bytearray(a.mailbox), "dac": bytearray(768), "dac_i": 0, "dac_c": 0, "mask": 0xFF,
     "pal": [0] * 16, "latch": 0, "avdc": [0] * 8, "steps": 0, "pels": 0, "fills": 0,
     "other_ops": 0, "odd_pels": 0}
planes = 0xFF if a.board == "m256e" else 0x0F


def problem(msg):
    if msg not in B["problems"]:
        say("PROBLEM:", msg)
    B["problems"].append(msg)


class Engine:
    """The drawing engine at 300000h-3030A0h and the colour unit at
    100001h-100015h (the same chips on both boards)."""

    def __init__(self):
        self.fb = bytearray(1024 * 512)
        self.x = self.y = 0
        self.mode = self.width = 0
        self.clip = {0x303002: 0x1FF, 0x303004: 0, 0x303008: 0, 0x30300A: 0x3FC}
        self.out = 0                    # 303015h bits 1-2
        self.cu = [0] * 11              # 100001h + 2n

    def inside(self):
        xi = self.x // 5 * 8 + self.x % 5
        return (self.clip[0x303004] <= self.y <= self.clip[0x303002] and
                self.clip[0x303008] <= xi <= self.clip[0x30300A])

    def step(self, off):
        dy = 60 if off >= 60 else 20 if off >= 20 else 0
        dx = off - dy
        if dx not in (0, 5, 15) or (off & 0):
            problem("pel port at an unknown address (%d)" % off)
        was = self.inside()
        self.x += -1 if dx == 5 else 1 if dx == 15 else 0
        self.y += -1 if dy == 20 else 1 if dy == 60 else 0
        if not self.inside():
            self.out |= 4 if not was else 2

    def pel_ok(self):
        return ((self.mode & 0x37) == 0x20 and (self.cu[9] & 0x0F) == 8 and
                (self.cu[2] & 0x0F) == 0)

    def pel(self, off, value=None):
        """A read (value None) or write at the pel port, then a step."""
        i = (self.y & 511) * 1024 + (self.x & 1023)
        B["pels"] += 1
        if not self.pel_ok():
            B["odd_pels"] += 1          # (only the plain mode is modelled)
        if value is None:
            v = self.fb[i] | (~planes & 0xFF)
        else:
            wm = self.cu[6] & planes
            self.fb[i] = (self.fb[i] & ~wm | value & wm) & planes
            v = 0
        self.step(off)
        return v

    def go(self, v):
        op, count = v & 7, v >> 3
        if v == 0:
            return
        if op == 6:                     # filled rectangle, rows going down
            w = self.width & 0x3FF
            if self.mode & 8:
                w *= 5
            c, wm = self.cu[1] & planes, self.cu[6] & planes
            for y in range(self.y, self.y + count):
                for x in range(self.x, min(self.x + w, 1024)):
                    i = (y & 511) * 1024 + x
                    self.fb[i] = (self.fb[i] & ~wm | c & wm) & planes
            self.y += count - 1
            B["fills"] += 1
        else:                           # patterns and lines: not modelled
            B["other_ops"] += 1

    def read(self, addr):
        if addr == 0x300000:
            return self.x // 5 * 8 + self.x % 5
        if addr == 0x300002:
            return self.y & 0x3FF
        if addr == 0x303015:
            return 1 | self.out
        if 0x302001 <= addr < 0x302100 and addr & 1:
            return self.pel((addr - 0x302001) // 2)
        if 0x100001 <= addr <= 0x100015 and addr & 1:
            n = (addr - 0x100001) // 2
            if n == 8:
                return self.cu[8] & 0x0E        # bit 0: palette load done
            if n == 10:
                return self.cu[10] & 1
            return self.cu[n] & (planes if n in (0, 1) else 0x0F)
        return 0

    def write(self, addr, v, size):
        if 0x301000 <= addr < 0x302000:
            self.x, self.y, self.out = (addr - 0x301000) // 2, v & 0x3FF, 0
        elif 0x300000 <= addr < 0x301000:
            pass                        # (the second position: lines only)
        elif 0x302001 <= addr < 0x302100 and addr & 1:
            self.pel((addr - 0x302001) // 2, v & 0xFF)
        elif addr in self.clip:
            self.clip[addr] = v
        elif addr == 0x303014:
            self.mode = v
        elif addr == 0x303028:
            self.go(v)
        elif addr == 0x303050:
            self.width = v
        elif 0x100001 <= addr <= 0x100015 and addr & 1:
            n = (addr - 0x100001) // 2
            self.cu[n] = v & 0xFF
            if n == 5 and M16:          # 10000Bh: load the latched colour
                B["pal"][v & 15] = B["latch"]


E = Engine()
bd = Uc(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN)
bd.ctl_set_cpu_model(UC_CPU_M68K_M68000)
bd.mem_map(0, 0x8000)
bd.mem_write(0, rom)
if M16:
    bd.mem_map(0x10000, 0x8000)         # 32 KB RAM
    BOXAT = 0x68000
else:
    bd.mem_map(0x200000, 0x20000)       # 128 KB RAM
    BOXAT = 0x60000


def box_rd(off):
    """The 68000 reads mailbox byte off // 2 (odd addresses only)."""
    if not off & 1:
        return 0xFF
    k = off // 2
    if k >= a.mailbox:
        B["far"] = max(B.get("far", 0), k)
    return B["box"][k % a.mailbox]


def mmio_rd(u, off, size, base):
    addr = base + off
    if size == 2:
        return mmio_rd(u, off, 1, base) << 8 | mmio_rd(u, off + 1, 1, base)
    if size == 4:
        return mmio_rd(u, off, 2, base) << 16 | mmio_rd(u, off + 2, 2, base)
    if base == BOXAT:
        return box_rd(off)
    if 0x300000 <= addr < 0x304000 or 0x100000 <= addr < 0x101000:
        if 0x300000 <= addr < 0x300004:   # the position read back, a word
            return E.read(addr & ~1) >> (0 if addr & 1 else 8) & 0xFF
        return E.read(addr) & 0xFF
    if not M16 and addr == 0xA0005:
        return 0x20 if B["req"] else 0
    if not M16 and 0xA0000 <= addr < 0xA0004:
        return 0
    if M16 and 0x80001 <= addr <= 0x8000F:
        r = (addr - 0x80001) // 2
        return 0x20 if r == 1 else B["avdc"][r] & (0x3F if r in (3, 5, 7) else 0xFF)
    if addr >= 0x220000 and addr < 0x300000:
        return 0xFF                     # no more RAM
    if M16 and 0x18000 <= addr < 0x20000:
        return 0xFF
    return 0xFF


def mmio_wr(u, off, size, value, base):
    addr = base + off
    if size > 1 and not (0x300000 <= addr < 0x304000):
        for i in range(size):
            mmio_wr(u, off + i, 1, (value >> (8 * (size - 1 - i))) & 0xFF, base)
        return
    if base == BOXAT:
        if off & 1:
            k = off // 2
            if k >= a.mailbox:
                B["far"] = max(B.get("far", 0), k)
            B["box"][k % a.mailbox] = value
        return
    if 0x300000 <= addr < 0x304000:
        if size == 4:                   # (two words)
            E.write(addr, value >> 16, 2)
            E.write(addr + 2, value & 0xFFFF, 2)
        else:
            E.write(addr, value, size)
        return
    if 0x100000 <= addr < 0x101000:
        E.write(addr, value, 1)
        return
    if M16:
        if addr in (0x20000, 0x20001):  # the palette latch (a word)
            B["latch"] = (B["latch"] & 0xFF) | value << 8 if addr == 0x20000 else (B["latch"] & 0xFF00) | value
        elif addr == 0x40000:
            B["ans"] = 1                # the answer to the PC
        elif 0x80001 <= addr <= 0x8000F and addr & 1:
            B["avdc"][(addr - 0x80001) // 2] = value
        return
    if addr == 0x40001:
        B["dac_i"], B["dac_c"] = value, 0
    elif addr == 0x40005:
        B["dac"][3 * B["dac_i"] + B["dac_c"]] = value & 0x3F
        B["dac_c"] += 1
        if B["dac_c"] == 3:
            B["dac_i"], B["dac_c"] = (B["dac_i"] + 1) & 255, 0
    elif addr == 0x40009:
        B["mask"] = value
    elif addr == 0xA0001:
        B["ctrl"] = value


for base, size in ((0x20000, 0x1000), (0x40000, 0x1000), (0x50000, 0x1000), (BOXAT, 0x2000),
                   (0x80000, 0x1000), (0xA0000, 0x1000), (0xC0000, 0x1000), (0xE0000, 0x1000),
                   (0x100000, 0x1000), (0x300000, 0x4000)):
    if M16 and base in (0x50000, 0xA0000, 0xC0000, 0xE0000):
        continue
    if not M16 and base == 0x80000:
        continue
    bd.mmio_map(base, size, mmio_rd, base, mmio_wr, base)
if M16:
    bd.mmio_map(0x18000, 0x8000, mmio_rd, 0x18000, mmio_wr, 0x18000)
else:
    bd.mmio_map(0x220000, 0xE0000, mmio_rd, 0x220000, mmio_wr, 0x220000)


def rd32(addr):
    return struct.unpack(">I", bd.mem_read(addr, 4))[0]


RUN = {"left": 0, "first": False}


def board_block(uc, addr, size, data):
    """Ends a run at the start of a block, not in the middle of one.
    unicorn's own count stops in the middle and loses the 68000's flags
    (the ROM's checksum then fails, and branches go astray).  The count
    of instructions is an estimate from the block's length."""
    if RUN["first"]:
        RUN["first"] = False
    elif RUN["left"] <= 0:
        uc.emu_stop()
        return
    RUN["left"] -= size // 3 + 1


bd.hook_add(UC_HOOK_BLOCK, board_block)


def board_clr(uc, addr, size, data):
    """A 68000's CLR reads its operand before it writes it; unicorn's
    only writes.  The M-16's pel-stepping self-test (1300h-13C7h) counts
    on the read, which steps the pel port too, so there (and only there,
    to keep the run fast) the read is added."""
    op = bytes(uc.mem_read(addr, 6))
    if op[0] == 0x42 and op[1] & 0x3F == 0x39:     # CLR to an absolute long
        target = struct.unpack(">I", op[2:])[0]
        if 0x300000 <= target < 0x304000:
            E.read(target)


if M16:
    bd.hook_add(UC_HOOK_CODE, board_clr, None, 0x1300, 0x13C7)


def board_run(n):
    """Run the 68000 for about n instructions, taking interrupt 254 on
    the M-16 when the PC's request has raised it."""
    if B["dead"]:
        return
    while n > 0:
        sr = bd.reg_read(UC_M68K_REG_SR)
        if B["irq"] and (sr >> 8 & 7) < LEVEL:
            B["irq"] = False
            sp = bd.reg_read(UC_M68K_REG_A7) - 6
            bd.mem_write(sp, struct.pack(">HI", sr, bd.reg_read(UC_M68K_REG_PC)))
            # SR before A7: unicorn swaps in the other stack pointer when
            # the S bit changes.
            bd.reg_write(UC_M68K_REG_SR, (sr & 0x00FF) | 0x2000 | LEVEL << 8)
            bd.reg_write(UC_M68K_REG_A7, sp)
            bd.reg_write(UC_M68K_REG_PC, rd32(254 * 4))
        k = min(n, 2000)
        RUN["left"], RUN["first"] = k, True
        try:
            bd.emu_start(bd.reg_read(UC_M68K_REG_PC), 0xFFFFFFFF)
        except UcError as e:
            B["dead"] = "%s at %06X" % (e, bd.reg_read(UC_M68K_REG_PC))
            problem("68000 stopped: " + B["dead"])
            return
        if B["dead"]:
            return
        n -= k - RUN["left"]


def board_intr(uc, no, data):
    """unicorn leaves RTE (its internal exception 256) to the caller, so
    it is done here, with the 68000's 6-byte frame.  Anything else, a
    bus error or an illegal instruction, is a problem."""
    if no == 256:
        sp = uc.reg_read(UC_M68K_REG_A7)
        sr, pc = struct.unpack(">HI", uc.mem_read(sp, 6))
        uc.reg_write(UC_M68K_REG_SR, sr)
        uc.reg_write(UC_M68K_REG_A7, sp + 6)
        uc.reg_write(UC_M68K_REG_PC, pc)
        return
    B["dead"] = "exception %d at %06X" % (no, uc.reg_read(UC_M68K_REG_PC))
    problem("68000 stopped: " + B["dead"])
    uc.emu_stop()


bd.hook_add(UC_HOOK_INTR, board_intr)


def where():
    pc = bd.reg_read(UC_M68K_REG_PC)
    return "PGCIMG's program" if pc >= 0x10000 else "the ROM at %05X" % pc


# Power-up: the ROM's start-up (and the M-16's self-tests).
bd.reg_write(UC_M68K_REG_SR, 0x2700)
bd.reg_write(UC_M68K_REG_A7, rd32(0))
bd.reg_write(UC_M68K_REG_PC, rd32(4))
# A real board finishes its self-tests long before DOS has started, so
# the PC waits for the ROM's main loop (the M-16's video RAM test alone is
# some 15 million instructions).
IDLE = (0x428, 0x432) if M16 else (0x4BA, 0x4C4)
for _ in range(1000):
    board_run(100000)
    if B["dead"] or IDLE[0] <= bd.reg_read(UC_M68K_REG_PC) <= IDLE[1]:
        break
say("board started: %s; 68000 in %s" % (a.board, where()) +
    ("; power-on test result %d" % bd.mem_read(0x10201, 1)[0] if M16 else
     "; %d bit planes, showing its %s" % (8 if planes == 0xFF else 4,
                                          "text emulation" if B["ctrl"] & 1 else "graphics")))


# ------------------------------------------------------------------- the PC
H = {"time": 0.0, "exit": None, "tick": 0, "accesses": 0, "keys": 0, "screen": "", "commits": 0,
     "out3d8": 0x29}


def advance(us):
    """Simulated time passes: the board runs and the BIOS tick advances."""
    H["time"] += us
    B["budget"] += us * VT_MIPS
    if B["budget"] >= 48:
        n = int(B["budget"])
        B["budget"] -= n
        board_run(n)
    t = int(H["time"] / 54925.0)
    if t != H["tick"]:
        H["tick"] = t
        pc.mem_write(0x46C, struct.pack("<I", t & 0xFFFFFFFF))


def answer():
    """Bit 4 of 3DAh."""
    return B["ans"] if M16 else B["ctrl"] >> 4 & 1


def doorbell(v):
    """The PC writes 3D8h; bit 6 is its request."""
    req = v >> 6 & 1
    if req and not B["req"] and M16:
        B["irq"] = True                 # interrupt 254
    if not req and M16:
        B["ans"] = 0
    B["req"] = req


def send(cmd):
    """A command from the emulator itself (before the program runs)."""
    for i, b in enumerate(cmd):
        B["box"][i % a.mailbox] = b
    doorbell(0x69)
    for _ in range(1000):
        if answer():
            break
        board_run(100)
    doorbell(0x29)
    for _ in range(1000):
        if not answer():
            break
        board_run(100)
    return bytes(B["box"][:16])


if a.graphics and not M16:
    r = send(b"\x41")
    say("showing its graphics (opcode 41 answered %02X)" % r[0])


def box_read(u, off, size, data):
    v = 0
    for i in range(size):
        H["accesses"] += 1
        advance(1.0)
        v |= B["box"][(off + i) % a.mailbox] << (8 * i)
    return v


def box_write(u, off, size, value, data):
    for i in range(size):
        H["accesses"] += 1
        advance(1.0)
        B["box"][(off + i) % a.mailbox] = (value >> (8 * i)) & 0xFF


def port_in(u, port, size, data):
    advance(1.0)
    if port == 0x3DA:
        return answer() << 4
    return 0x20 if port == 0x61 else 0xFF


def port_out(u, port, size, value, data):
    advance(1.0)
    if port == 0x3D8:
        if (value & ~0x40) != 0x29:
            problem("3D8h written with %02X" % value)
        H["out3d8"] = value
        doorbell(value)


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


def shows_graphics():
    return M16 or not B["ctrl"] & 1


def screen_ppm(path):
    """What the board shows: its graphics, through its colour table."""
    if M16:
        pal = [bytes(((c >> 8 & 15) * 17, (c >> 4 & 15) * 17, (c & 15) * 17)) for c in B["pal"]] * 16
    else:
        d = B["dac"]
        pal = [bytes((v << 2 | v >> 4) for v in d[3 * (i & B["mask"]):3 * (i & B["mask"]) + 3])
               for i in range(256)]
    with open(path, "wb") as f:
        f.write(b"P6 640 480 255\n")
        for y in range(480):
            f.write(b"".join(pal[p] for p in E.fb[y * 1024:y * 1024 + 640]))


def keypress():
    """The user looks at the screen, then presses Enter."""
    H["keys"] += 1
    if H["keys"] > 1:
        return
    board_run(int(VT_MIPS * 50000))
    say("key pressed at %.1f s; 68000 in %s; the board shows its %s" % (
        H["time"] / 1e6, where(), "graphics" if shows_graphics() else "text emulation"))
    if a.out:
        screen_ppm(a.out)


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
        if dups.pop(bx, None) is not None:
            H["commits"] += 1; carry(False); return
        f = files.pop(bx, None)
        if f: f.close()
        carry(False)
    elif ah == 0x3F:                                # read
        b = files[bx].read(cx) if bx in files else b""
        pc.mem_write(ds * 16 + dx, b); carry(False, len(b))
    elif ah == 0x40:                                # write
        b = bytes(pc.mem_read(ds * 16 + dx, cx))
        if bx == 1 and a.log:
            with open(a.log, "ab") as f:
                f.write(b)
        elif a.log:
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
    elif ah == 0x0B:                                # no key waiting
        w(UC_X86_REG_AX, r(UC_X86_REG_AX) & 0xFF00)
    elif ah in (0x01, 0x06, 0x07, 0x08):            # read a key: Enter
        keypress()
        w(UC_X86_REG_AX, (r(UC_X86_REG_AX) & 0xFF00) | 13)
    elif ah == 0x4C:                                # exit
        H["exit"] = al; pc.emu_stop()
    else:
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
    """Load the program on a fresh PC (the board keeps its state) and run it."""
    global pc, blocks, files, nexth, dups
    H["exit"], H["keys"] = None, 0
    pc = Uc(UC_ARCH_X86, UC_MODE_16)
    pc.mem_map(0x00000, 0xBC000)
    pc.mmio_map(0xBC000, 0x1000, box_read, None, box_write, None)
    pc.mem_map(0xBD000, 0x100000 - 0xBD000)
    pc.mem_write(0x465, b"\x29")        # the BIOS's CGA mode byte
    pc.hook_add(UC_HOOK_INSN, port_in, None, 1, 0, UC_X86_INS_IN)
    pc.hook_add(UC_HOOK_INSN, port_out, None, 1, 0, UC_X86_INS_OUT)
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
                  tuple(tuple(e.split("=", 1)) for e in a.env))
    pc.mem_write(ENV * 16, env.encode() + b"\0\1\0C:\\PROGRAM.EXE\0")
    tail = (" " + " ".join(a.args)).encode() if a.args else b""
    psp = bytearray(256)
    psp[0:2] = b"\xCD\x20"
    psp[2:4] = struct.pack("<H", 0xA000)
    psp[0x2C:0x2E] = struct.pack("<H", ENV)
    psp[0x80] = len(tail)
    psp[0x81:0x81 + len(tail) + 1] = tail + b"\r"
    pc.mem_write(PSP * 16, bytes(psp))
    blocks = {PSP: 0xA000 - PSP}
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
    board_run(int(VT_MIPS * 100000))
    if H["exit"] is None:
        say("still running after %.0f simulated seconds, at %04x:%04x" %
            (H["time"] / 1e6, r(UC_X86_REG_CS), r(UC_X86_REG_IP)))
    if H["out3d8"] & 0x40:
        problem("bit 6 of 3D8h left set")
    if B.get("far"):
        problem("the 68000 used mailbox byte %d, past its %d" % (B["far"], a.mailbox))
    if B["odd_pels"]:
        problem("%d pels drawn in a mode that is not modelled" % B["odd_pels"])
    say("run %d: exit %s at %.1f simulated seconds; %d mailbox accesses; 68000 in %s; "
        "the board shows its %s; %d pel accesses, %d fills; %d problems" % (
            n, H["exit"], H["time"] / 1e6, H["accesses"], where(),
            "graphics" if shows_graphics() else "text emulation", B["pels"], B["fills"],
            len(B["problems"])))
    return H["exit"]


status = 0
if a.log:
    open(a.log, "wb").close()
for n in range(1, a.runs + 1):
    status = run_program(n)
    if status is None:
        break
if a.log:
    for line in H["screen"].splitlines():
        say("screen: " + line)
    for line in open(a.log, "rb").read().decode("latin1").replace("\r\n", "\n").splitlines():
        say("log: " + line)
sys.exit(2 if status is None else status)
