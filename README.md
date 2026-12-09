# PGCIMG

PGCIMG is an MS-DOS program that shows BMP, PNG and JPEG pictures on an IBM
Professional Graphics Controller (PGC), a Matrox PG board, another
PGC-compatible board such as the VMI Image Manager 1024, or a Verticom
M-16, M-16E or M-256E. It runs on any PC from an IBM XT (8088, no FPU,
640 KB) upwards. It is one C source file, plus a header that holds a small
68000 program for the Verticom boards, and builds with Borland/Turbo C,
Microsoft C and OpenWatcom into a single `pgcimg.exe`.

PGCIMG aims to expand upon PGCBMP by John Elliott. Taking a fresh start, it
broadens support to other "PG" clone cards, works with 386-speed computers on
the IBM PGC which previously did not work, and adds compact .JPEG and .PNG support
to the .BMP. No C bindings for LibShell are needed, the opcodes are sent directly
to the boards without the library being linked.

This is a preliminary release made with AI coding. It has been tested on real
hardware of each type (IBM PGC, Matrox PG-640A and Matrox PG-641 specifically),
and seems to work properly.

```text
PGCIMG [-c] [-g] [-n] [-v] [-d] picture
PGCIMG -r

  -c  crop pictures larger than the screen instead of shrinking them
  -g  grey scale
  -n  no dithering
  -v  describe the board and the picture afterwards
  -d  diagnose: report each step as it happens
  -r  restart a PGC left showing a picture (back to its text)
```

The picture stays on screen until you press a key; then the board's previous
display and colour table are restored. Esc or Ctrl-C stops loading, and
restores them the same way. Options may also be written `/c`, `/g` and so on.

If a PGC that is also the PC's only display is ever left showing a picture,
type `pgcimg -r` and Enter, even though the text cannot be seen. It sets the
board's cold restart flag, so the board starts afresh on its text display, as
at power-up, without switching the PC off.

## Download

