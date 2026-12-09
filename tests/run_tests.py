#!/usr/bin/env python3
"""PGCIMG tests on a PC host.

    python3 tests/run_tests.py [--roms DIR] [--vroms DIR] [--exe PGCIMG.EXE] [--keep]

Builds pgcimg.c with gcc against the simulated boards in tests/simboard.c,
generates test pictures (BMP, PNG and JPEG variants, written here, by
Pillow and, if installed, by ImageMagick's convert), shows each on the
simulated IBM PGC, Matrox PG-640A or PG-1280 or LIB Shell boards, and
compares the screen with what PGCIMG should draw: exactly for BMP and PNG,
within the usual IDCT rounding for JPEG.  It also checks error messages,
board addresses and boards that do not answer.

With --roms (the IBM PGC firmware, see tests/ibmpgc.py) and --exe (a DOS
build of PGCIMG), it also runs the DOS program on an emulated PC whose PGC
runs IBM's own firmware (pip install unicorn).  With --vroms (the Verticom
M-16 and M-16E ROMs, see tests/verticom.py) and --exe, it runs it on an
emulated PC whose Verticom board runs its own ROM.

Needs Python 3 with Pillow, and gcc.  Everything is built and written in a
temporary directory.

Copyright (c) 2026 trguhq.  MIT License: see LICENSE.
"""
import argparse, os, re, shutil, struct, subprocess, sys, tempfile, zlib
from PIL import Image, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
CONVERT = shutil.which("convert")
T = EXE = None
FAIL = []

BAYER = [0, 32, 8, 40, 2, 34, 10, 42, 48, 16, 56, 24, 50, 18, 58, 26,
         12, 44, 4, 36, 14, 46, 6, 38, 60, 28, 52, 20, 62, 30, 54, 22,
         3, 35, 11, 43, 1, 33, 9, 41, 51, 19, 59, 27, 49, 17, 57, 25,
         15, 47, 7, 39, 13, 45, 5, 37, 63, 31, 55, 23, 61, 29, 53, 21]
# screen width, height and LUT bits of each simulated board (and, for the
# boards with 16 colours, the number of colours)
SCREENS = {"ibm": (640, 480, 4), "matrox": (640, 480, 8), "pg1280": (1280, 1024, 8),
           "ls": (1280, 1024, 8), "ls4": (1280, 1024, 4), "vmi": (1024, 800, 8),
           "vmi640": (640, 480, 8), "m16": (640, 480, 4, 16), "m16e": (640, 480, 6, 16),
           "m256e": (640, 480, 6)}

# pgcimg.c's hardware access, redirected to tests/simboard.c
SIM_H = """#define _POSIX_C_SOURCE 200112L
#define far
unsigned sim_rd8(unsigned o);
void sim_wr8(unsigned o, unsigned v);
unsigned sim_rd16(unsigned o);
void sim_wr16(unsigned o, unsigned v);
void sim_setwin(unsigned seg);
unsigned sim_tick(void);
unsigned sim_port61(void);
unsigned sim_in(unsigned port);
void sim_out(unsigned port, unsigned v);
unsigned sim_crtmode(void);
#define SETWIN(seg) sim_setwin(seg)
#define PEEKB(o) sim_rd8(o)
#define POKEB(o, v) sim_wr8((o), (v))
#define PEEKW(o) sim_rd16(o)
#define POKEW(o, v) sim_wr16((o), (v))
#define BIOSTICK() ((unsigned char)sim_tick())
#define BIOSTICKS() ((unsigned long)sim_tick())
#define PORT61() sim_port61()
#define PORT_IN(p) sim_in(p)
#define PORT_OUT(p, v) sim_out((p), (v))
#define BIOS_CRTMODE() ((unsigned char)sim_crtmode())
"""


def build(tmp):
    """pgcimg.c with simulated boards; sanitizers if gcc has them."""
    inc = os.path.join(tmp, "inc")
    os.makedirs(inc)
    open(os.path.join(inc, "conio.h"), "w").write("int kbhit(void);\nint getch(void);\n")
    open(os.path.join(inc, "dos.h"), "w").write("\n")
    open(os.path.join(inc, "io.h"), "w").write("#include <unistd.h>\n")
    open(os.path.join(tmp, "sim.h"), "w").write(SIM_H)
    exe = os.path.join(tmp, "pgcimg_sim")
    for san in (["-fsanitize=address,undefined"], []):
        cmd = (["gcc", "-std=c89", "-pedantic", "-Wall", "-Wextra", "-Wno-unused-parameter",
                "-O1", "-g", "-include", os.path.join(tmp, "sim.h"), "-I", inc] + san +
               ["-c", os.path.join(ROOT, "pgcimg.c"), "-o", os.path.join(tmp, "pgcimg.o")])
        if subprocess.run(cmd).returncode:
            continue
        if subprocess.run(["gcc", "-O1", "-g"] + san + ["-c", os.path.join(HERE, "simboard.c"),
                          "-o", os.path.join(tmp, "simboard.o")]).returncode:
            continue
        if not subprocess.run(["gcc"] + san + [os.path.join(tmp, "pgcimg.o"), os.path.join(tmp, "simboard.o"),
                              "-o", exe]).returncode:
            return exe
    sys.exit("build failed")