[downloads/pgcimg-0.1.22.zip](downloads/pgcimg-0.1.22.zip) holds `pgcimg.exe`
0.1.22, built with OpenWatcom as described under [Building](#building), and
the license. Unzip it on the DOS machine (PKUNZIP 2.04g or later, or any
unzip) and run `pgcimg`.

## Boards

| Board | How PGCIMG drives it | Screen | Colour table |
| --- | --- | --- | --- |
| IBM PGC | PGC commands at C6000h or C6400h | 640 × 480 | 4 bits a primary |
| Matrox PG-640, PG-640A, SM-640 | PGC commands at C6000h or C6400h | 640 × 480 | 8 bits a primary |
| Matrox PG-1280 family | PGC commands at C6000h or C6400h | as the board reports | 8 bits a primary |
| VMI Image Manager 1024 (untested) | PGC commands at C6000h or C6400h | 1024 × 800 or 640 × 480, from its type byte | 8 bits a primary |
| Matrox PG-641, PG-1024, PG-1281, PG2-1281 (PG Series 1) | LIB Shell commands at C600h or `PG1281` | as the board reports | as the board reports |
| Verticom M-16 with ROM 2.1 (untested) | its own 68000 program, through the mailbox at BC000h and CGA ports 3D8h and 3DAh | 640 × 480, 16 colours | 4 bits a primary |
| Verticom M-16E (drawing not yet right) | the same | 640 × 480, 16 colours | 6 bits a primary |
| Verticom M-256E (untested) | the same | 640 × 480, 256 colours | 6 bits a primary |

PGCIMG first looks for a LIB Shell board, then for a Verticom M-series
board, then for a PGC-compatible board at C6000h and C6400h. It uses the board's whole screen, at whatever size the board
reports (640 × 480 to 2048 × 2048).

- **PGC-compatible boards.** PGCIMG switches the board to hexadecimal
  commands, saves its colour table with `LUTSAV`, and writes the picture one row
  at a time with `IMAGEW`, run-length packed. The board type byte at offset 3F8h,
  and whether the firmware answers Matrox's `FLAGRD 30`, tell a Matrox board
  from an IBM PGC; Matrox boards get 8-bit `LUTX` colours. A board that is
  neither, with 2 or 6 in its byte at 3FAh, is taken for a VMI Image Manager
  1024, as VMI's driver for AutoCAD does: it gets `LUTX` colours too, and
  the screen size that byte gives. Nobody has tried PGCIMG on one yet; a
  `pgcimg -d` log from one would be welcome.
- **Verticom M-series boards.** Their ROMs draw nothing themselves:
  Verticom's own software loads a drawing program into the board first
  (`VERT.COM`). PGCIMG doesn't need it. It loads a small 68000 program of
  its own, which is built into `pgcimg.exe`, sends it the colour table and
  the picture's rows, and hands the board back to its ROM at the end. The
  ROM tells the boards apart: the M-16's answers in packets, the M-16E's
  reports its model, and an M-256E has 8 bit planes where an M-16E has 4.
  - **`VERT.COM` must not be loaded.** A board running it no longer answers
    as its ROM does, and PGCIMG says so: take it out of `CONFIG.SYS` and
    restart.
  - **16 colours.** On the M-16 and M-16E, pictures with up to 16 colours in
    their palette keep them. Others use a fixed table of 2 reds, 4 greens
    and 2 blues, dithered, and grey pictures 16 greys.
  - **Afterwards** the M-16E and M-256E show their text emulation again if
    they showed it before. The colour table is not put back, and on the
    M-16 the picture stays on the screen.
  - **On a real M-16E,** 0.1.21 found the board, loaded its program and
    drew a picture with the right colours, so the mailbox at BC000h and
    the two CGA port bits are right there. But some 64-line bands of rows
    landed 64 lines too low, and the screen was not cleared first (see
    Verticom M-series firmware under [Hardware](hardware.md)). The emulated
    boards, running the real ROMs, do neither (see [Testing](testing.md)).
    `pgcimg -d` now tests the board's drawing engine before drawing and
    logs what it finds; that log, from any of these boards, is what is
    needed to fix it.
  - **The M-16 and M-256E are untested.** The M-16's ROM takes another
    format from the M-16E's, so that it is reached the same way is an
    assumption.
- **LIB Shell boards.** The LIB Shell board-side code must already be loaded,
  for example with `c:\pg\ls\pgdown1 c:\pg\ls\ls.out`, as [Matrox's software](https://archive.org/details/matrox-pg-series) describes. If the board is not at C600h, set its segment in the
  environment as for Matrox's own programs, for example `set PG1281=0xCE00`.
- Turn off BIOS shadowing and caching of C0000h–C7FFFh (often labelled "video
  BIOS shadow" or "video BIOS cacheable"), and keep memory managers off every
  address the board decodes:
  - **IBM PGC and PGC-compatible boards:** C6000h–C67FFh, which covers the
    communication area at both addresses PGCIMG tries, C6000h and C6400h
    (for EMM386, `X=C600-C67F`).
  - **PG Series 1 (LIB Shell) boards:** C6000h–C7FFFh, as Matrox's own
    drivers require ("not below C800"), since the board decodes more than
    the 1 KB that PGCIMG uses (for EMM386, `X=C600-C7FF`). For a board moved
    elsewhere with `PG1281`, exclude 8 KB from its segment.

  `X=C600-C7FF` suits every board at C600h. Without these exclusions, the PC
  reads a copy of the communication area, or writes miss the board. PGCIMG then says
  "writes to the PGC's memory do not stick", or the board misreads its
  commands and stops answering.
  
See [Hardware](hardware.md) for more information on board specifics.
   
## Pictures

| Format | Supported |
| --- | --- |
| BMP | Windows and OS/2 bitmaps; 1, 4, 8, 16, 24 and 32 bits a pixel; uncompressed or bit fields; bottom-up or top-down |
| PNG | every colour type and bit depth (1 to 16 bits), with transparency; not interlaced |
| JPEG | baseline and extended (sequential, Huffman) JPEG/JFIF; grey or colour; any 1× or 2× chroma subsampling; restart markers |

How the picture is shown:

- **Size.** A picture larger than the screen is shrunk to fit and keeps its
  shape; with `-c` it is cropped instead. Smaller pictures are shown at full
  size. Either way the picture is centred.
- **Colour.** A picture with a palette (≤ 8-bit BMP, palette PNG) uses its own
  colours. True-colour pictures use a fixed 6 × 6 × 6 colour cube with ordered
  (Bayer) dithering. The cube's levels (0, 51, … 255) are exact even in the IBM
  PGC's 4-bit colour table. Grey pictures (or `-g`) use 256 greys, or 16
  dithered greys on the IBM PGC. The 16-colour Verticom boards have 16 greys
  too, and use a dithered 2 × 4 × 2 table in place of the cube, also for
  palettes of more than 16 colours. `-n` rounds to the nearest colour instead of
  dithering.
- **Transparency.** Transparent parts are blended onto black.

Not supported: progressive and arithmetic-coded JPEG (they would need the whole
picture in memory), CMYK and 12-bit JPEG, interlaced PNG, and RLE-compressed
BMP. PNG checksums are not checked.

### Memory and speed

PGCIMG uses no floating point. Loaded, it takes 78,514 bytes: 42.7 KB of code
and 34 KB of tables, other data and stack. With the 256-byte PSP and all
640 KB free, about 577 KB is left for picture buffers.

The decoders never hold a whole picture. They decode a few rows at a time and
send each one to the board. So the memory a picture needs depends on its
width, not its height:

- **BMP:** one row.
- **PNG:** its 32 KB decompression window, the current and previous raw rows,
  and one converted row.
- **JPEG:** one band of 8 × 8 blocks (16 rows tall with 2× vertical
  subsampling), plus one converted row.

In a 16-bit program each buffer must also fit in a 64 KB segment. That
limits widths to 16,000 pixels (an RGB row is then 48,000 bytes). Heights are
limited to 65,000 rows for BMP and PNG, and 65,535 for JPEG (the format's own
maximum).

The largest pictures accepted, and the picture buffers they need, as measured
with the simulated boards described under [Testing](testing.md). One pixel wider
is refused as "unsupported picture size".

| Picture | Largest | Buffers | Limited by |
| --- | --- | --- | --- |
| BMP, any bit depth | 16,000 × 65,000 | 48 KB (16 KB at 8 bits or fewer) | width and height limits |
| PNG, 8 bits or fewer, any colour type | 16,000 × 65,000 | up to 209 KB (RGBA) | width and height limits |
| PNG, 16-bit grey or grey and alpha | 16,000 × 65,000 | under 209 KB | width and height limits |
| PNG, 16-bit RGB | 10,833 × 65,000 | 195 KB | a raw row (6 bytes a pixel) must fit 64 KB |
| PNG, 16-bit RGBA | 8,124 × 65,000 | 187 KB | a raw row (8 bytes a pixel) must fit 64 KB |
| JPEG, grey | 16,000 × 65,535 | 128 KB | width limit, JPEG's height |
| JPEG, colour 4:2:2 | 16,000 × 65,535 | 304 KB | width limit, JPEG's height |
| JPEG, colour 4:4:4 or 4:2:0 | 16,000 × 65,535 | 432 KB | width limit, JPEG's height |
| JPEG, colour 4:4:0 (uncommon) | 16,000 × 65,535 | 560 KB | width limit, JPEG's height |

About 4 KB more goes to the file buffer in every case. So with 640 KB free,
memory never decides the limit for ordinary pictures; the 64 KB rule does.

Memory runs out first in these cases, and PGCIMG reports "not enough memory"
before touching the board:

- **Rare JPEG sampling layouts.** If all three components are 1 × 2, the
  limit is about 11,200 pixels wide. For the largest legal MCU of 10 blocks,
  it is about 13,300.
- **Machines with less free memory.** DOS and drivers usually leave 550 to
  620 KB. With 560 KB free, a 4:4:0 JPEG fits up to about 14,000 pixels wide.
  Everything else in the table still fits.

The disk can limit huge BMPs first. A FAT16 file cannot exceed 2 GB, so a
24-bit BMP 16,000 pixels wide stops at about 44,700 rows, and a 32-bit one at
about 33,500. DOS 3.x partitions (32 MB) are far smaller still.

A 640 × 480 picture needs well under 100 KB of buffers.

On an 8088, decoding is slow. In the emulator, at roughly an XT's speed, a
640 × 480 24-bit BMP takes about two and a half minutes; JPEG and PNG take
longer. At 386 speed it takes about 11 seconds on a board that never fails. On
the emulated IBM PGC, about 4 of those seconds are the board's own pace: its
8 MHz 8088 draws every pixel. Real boards differ: on a 386 with a PG-640A, `-d`
measured a write to the board at 43 µs and a read at 17 µs, so the writes alone
take about 12 seconds for a 640 × 480 photo, whatever the program. BMP is
fastest. A large picture is shrunk to the screen, but JPEG and PNG must still
decode every row. Only BMP skips rows that will not be shown. Pictures near the
limits above are practical only on much faster machines.

### Processors

One executable serves every processor from the 8088 up. It uses only 8086
instructions, which a 286, 386 or later runs at full speed.

Compiling for 286 or 386 instructions instead was measured with OpenWatcom.
Most of the busiest routines got 0–8% shorter, and the dithering loop about
25%. Even 386 code still did the JPEG transform's 32-bit multiplies through the
compiler's library routine, which is slow on any processor. So the transform
now does those multiplies with 16-bit operations, exactly, on every processor.

Detecting the processor and carrying separate 286 and 386 code would need
inline assembly, which each compiler writes differently. Turbo C 2.0 and
Microsoft C 5.1 and 6.0 cannot produce 386 code at all. For a few percent,
PGCIMG does without.

## Building

A 16-bit DOS compiler in the compact memory model is needed. The Makefile
detects WMAKE and Borland MAKE; anything else is taken as NMAKE:

| Compiler | Command | Or by hand |
| --- | --- | --- |
| OpenWatcom | `wmake` | `wcl -bt=dos -l=dos -0 -mc -os -s pgcimg.c` |
| Borland C++ | `make` | `bcc -mc -O -Z -d pgcimg.c` |
| Turbo C | `make -DTCC` | `tcc -mc -O -Z -d pgcimg.c` |
| Microsoft C 6 and up | `nmake` | `cl /AC /Os /Gs pgcimg.c` |
| Microsoft C 5.1 | — | `cl /AC /Os /Gs pgcimg.c` |

`make clean` (or `wmake clean`, `nmake clean`) removes the object and program.
OpenWatcom can also cross-build from Linux or Windows with the same `wmake`.

`pgcimg.c` includes `vert68k.h`, the bytes of the 68000 program that PGCIMG
loads into a Verticom board, so they end up inside `pgcimg.exe` and the
program needs no other file. The header is in the repository, so building
needs only the C compiler. After changing the 68000 program's source,
`m68k/vert.s`, run `m68k/build.sh` to make the header again; it needs GNU
binutils for the 68000 (on Debian and Ubuntu, `binutils-m68k-linux-gnu`).

## Testing
See [Testing](testing.md) for information.

## Versions

PGCIMG has a three-part version, *major.minor.patch*, shown by `pgcimg` with
no arguments and by `-v`. It started at 0.1.0. Every pushed commit that
changes the code adds one to the patch number; after 0.1.99 comes 0.2.0, then
0.2.1, and so on. Each new version changes `VERSION` in `pgcimg.c` and
replaces the zip in `downloads` with `pgcimg-<version>.zip`, built from that
code.

## Credits

- **PGCBMP** by John Elliott (2004), bundled with PGCTALK and later kept at
  [trguhq/pgcbmp](https://github.com/trguhq/pgcbmp), showed 256-colour BMP
  files on the IBM PGC with `IMAGEW`. PGCIMG's `IMAGEW` run-length packing
  follows it. PGCBMP is Copyright (c) 2004 John Elliott and is distributed
  under these terms:

  > This software is provided 'as-is', without any express or implied
  > warranty. In no event will the authors be held liable for any damages
  > arising from the use of this software. Permission is granted to anyone to
  > use this software for any purpose, including commercial applications, and
  > to alter it and redistribute it freely, subject to the following
  > restrictions: 1. The origin of this software must not be misrepresented;
  > you must not claim that you wrote the original software. If you use this
  > software in a product, an acknowledgment in the product documentation
  > would be appreciated but is not required. 2. Altered source versions must
  > be plainly marked as such, and must not be misrepresented as being the
  > original software. 3. This notice may not be removed or altered from any
  > source distribution.

- **[testglobe](https://github.com/trguhq/testglobe)** (trguhq), whose Matrox
  LibShell and PGC driver worked out the things PGCIMG relies on:
  - board detection, and the LIB Shell host interface;
  - restart handling;
  - Matrox identification and the `LUTX` and screen-size commands;
  - pausing between polls on fast machines.
- **[pgc-gremlin](https://github.com/trguhq/pgc-gremlin)** (trguhq), whose PGC
  version (develop branch) documents the IBM PGC's host interface, firmware and
  timing from the logic diagrams and the ROM. Its firmware tracer,
  `verilog/pgc_trace.py`, provided the PGC hardware model in
  `tests/ibmpgc.py`, which runs on the
  [unicorn](https://www.unicorn-engine.org/) CPU emulator.
- **Manuals:** *IBM Professional Graphics Controller Technical Reference*
  (1984); Matrox *PG-640A User's Manual* (1987); Matrox *LIB Shell Command
  Reference Manual* (1989) and the Matrox PG Series 1 C binding source (1990),
  including its low-level `IOPUTBUF.ASM`.
- **Matrox's PG-Series Windows 3.1 display drivers** (No. 1434-100, 1993),
  from the same [Matrox software](https://archive.org/details/matrox-pg-series)
  collection, examined by disassembly for how they use the board.
- **AutoCAD Release 10's display drivers** (Autodesk, 1989): `DSPGC.DRV`,
  `DS1024.DRV`, `DSVRTH.DRV` and `DSVERT.DRV`, examined by disassembly for
  how they drive the IBM PGC, HP 82960, Matrox PG-640, VMI Image Manager 1024
  and Verticom boards (see Driver analysis under [Hardware](hardware.md)).
  PGCIMG's Image Manager support follows `DS1024.DRV`: the type byte at 3FAh
  and `LUTX` colours. Its Verticom support takes from `DSVERT.DRV` the
  mailbox at BC000h and the handshake on ports 3D8h and 3DAh.
- **The Verticom M-16 (ROM 2.1) and M-16E firmware**, read from the boards'
  EPROMs and examined by disassembly (see Verticom M-series firmware under
  [Hardware](hardware.md), and every routine in
  [Verticom ROM routines](verticom-routines.md)). PGCIMG's 68000 program uses the boards' drawing
  engine, colour tables and host protocols as the ROMs do, and
  `tests/verticom.py` runs the ROMs themselves.
- **Inflate** decodes Huffman codes by the method of Mark Adler's `puff.c`
  (zlib distribution). It follows RFC 1950/1951 and the PNG specification.
- **JPEG** follows ITU-T T.81 and JFIF. The IDCT is the Arai–Agui–Nakajima
  algorithm as arranged in the Independent JPEG Group's `jidctfst.c`. This
  software is based in part on the work of the Independent JPEG Group.

## License

MIT License; see [LICENSE](LICENSE). The PGCBMP notice above covers the parts
derived from PGCBMP. `tests/ibmpgc.py` adapts pgc-gremlin's `pgc_trace.py` and
is under that file's license, Creative Commons Attribution-ShareAlike 4.0
International.