# ---------- what PGCIMG should draw (the same rules as pgcimg.c) ----------
def levels(n):
    """Each 0-255 value's level and dither fraction, for n levels."""
    step = 255 // (n - 1)
    return [v // step for v in range(256)], [(v % step) * 64 // step for v in range(256)]


def luma(r, g, b):
    return (r * 77 + g * 150 + b * 29) >> 8


def expected(kind, w, h, fmt, rows, pal=None, crop=False, gray=False, nodither=False, pal_n=256):
    """The screen of board kind after showing a w x h picture.

    fmt is "index" (rows of palette indices, pal its 256 colours, of
    which the file has pal_n), "gray" (rows of grey levels) or "rgb"
    (rows of (r, g, b)): what the decoder delivers.  The rest follows
    PGCIMG's scaling, LUT and ordered dither.
    """
    sw_, sh_, dac = SCREENS[kind][:3]
    colours = SCREENS[kind][3] if len(SCREENS[kind]) > 3 else 256
    if fmt == "index" and colours < 256 and pal_n > colours:
        # a board with 16 colours dithers a larger palette's colours
        rows = [[tuple(pal[i]) for i in r] for r in rows]
        fmt = "rgb"
    if fmt == "index":
        lut = [tuple(p) for p in pal]
        if gray:
            lut = [(luma(*p),) * 3 for p in lut]
        mode = "index"
    elif fmt == "gray" or gray:
        n = 256 if dac >= 6 and colours == 256 or dac == 8 else 16
        lv, fr = levels(n)
        lut = [((i * (255 // (n - 1))),) * 3 if i < n else (0, 0, 0) for i in range(256)]
        mode = "gray"
    elif colours < 256:
        lv2, fr2 = levels(2)
        lv, fr = levels(4)
        lut = [(i // 8 * 255, i // 2 % 4 * 85, i % 2 * 255) if i < 16 else (0, 0, 0) for i in range(256)]
        mode = "cube16"
    else:
        lv, fr = levels(6)
        lut = [(i // 36 * 51, i // 6 % 6 * 51, i % 6 * 51) if i < 216 else (0, 0, 0) for i in range(256)]
        mode = "cube"
    if dac == 4:
        lut = [tuple((c >> 4) * 17 for c in p) for p in lut]
    elif dac == 6:
        lut = [tuple((c >> 2) << 2 | c >> 6 for c in p) for p in lut]
    bg = 0                              # the background: black, or for a
    if fmt == "index":                  # palette, its darkest entry
        src = [(luma(*p),) * 3 if gray else tuple(p) for p in pal][:colours]
        bg = min(range(len(src)), key=lambda i: (sum(src[i]), i))
    num, den = 1, 1
    if not crop and (w > sw_ or h > sh_):
        if w * sh_ > h * sw_:
            num, den = sw_, w
        else:
            num, den = sh_, h
    sw, sh = max(1, w * num // den), max(1, h * num // den)
    ow, oh = min(sw, sw_), min(sh, sh_)
    kx, ky = (sw - ow) // 2, (sh - oh) // 2
    ox, oy = (sw_ - ow) // 2, (sh_ - oh) // 2
    xmap = [(x + kx) * den // num for x in range(ow)]
    screen = [[lut[bg]] * sw_ for _ in range(sh_)]
    for d in range(oh):
        sy = oy + d
        y = (d + ky) * den // num
        row = rows[y]
        t = [31] * 8 if nodither else BAYER[(sy & 7) * 8:(sy & 7) * 8 + 8]
        out = []
        for x in range(ow):
            p = row[xmap[x]]
            dd = t[(ox + x) & 7]
            if mode == "index":
                out.append(p)
            elif mode == "gray":
                v = luma(*p) if fmt == "rgb" else p
                out.append(lv[v] + (fr[v] > dd))
            elif mode == "cube16":
                r, g, b = p
                out.append((lv2[r] + (fr2[r] > dd)) * 8 + (lv[g] + (fr[g] > dd)) * 2 + lv2[b] + (fr2[b] > dd))
            else:
                r, g, b = p
                out.append((lv[r] + (fr[r] > dd)) * 36 + (lv[g] + (fr[g] > dd)) * 6 + lv[b] + (fr[b] > dd))
        screen[sy][ox:ox + ow] = [lut[i] for i in out]
    return screen


def run(kind, path, *opts, extra=None):
    """Show a picture on a simulated board: exit status, messages, screen."""
    out = os.path.join(T, "out.ppm")
    if os.path.exists(out):
        os.remove(out)
    env = dict(os.environ, SIM=kind, SIMOUT=out, **(extra or {}))
    p = subprocess.run([EXE] + list(opts) + [path], env=env, capture_output=True, text=True)
    shot = pixels(Image.open(out).convert("RGB")) if os.path.exists(out) else None
    return p.returncode, p.stdout + p.stderr, shot


def compare(shot, exp):
    n = bad = worst = 0
    for ra, rb in zip(shot, exp):
        for x, y in zip(ra, rb):
            n += 1
            if x != y:
                bad += 1
                worst = max(worst, max(abs(x[i] - y[i]) for i in range(3)))
    return bad / n, worst


def report(ok, name, kind, note, msg=""):
    print("%-4s %-40s %-7s %s" % ("ok" if ok else "FAIL", name, kind, note))
    if not ok:
        FAIL.append(name)
        print(msg)


def check(name, kind, path, exp, *opts, tol=0.0, maxdiff=None, extra=None):
    """The screen must match exp, but for a fraction tol of the pixels."""
    rc, msg, shot = run(kind, path, *opts, extra=extra)
    ok = rc == 0 and "problems 0" in msg and shot is not None
    note = ""
    if ok:
        frac, worst = compare(shot, exp)
        note = "mismatch %.4f%% worst %d" % (100 * frac, worst)
        ok = frac <= tol and (maxdiff is None or worst <= maxdiff)
    report(ok, name, kind, note, msg)


def check_error(name, kind, path, text, *opts):
    rc, msg, shot = run(kind, path, *opts)
    ok = rc != 0 and text in msg and "problems 0" in msg
    report(ok, name, kind, (msg.strip().splitlines() or [""])[0], msg)


def pixels(im):
    """Rows of pixels: ints for "L" and "P" pictures, (r, g, b) for "RGB"."""
    w, h = im.size
    b = im.tobytes()
    if im.mode == "RGB":
        return [[tuple(b[i:i + 3]) for i in range(3 * w * y, 3 * w * (y + 1), 3)] for y in range(h)]
    return [list(b[w * y:w * (y + 1)]) for y in range(h)]


def testimage(w, h):
    im = Image.new("RGB", (w, h))
    px = im.load()
    for y in range(h):
        for x in range(w):
            px[x, y] = ((x * 255) // max(1, w - 1), (y * 255) // max(1, h - 1), ((x ^ y) * 7) & 255)
    return im


# ---------- custom PNG writer to force filters / block types ----------
def png_write(path, w, h, ctype, depth, raw_rows, filt=None, level=6, strategy=None, plte=None, trns=None):
    bpp = max(1, {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[ctype] * depth // 8)
    out = bytearray()
    prev = bytes(len(raw_rows[0]))
    for i, row in enumerate(raw_rows):
        f = filt if filt is not None else i % 5
        cur = bytearray(row)
        enc = bytearray(len(row))
        for j in range(len(row)):
            a = row[j - bpp] if j >= bpp else 0
            b = prev[j]
            c = prev[j - bpp] if j >= bpp else 0
            if f == 0: pr = 0
            elif f == 1: pr = a
            elif f == 2: pr = b
            elif f == 3: pr = (a + b) // 2
            else:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                pr = a if pa <= pb and pa <= pc else b if pb <= pc else c
            enc[j] = (row[j] - pr) & 255
        out.append(f)
        out += enc
        prev = row
    if strategy is not None:
        co = zlib.compressobj(level, zlib.DEFLATED, 15, 9, strategy)
        data = co.compress(bytes(out)) + co.flush()
    else:
        data = zlib.compress(bytes(out), level)
    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
    s = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, depth, ctype, 0, 0, 0))
    if plte:
        s += chunk(b"PLTE", bytes(plte))
    if trns:
        s += chunk(b"tRNS", bytes(trns))
    # split IDAT into several chunks
    for k in range(0, len(data), 1000):
        s += chunk(b"IDAT", data[k:k + 1000])
    s += chunk(b"IEND", b"")
    open(path, "wb").write(s)


def simulated_boards():
    base = testimage(300, 200)
    big = testimage(1000, 700)

    # ---- BMP ----
    p = os.path.join(T, "pal8.bmp")
    q8 = base.quantize(200)
    q8.save(p)
    pal = q8.getpalette()[:768]
    pal += [0] * (768 - len(pal))
    pal3 = [pal[i:i + 3] for i in range(0, 768, 3)]
    for k in ("ibm", "matrox", "ls", "ls4", "vmi", "vmi640"):
        check("BMP 8-bit palette", k, p, expected(k, 300, 200, "index", pixels(q8), pal3))
    check("BMP 8-bit palette -g", "matrox", p, expected("matrox", 300, 200, "index", pixels(q8), pal3, gray=True), "-g")

    for bits, colors in ((1, 2), (4, 16)) if CONVERT else ():
        p = os.path.join(T, "pal%d.bmp" % bits)
        q = base.quantize(colors)
        # Pillow writes only 8-bit palette BMPs; ImageMagick makes 1 and 4
        subprocess.run(["convert", os.path.join(T, "pal8.bmp"), "-colors", str(colors), "-type", "Palette",
                        "-depth", str(bits), "BMP3:" + p], check=True)
        ref = Image.open(p)
        ref.load()
        rpal = ref.getpalette()[:768]
        rpal += [0] * (768 - len(rpal))
        check("BMP %d-bit" % bits, "matrox", p, expected("matrox", 300, 200, "index", pixels(ref), [rpal[i:i + 3] for i in range(0, 768, 3)]))

    p = os.path.join(T, "rgb24.bmp")
    big.save(p)
    for k in ("ibm", "matrox", "pg1280", "ls", "vmi"):
        check("BMP 24-bit 1000x700", k, p, expected(k, 1000, 700, "rgb", pixels(big)))
    check("BMP 24-bit crop", "matrox", p, expected("matrox", 1000, 700, "rgb", pixels(big), crop=True), "-c")
    check("BMP 24-bit gray nodither", "ibm", p, expected("ibm", 1000, 700, "rgb", pixels(big), gray=True, nodither=True), "-g", "-n")
    check("BMP 24-bit, every 7th access fails", "ibm", p, expected("ibm", 1000, 700, "rgb", pixels(big)), extra={"SIMFLAKY": "7"})

    if not CONVERT:
        print("skip BMP 1-, 4-, 16- and 32-bit, interlaced PNG and restart-marker JPEG: no ImageMagick")
        return simulated_boards_rest(base, big, q8, pal3)
    p = os.path.join(T, "rgb32.bmp")
    subprocess.run(["convert", os.path.join(T, "rgb24.bmp"), "-define", "bmp:format=bmp4", "-alpha", "on", p], check=True)
    ref = Image.open(p).convert("RGB")
    check("BMP 32-bit (bitfields/alpha)", "matrox", p, expected("matrox", 1000, 700, "rgb", pixels(ref)))

    p = os.path.join(T, "rgb565.bmp")
    subprocess.run(["convert", os.path.join(T, "rgb24.bmp"), "-define", "bmp:subtype=RGB565", p], check=True)
    raw = open(p, "rb").read()
    off, hs = struct.unpack("<I", raw[10:14])[0], struct.unpack("<I", raw[14:18])[0]
    bw, bh = struct.unpack("<ii", raw[18:26])
    st = (bw * 2 + 3) & ~3
    def ex(v, b):
        v <<= 8 - b
        return v | (v >> b)
    rr = [None] * bh
    for i in range(bh):
        row = raw[off + i * st: off + i * st + bw * 2]
        px = [row[2 * x] | row[2 * x + 1] << 8 for x in range(bw)]
        rr[bh - 1 - i] = [(ex(v >> 11, 5), ex((v >> 5) & 63, 6), ex(v & 31, 5)) for v in px]
    check("BMP 16-bit 565", "matrox", p, expected("matrox", 1000, 700, "rgb", rr))
    simulated_boards_rest(base, big, q8, pal3)


def simulated_boards_rest(base, big, q8, pal3):
    # top-down 24-bit BMP, handwritten
    p = os.path.join(T, "topdown.bmp")
    w, h = 123, 77
    im = testimage(w, h)
    stride = (w * 3 + 3) & ~3
    data = bytearray()
    for y in range(h):
        row = bytearray()
        for x in range(w):
            r, g, b = im.getpixel((x, y))
            row += bytes((b, g, r))
        row += bytes(stride - len(row))
        data += row
    hdr = struct.pack("<2sIHHI", b"BM", 54 + len(data), 0, 0, 54) + struct.pack("<IiiHHIIiiII", 40, w, -h, 1, 24, 0, len(data), 0, 0, 0, 0)
    open(p, "wb").write(hdr + data)
    check("BMP top-down 123x77", "ibm", p, expected("ibm", w, h, "rgb", pixels(im)))

    # OS/2 1.x 8-bit BMP
    p = os.path.join(T, "os2.bmp")
    w, h = 50, 30
    q = testimage(w, h).quantize(64)
    qp = q.getpalette()[:768]
    qp += [0] * (768 - len(qp))
    stride = (w + 3) & ~3
    data = bytearray()
    for y in range(h - 1, -1, -1):
        row = bytes(q.getpixel((x, y)) for x in range(w))
        data += row + bytes(stride - w)
    palb = b"".join(bytes((qp[3 * i + 2], qp[3 * i + 1], qp[3 * i])) for i in range(256))
    off = 14 + 12 + len(palb)
    hdr = struct.pack("<2sIHHI", b"BM", off + len(data), 0, 0, off) + struct.pack("<IHHHH", 12, w, h, 1, 8)
    open(p, "wb").write(hdr + palb + data)
    check("BMP OS/2 1.x", "matrox", p, expected("matrox", w, h, "index", pixels(q), [qp[i:i + 3] for i in range(0, 768, 3)]))

    # ---- PNG ----
    g8 = base.convert("L")
    p = os.path.join(T, "g8.png")
    g8.save(p)
    for k in ("ibm", "matrox", "ls4"):
        check("PNG gray 8", k, p, expected(k, 300, 200, "gray", pixels(g8)))
    p = os.path.join(T, "rgb.png")
    big.save(p)
    for k in ("ibm", "ls"):
        check("PNG RGB 1000x700 (PIL)", k, p, expected(k, 1000, 700, "rgb", pixels(big)))
    p = os.path.join(T, "pal.png")
    q8.save(p)
    check("PNG palette 8 (PIL)", "ibm", p, expected("ibm", 300, 200, "index", pixels(q8), pal3))

    # custom PNGs: every filter, depths, colour types, block types
    w, h = 97, 61
    src = testimage(w, h)
    rgb = pixels(src)
    for strat, nm in ((None, "dyn"), (zlib.Z_FIXED, "fixed")):
        for filt in (None, 0, 1, 2, 3, 4):
            rows = [bytes(c for px in r for c in px) for r in rgb]
            p = os.path.join(T, "f_%s_%s.png" % (nm, filt))
            png_write(p, w, h, 2, 8, rows, filt=filt, strategy=strat)
            check("PNG RGB8 filter %s %s" % (filt, nm), "matrox", p, expected("matrox", w, h, "rgb", rgb))
    p = os.path.join(T, "stored.png")
    png_write(p, w, h, 2, 8, [bytes(c for px in r for c in px) for r in rgb], level=0)
    check("PNG stored blocks", "matrox", p, expected("matrox", w, h, "rgb", rgb))
    # 16-bit RGB
    rows16 = [bytes(b for px in r for c in px for b in (c, (c * 7) & 255)) for r in rgb]
    p = os.path.join(T, "rgb16.png")
    png_write(p, w, h, 2, 16, rows16)
    check("PNG RGB16", "matrox", p, expected("matrox", w, h, "rgb", rgb))
    # RGBA 8 and 16
    alpha = [[(x * 3 + y * 5) & 255 for x in range(w)] for y in range(h)]
    def m255(a, b):
        t = a * b + 128
        return (t + (t >> 8)) >> 8
    rgba_exp = [[tuple(m255(c, alpha[y][x]) for c in rgb[y][x]) for x in range(w)] for y in range(h)]
    p = os.path.join(T, "rgba8.png")
    png_write(p, w, h, 6, 8, [bytes(b for x, px in enumerate(r) for b in (px + (alpha[y][x],))) for y, r in enumerate(rgb)])
    check("PNG RGBA8", "matrox", p, expected("matrox", w, h, "rgb", rgba_exp))
    p = os.path.join(T, "rgba16.png")
    png_write(p, w, h, 6, 16, [bytes(b for x, px in enumerate(r) for c in (px + (alpha[y][x],)) for b in (c, 0x55)) for y, r in enumerate(rgb)])
    check("PNG RGBA16", "matrox", p, expected("matrox", w, h, "rgb", rgba_exp))
    # gray depths
    gray = [[luma(*px) for px in r] for r in rgb]
    for d in (1, 2, 4, 8, 16):
        mx = (1 << d) - 1
        if d == 16:
            rows = [bytes(b for v in r for b in (v, 0x12)) for r in gray]
            exp = gray
        else:
            vals = [[v * mx // 255 for v in r] for r in gray]
            rows = []
            for r in vals:
                bits = "".join(format(v, "0%db" % d) for v in r)
                bits += "0" * (-len(bits) % 8)
                rows.append(bytes(int(bits[i:i + 8], 2) for i in range(0, len(bits), 8)))
            exp = [[v * (255 // mx) for v in r] for r in vals]
        p = os.path.join(T, "g%d.png" % d)
        png_write(p, w, h, 0, d, rows)
        check("PNG gray %d-bit" % d, "matrox", p, expected("matrox", w, h, "gray", exp))
    # gray + alpha
    p = os.path.join(T, "ga.png")
    png_write(p, w, h, 4, 8, [bytes(b for x, v in enumerate(r) for b in (v, alpha[y][x])) for y, r in enumerate(gray)])
    check("PNG gray+alpha", "ibm", p, expected("ibm", w, h, "gray", [[m255(v, alpha[y][x]) for x, v in enumerate(r)] for y, r in enumerate(gray)]))
    # palette depths with tRNS
    for d in (1, 2, 4, 8):
        n = 1 << d
        q = src.quantize(n)
        qp = q.getpalette()[:3 * n]
        qp += [0] * (3 * n - len(qp))
        idx = pixels(q)
        rows = []
        for r in idx:
            bits = "".join(format(v, "0%db" % d) for v in r)
            bits += "0" * (-len(bits) % 8)
            rows.append(bytes(int(bits[i:i + 8], 2) for i in range(0, len(bits), 8)))
        trns = [(i * 37) & 255 for i in range(min(n, 5))]
        p = os.path.join(T, "p%d.png" % d)
        png_write(p, w, h, 3, d, rows, plte=qp, trns=trns)
        ep = [qp[i:i + 3] for i in range(0, 3 * n, 3)]
        ep = [[m255(c, trns[i]) for c in e] if i < len(trns) else e for i, e in enumerate(ep)]
        ep += [[0, 0, 0]] * (256 - len(ep))
        check("PNG palette %d-bit + tRNS" % d, "matrox", p, expected("matrox", w, h, "index", idx, ep))
    if CONVERT:
        p = os.path.join(T, "inter.png")
        big.save(p)
        subprocess.run(["convert", p, "-interlace", "PNG", os.path.join(T, "inter2.png")], check=True)
        check_error("PNG interlaced -> message", "ibm", os.path.join(T, "inter2.png"), "interlaced")

    # ---- JPEG ----
    photo = testimage(640, 480).filter(ImageFilter.GaussianBlur(2))
    for sub, nm in ((0, "444"), (1, "422"), (2, "420")):
        p = os.path.join(T, "j%s.jpg" % nm)
        photo.save(p, quality=90, subsampling=sub)
        ref = Image.open(p)
        ref.draft("L", ref.size)
        yref = pixels(ref.convert("L") if ref.mode != "L" else ref)
        check("JPEG %s -g (Y)" % nm, "matrox", p, expected("matrox", 640, 480, "gray", yref), "-g", tol=0.2, maxdiff=1)
        check("JPEG %s colour" % nm, "matrox", p, expected("matrox", 640, 480, "rgb", pixels(Image.open(p).convert("RGB"))), tol=0.15, maxdiff=51)
    p = os.path.join(T, "jgray.jpg")
    photo.convert("L").save(p, quality=85)
    check("JPEG grayscale", "ls", p, expected("ls", 640, 480, "gray", pixels(Image.open(p))), tol=0.2, maxdiff=1)
    # odd size, restart markers, big (scaled)
    p = os.path.join(T, "jrst.jpg")
    if CONVERT:
        subprocess.run(["convert", "-size", "1001x703", "gradient:red-blue", "-swirl", "200",
                       "-define", "jpeg:restart-interval=3", "-sampling-factor", "2x2", "-quality", "92", p], check=True)
        rgbref = pixels(Image.open(p).convert("RGB"))
        check("JPEG 1001x703 restart 4:2:0 scaled", "ibm", p, expected("ibm", 1001, 703, "rgb", rgbref), tol=0.05, maxdiff=51)
        check("JPEG 1001x703 restart, LIB Shell", "ls", p, expected("ls", 1001, 703, "rgb", rgbref), tol=0.05, maxdiff=51)
    p2 = os.path.join(T, "jprog.jpg")
    photo.save(p2, quality=80, progressive=True)
    check_error("JPEG progressive -> message", "ibm", p2, "progressive")

    # ---- board addresses, timeouts, verbose ----
    def runenv(extra, *args):
        env = dict(os.environ, **extra)
        r = subprocess.run([EXE] + list(args), env=env, capture_output=True, text=True)
        return r.returncode, r.stdout + r.stderr
    for extra, want in (({"SIM": "ibm", "SIMSEG": "C640"}, "IBM PGC at C640"),
                        ({"SIM": "matrox"}, "Matrox PG-640A (PGC) at C600"),
                        ({"SIM": "pg1280"}, "Matrox PG-1280 (PGC) at C600:0000, 1280x1024, 8-bit"),
                        ({"SIM": "vmi"}, "VMI Image Manager 1024 at C600:0000, 1024x800, 8-bit"),
                        ({"SIM": "vmi640", "SIMSEG": "C640"}, "VMI Image Manager 1024 at C640:0000, 640x480, 8-bit"),
                        ({"SIM": "ls", "SIMSEG": "CE00", "PG1281": "0xCE00"}, "LIB Shell) at CE00"),
                        ({"SIM": "ls4"}, "1280x1024, 4-bit LUT"),
                        ({"SIM": "ibm", "SIMSLOW": "0"}, "no board found"),
                        ({"SIM": "ibm", "SIMSLOW": "200"}, "IBM PGC at C600"),
                        ({"SIM": "ibm", "SIMSTUCK": "1"}, "IBM PGC at C600"),
                        ({"SIM": "ibm", "SIMSTUCK": "1", "SIMWARM": "0"}, "cold restart done"),
                        ({"SIM": "ibm", "SIMNOWRITE": "1"}, "writes to the PGC's memory do not stick"),
                        ({"SIM": "ibm", "SIMDIE": "20000"}, "restarted to bring back the text display"),
                        ({"SIM": "ibm", "SIMNODISP": "1"}, "did not switch back: asking again")):
        rc, msg = runenv(extra, "-v", "-d", os.path.join(T, "pal8.bmp"))
        ok = want in msg and "problems 0" in msg
        print("%-4s %-40s %s" % ("ok" if ok else "FAIL", "board: " + want, msg.strip().splitlines()[0]))
        if not ok:
            FAIL.append(want)
            print(msg)

    # ---- errors and boards ----
    check_error("no board", "none", os.path.join(T, "pal8.bmp"), "no board")
    open(os.path.join(T, "junk.bin"), "wb").write(b"hello world")
    check_error("not a picture", "ibm", os.path.join(T, "junk.bin"), "not a BMP")
    data = open(os.path.join(T, "j420.jpg"), "rb").read()
    open(os.path.join(T, "trunc.jpg"), "wb").write(data[:len(data) // 2])
    check_error("truncated JPEG", "ibm", os.path.join(T, "trunc.jpg"), "ends early")


def firmware(roms, exe):
    """The DOS program on an emulated PC with IBM's PGC firmware."""
    tool = os.path.join(HERE, "ibmpgc.py")
    p = subprocess.run([sys.executable, "-I", tool, "--roms", roms, "--modes"],
                       cwd=T, capture_output=True, text=True)
    report(p.returncode == 0 and "as IBM's test expects" in p.stdout,
           "firmware model: write modes, nibble enables", "ibm", "", p.stdout + p.stderr)
    pic = testimage(96, 72)
    pic.save(os.path.join(T, "SMALL.BMP"))
    big = testimage(200, 150)
    big.save(os.path.join(T, "MID.BMP"))
    pics = {"small.bmp": (pic, 96, 72), "mid.bmp": (big, 200, 150)}
    for name, opts, args, want in (
            ("firmware: picture drawn and display restored", ["--emu", "--out", "fw.ppm"], ["-v", "small.bmp"],
             ["IBM PGC at C600", "showing its picture", "exit 0", "showing the emulator"]),
            ("firmware: fast PC, accesses race the board", ["--emu", "--race", "400", "--out", "fw.ppm"],
             ["-v", "small.bmp"], ["IBM PGC at C600", "(0 cut short)", "exit 0"]),
            ("firmware: two runs in a row on a fast PC", ["--emu", "--race", "400", "--runs", "2"],
             ["-v", "small.bmp"], ["run 1: exit 0", "run 2: exit 0 at"]),
            ("firmware: XT-class PC", ["--emu", "--mips", "0.4", "--out", "fw.ppm"],
             ["-d", "small.bmp"], ["spacing 2 port reads (started at 2)", "0 bus retries", "exit 0"]),
            ("firmware: PC that needs a little more spacing", ["--emu", "--race", "3000", "--out", "fw.ppm"],
             ["-d", "small.bmp"], ["spacing raised to 3]", "exit 0"]),
            ("firmware: PC that needs much more spacing", ["--emu", "--race", "12000", "--out", "fw.ppm"],
             ["-d", "small.bmp"], ["spacing raised to 14]", "exit 0"]),
            ("firmware: a busy board: spacing goes back", ["--emu", "--flaky", "3000", "--burst", "40",
             "--rubbish", "ff", "--out", "fw.ppm"], ["-d", "small.bmp"],
             ["spacing raised to", "spacing back to 2]", "exit 0"]),
            ("firmware: 20% of accesses fail, random", ["--emu", "--fail", "20", "--rubbish", "random",
             "--out", "fw.ppm"], ["-v", "small.bmp"], ["spacing 2 port reads", "0% checked lightly", "exit 0"]),
            ("firmware: no failures: light checking", ["--emu", "--out", "fw.ppm"], ["-v", "-d", "small.bmp"],
             ["checking lightly]", "0 bus retries", "exit 0"]),
            ("firmware: no failures, longer: picture bytes not read back", ["--emu", "--out", "fw.ppm"],
             ["-v", "-d", "mid.bmp"], ["picture bytes not read back]", "0 bus retries", "exit 0"]),
            ("firmware: failures start later: full checking again", ["--emu", "--fail", "5", "--fail-from",
             "24000", "--rubbish", "random", "--out", "fw.ppm"], ["-v", "-d", "small.bmp"],
             ["checking lightly]", "full checking again]", "exit 0"]),
            ("firmware: PGCWAIT fixes the spacing", ["--emu", "--env", "PGCWAIT=8", "--out", "fw.ppm"],
             ["-d", "small.bmp"], ["spacing 8 port reads (started at 8, from PGCWAIT)", "exit 0"]),
            ("firmware: Esc while drawing: text display back", ["--emu", "--esc-after", "15000"],
             ["-v", "-d", "small.bmp"], ["Esc pressed", "display", "PGC showing the emulator", "exit 0"]),
            ("firmware: Esc while drawing, accesses failing", ["--emu", "--esc-after", "15000", "--fail",
             "10", "--rubbish", "bus"], ["-v", "small.bmp"], ["Esc pressed", "PGC showing the emulator"]),
            ("firmware: -r restarts the board", ["--emu"], ["-r"],
             ["restarting the PGC", "pgcimg: done", "exit 0", "PGC showing the emulator"]),
            ("firmware: -d sent to a file, also on screen", ["--emu", "--log", "fw.log"],
             ["-d", "small.bmp"], ["screen: PGCIMG 0.", "screen: Waiting for a key", "log: PGCIMG 0.",
                                   "log: Waiting for a key", "exit 0"]),
            ("firmware: every 50th access cut short", ["--emu", "--flaky", "50", "--out", "fw.ppm"],
             ["-v", "small.bmp"], ["IBM PGC at C600", "exit 0"]),
            ("firmware: bursts of 4 failures, bus value left", ["--emu", "--flaky", "150", "--burst", "4",
             "--rubbish", "bus", "--out", "fw.ppm"], ["-v", "small.bmp"], ["exit 0"]),
            ("firmware: bursts of 16 failures, FFh", ["--emu", "--flaky", "150", "--burst", "16",
             "--rubbish", "ff", "--out", "fw.ppm"], ["-v", "small.bmp"], ["exit 0"]),
            ("firmware: bursts of 32 failures, random", ["--emu", "--flaky", "100", "--burst", "32",
             "--rubbish", "random", "--out", "fw.ppm"], ["-v", "small.bmp"], ["exit 0"]),
            ("firmware: board left mid-command", ["--emu", "--stuck"], ["-d", "small.bmp"],
             ["warm restart done", "answered in hex mode", "exit 0"]),
            ("firmware: board with its reply ring full", ["--emu", "--wedged"], ["-d", "small.bmp"],
             ["answered in hex mode", "exit 0"]),
            ("firmware: BIOS shadow (reads stale)", ["--shadow", "ro"], ["small.bmp"],
             ["do not stick", "exit 1"]),
            ("firmware: BIOS shadow (writes lost)", ["--shadow", "rw"], ["small.bmp"],
             ["waiting for the board", "no board found", "exit 1"])):
        p = subprocess.run([sys.executable, "-I", tool, "--roms", roms] + opts + [os.path.abspath(exe)] + args,
                           cwd=T, capture_output=True, text=True)
        msg = p.stdout + p.stderr
        ok = all(x in msg for x in want) and "board reported" not in msg
        # the board must only ever be given the bytes PGCIMG meant
        rings = re.findall(r"command ring: (\d+) wrong bytes handed over, (\d+) unrun", msg)
        ok = ok and bool(rings) and all(r == ("0", "0") for r in rings)
        note = ""
        if ok and "--out" in opts:
            src, w, h = pics[args[-1]]
            frac, worst = compare(pixels(Image.open(os.path.join(T, "fw.ppm")).convert("RGB")),
                                  expected("ibm", w, h, "rgb", pixels(src)))
            note = "screen mismatch %.4f%%" % (100 * frac)
            ok = frac == 0
        report(ok, name, "ibm", note, msg)


def verticom_boards():
    """The Verticom M-series boards, modelled in tests/simboard.c."""
    base = testimage(300, 200)
    big = testimage(1000, 700)
    p8 = os.path.join(T, "vt_pal8.bmp")
    q8 = base.quantize(200)
    q8.save(p8)
    ncol = struct.unpack("<I", open(p8, "rb").read()[46:50])[0] or 256
    pal = q8.getpalette()[:768]
    pal += [0] * (768 - len(pal))
    pal3 = [pal[i:i + 3] for i in range(0, 768, 3)]
    p12 = os.path.join(T, "vt_pal12.png")
    q12 = base.quantize(12)
    q12.save(p12)
    pal12 = q12.getpalette()[:768]
    pal12 += [0] * (768 - len(pal12))
    n12 = len(q12.getpalette()) // 3
    pal12 = [pal12[i:i + 3] for i in range(0, 768, 3)]
    rgb = os.path.join(T, "vt_rgb.bmp")
    big.save(rgb)
    g8 = os.path.join(T, "vt_g8.png")
    base.convert("L").save(g8)
    for k in ("m16", "m16e", "m256e"):
        check("Verticom BMP 8-bit palette", k, p8, expected(k, 300, 200, "index", pixels(q8), pal3, pal_n=ncol))
        check("Verticom PNG 12-colour palette", k, p12, expected(k, 300, 200, "index", pixels(q12), pal12, pal_n=n12))
        check("Verticom BMP 24-bit 1000x700", k, rgb, expected(k, 1000, 700, "rgb", pixels(big)))
        check("Verticom PNG gray 8", k, g8, expected(k, 300, 200, "gray", pixels(base.convert("L"))))
    check("Verticom palette -g", "m16e", p8, expected("m16e", 300, 200, "index", pixels(q8), pal3, gray=True,
                                                         pal_n=ncol), "-g")
    exp = expected("m16", 1000, 700, "rgb", pixels(big))
    check("Verticom 16-byte mailbox", "m16", rgb, exp, extra={"SIMBOX": "16"})
    check("Verticom 68000 sees 32 of 256 bytes", "m16", rgb, exp, extra={"SIMBOX68": "32"})
    check("Verticom 16-byte mailbox", "m16e", rgb, expected("m16e", 1000, 700, "rgb", pixels(big)),
          extra={"SIMBOX": "16"})
    check("Verticom graphics shown at first", "m256e", rgb, expected("m256e", 1000, 700, "rgb", pixels(big)),
          extra={"SIMSHOWN": "g"})
    # Other displays at BC000h and ports 3D8h/3DAh: nothing to find, and
    # their memory put back.
    exp = expected("ibm", 300, 200, "index", pixels(q8), pal3)
    for d in ("cga", "vga"):
        check("Verticom probe beside a %s" % d.upper(), "ibm", p8, exp, extra={"SIMDISP": d})
        rc, msg, shot = run("none", p8, extra={"SIMDISP": d})
        report(rc == 1 and "no board found" in msg and "problems 0" in msg and "VERT.COM" not in msg,
               "Verticom probe, no board, %s" % d.upper(), "none", (msg.strip().splitlines() or [""])[-1], msg)
    rc, msg, shot = run("m16e", p8, extra={"SIMVERT": "1"})
    report(rc == 1 and "VERT.COM" in msg, "Verticom with VERT.COM loaded", "m16e",
           "message given" if "VERT.COM" in msg else "", msg)
    # pgcimg -d tests the drawing engine first; then the picture as usual.
    for k in ("m16", "m16e", "m256e"):
        rc, msg, shot = run(k, p8, "-d")
        miss = [w for w in ENGINE_OK if w not in msg]
        ok = rc == 0 and not miss and "problems 0" in msg
        if ok:
            frac, worst = compare(shot, expected(k, 300, 200, "index", pixels(q8), pal3, pal_n=ncol))
            ok = frac == 0
        report(ok, "Verticom -d: engine test", k, "missing: %s" % miss[0] if miss else "", msg)


# What pgcimg -d reports from a drawing engine that works as the ROMs show.
ENGINE_OK = ["testing the drawing engine:",
             " 0:0,0 1:0,1 2:0,2 4:0,4 8:0,8 16:0,16 32:0,32 63:0,63",
             " 64:0,64 65:0,65 127:0,127 128:0,128 129:0,129 191:0,191 192:0,192 255:0,255",
             " 1:1,10 4:4,10 5:8,10 6:9,10 9:12,10 10:16,10 127:202,10 128:203,10",
             "written 1-8, read back: 1 2 3 4 5 6 7 8",
             "from (300,0): pels 1 there and 2 at y xor 2^b read back as (should be 12):"
             " 0:12 1:12 2:12 3:12 4:12 5:12 6:12 7:12 8:12",
             "from (300,351): pels 1 there and 2 at y xor 2^b read back as (should be 12):"
             " 0:12 1:12 2:12 3:12 4:12 5:12 6:12 7:12 8:12",
             "x bits b from (0,20), the same: 0:12 1:12 2:12 3:12 4:12 5:12 6:12 7:12 8:12 9:12",
             "x bits b from (600,20), the same: 0:12 1:12 2:12 3:12 4:12 5:12 6:12 9:12",
             "(should end at 0,64; 0,0; 0,63; 160,0): 0,64; 0,0; 0,63; 160,0",
             "colour 5, 0 waits: busy for 0 reads, ends at (0,479); pels 5 5 5 5 5 5 5 5",
             "colour 6, 10 waits: busy for 0 reads, ends at (0,479); pels 6 6 6 6 6 6 6 6",
             "colour 9, 10 waits: busy for 0 reads, ends at (0,479); pels 9 9 9 9 9 9 9 9",
             "colour 10, 10 waits: busy for 0 reads, ends at (0,479); pels 10 10 10 10 10 10 10 10",
             "every pel written with colour 3: pels 3 3 3 3 3 3 3 3"]


def verticom_firmware(vroms, exe):
    """The DOS program on an emulated PC with a Verticom board running its
    own ROM (tests/verticom.py)."""
    tool = os.path.join(HERE, "verticom.py")
    base = testimage(160, 120)
    base.save(os.path.join(T, "VTRGB.BMP"))
    q = base.quantize(200)
    q.save(os.path.join(T, "VTPAL.BMP"))
    pal = q.getpalette()[:768]
    pal += [0] * (768 - len(pal))
    pal3 = [pal[i:i + 3] for i in range(0, 768, 3)]
    ncol = struct.unpack("<I", open(os.path.join(T, "VTPAL.BMP"), "rb").read()[46:50])[0] or 256
    base.convert("L").save(os.path.join(T, "VTGREY.PNG"))
    for k in ("m16", "m16e", "m256e"):
        exps = {"vtrgb.bmp": expected(k, 160, 120, "rgb", pixels(base)),
                "vtpal.bmp": expected(k, 160, 120, "index", pixels(q), pal3, pal_n=ncol),
                "vtgrey.png": expected(k, 160, 120, "gray", pixels(base.convert("L")))}
        cases = [("picture", [], "vtrgb.bmp"), ("palette picture", [], "vtpal.bmp"),
                 ("grey picture", [], "vtgrey.png")]
        if k != "m256e":
            cases += [("two runs in a row", ["--runs", "2"], "vtrgb.bmp"),
                      ("16-byte mailbox", ["--mailbox", "16"], "vtrgb.bmp")]
        if k != "m16":
            cases += [("graphics shown at first", ["--graphics"], "vtrgb.bmp")]
        cases += [("-d: engine test", ["-d"], "vtrgb.bmp")]
        for what, opts, pic in cases:
            out = os.path.join(T, "vt.ppm")
            if os.path.exists(out):
                os.remove(out)
            args = opts if opts[:1] == ["-d"] else []
            opts = [] if args else opts
            p = subprocess.run([sys.executable, "-I", tool, "--roms", vroms, "--board", k, "--out", out] +
                               opts + [os.path.abspath(exe), "-v"] + args + [pic],
                               cwd=T, capture_output=True, text=True)
            msg = p.stdout + p.stderr
            runs = int(opts[1]) if opts[:1] == ["--runs"] else 1
            ok = (p.returncode == 0 and "PROBLEM" not in msg and
                  all("run %d: exit 0" % r in msg for r in range(1, runs + 1)) and
                  ("power-on test result 0" in msg if k == "m16" else True) and
                  all(w in msg for w in (ENGINE_OK if args else [])))
            note = ""
            if ok:
                frac, worst = compare(pixels(Image.open(out).convert("RGB")), exps[pic])
                note = "screen mismatch %.4f%%" % (100 * frac)
                ok = frac == 0
            report(ok, "Verticom ROM: " + what, k, note, msg)


def main():
    global T, EXE
    ap = argparse.ArgumentParser(description="PGCIMG tests on a PC host")
    ap.add_argument("--roms", help="directory with the IBM PGC ROMs (6137323.u44, 6137322.u43)")
    ap.add_argument("--exe", help="a DOS build of PGCIMG, for the firmware tests")
    ap.add_argument("--vroms", help="directory with the Verticom ROMs (see tests/verticom.py)")
    ap.add_argument("--keep", action="store_true", help="keep the temporary directory")
    a = ap.parse_args()
    T = tempfile.mkdtemp(prefix="pgcimg-test-")
    try:
        EXE = build(T)
        simulated_boards()
        verticom_boards()
        if a.roms and a.exe:
            firmware(a.roms, a.exe)
        if a.vroms and a.exe:
            verticom_firmware(a.vroms, a.exe)
    finally:
        if a.keep:
            print("files in", T)
        else:
            shutil.rmtree(T, ignore_errors=True)
    print("%d failed" % len(FAIL) if FAIL else "all passed")
    sys.exit(1 if FAIL else 0)


main()
