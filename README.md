# PGCIMG

PGCIMG is an MS-DOS program that shows BMP, PNG and JPEG pictures on an IBM
Professional Graphics Controller (PGC) or a Matrox PG board. It runs on any PC
from an IBM XT (8088, no FPU, 640 KB) upwards. It is one C source file that
builds with Borland/Turbo C, Microsoft C and OpenWatcom.

```text
PGCIMG [-c] [-g] [-n] [-v] picture

  -c  crop pictures larger than the screen instead of shrinking them
  -g  grey scale
  -n  no dithering
  -v  describe the board and the picture afterwards
```

The picture stays on screen until you press a key; then the board's previous
display and colour table are restored. Esc or Ctrl-C stops loading. Options may
also be written `/c`, `/g` and so on.

## Download

[downloads/pgcimg-0.1.0.zip](downloads/pgcimg-0.1.0.zip) holds `pgcimg.exe`
0.1.0, built with OpenWatcom as described under [Building](#building), and
the license. Unzip it on the DOS machine (PKUNZIP 2.04g or later, or any
unzip) and run `pgcimg`.

## Boards

| Board | How PGCIMG drives it | Screen | Colour table |
| --- | --- | --- | --- |
| IBM PGC | PGC commands at C6000h or C6400h | 640 × 480 | 4 bits a primary |
| Matrox PG-640, PG-640A, SM-640 | PGC commands at C6000h or C6400h | 640 × 480 | 8 bits a primary |
| Matrox PG-1280 family | PGC commands at C6000h or C6400h | as the board reports | 8 bits a primary |
| Matrox PG-641, PG-1024, PG-1281, PG2-1281 (PG Series 1) | LIB Shell commands at C600h or `PG1281` | as the board reports | as the board reports |

PGCIMG first looks for a LIB Shell board, then for a PGC-compatible board at
C6000h and C6400h. It uses the board's whole screen, at whatever size the board
reports (640 × 480 to 2048 × 2048).

- **PGC-compatible boards.** PGCIMG switches the board to hexadecimal
  commands, saves its colour table with `LUTSAV`, and writes the picture one row
  at a time with `IMAGEW`, run-length packed. The board type byte at offset 3F8h,
  and whether the firmware answers Matrox's `FLAGRD 30`, tell a Matrox board
  from an IBM PGC; Matrox boards get 8-bit `LUTX` colours.
- **LIB Shell boards.** The LIB Shell must already be loaded, as Matrox's
  software describes. If the board is not at C600h, set its segment in the
  environment as for Matrox's own programs, for example `set PG1281=0xCE00`.
  PGCIMG writes rows with `LSWRRST` and restores the board's colour table and
  adapter emulation (`LSEMULEN`) at the end.

### Hardware notes

These come from testglobe's PGC driver and from pgc-gremlin's study of the IBM
PGC (see Credits).

- The IBM PGC's communication area is its own 8088's memory. Each host access
  stops that processor until the access ends. A fast PC that polled the
  board back to back would starve the command it was waiting for. So every
  wait in PGCIMG pauses between polls by reading port 61h, and timeouts count
  BIOS timer ticks, not loops. The waits therefore behave the same at
  4.77 MHz as on a fast 486.
- Turn off BIOS shadowing and caching of C0000h–C7FFFh (often labelled "video
  BIOS shadow"). They cover the communication area: the board is then not
  found, or it stops answering.
- The board stretches every host bus cycle. If it is unreliable in a fast
  machine, try an 8 MHz ISA bus clock.
- A board that was just switched on, or reset by another program, is given
  time to finish its self-tests. A warm restart then clears anything a
  previous program left running. On a PG-640A this also ends Self-test B, which
  otherwise keeps the board busy.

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
  dithered greys on the IBM PGC. `-n` rounds to the nearest colour instead of
  dithering.
- **Transparency.** Transparent parts are blended onto black.

Not supported: progressive and arithmetic-coded JPEG (they would need the whole
picture in memory), CMYK and 12-bit JPEG, interlaced PNG, and RLE-compressed
BMP. PNG checksums are not checked.

### Memory and speed

PGCIMG is about 36 KB and uses no floating point. It needs the 32 KB PNG
window, a few picture rows, and for JPEG one row of 8 × 8 blocks (16 rows for
2× subsampling). A 640 × 480 picture needs well under 100 KB besides the
program. Pictures up to 16,000 pixels wide are accepted if memory allows.

On an 8088, JPEG and PNG decoding is slow: expect minutes for a
640 × 480 photo. BMP is fastest. Rows that will not appear on the screen are
skipped, so shrinking a large picture costs less than its size suggests.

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

## Testing

The OpenWatcom build compiles without warnings. The decoders and both board
interfaces were also tested on a PC host against simulated boards: an IBM PGC
with a 4-bit table, a Matrox PG-640A and PG-1280, and LIB Shell boards with 8-
and 4-bit tables. The tests covered every BMP and PNG variant above (output
exact), JPEG (within the usual ±1 of IDCT rounding), shrinking, cropping, the
alternate addresses, and boards that do not answer. Every wait loop was checked
to pause between polls.

PGCIMG has not yet been tried on real hardware. Things to confirm there:

- the board is found and identified;
- the pause between polls is long enough on a fast PC;
- Matrox's `LUTX` colours;
- `LSWRRST` on the PG Series 1;
- the colour table and display are restored at the end.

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
  timing from the logic diagrams and the ROM.
- **Manuals:** *IBM Professional Graphics Controller Technical Reference*
  (1984); Matrox *PG-640A User's Manual* (1987); Matrox *LIB Shell Command
  Reference Manual* (1989) and the Matrox PG Series 1 C binding source (1990).
- **Inflate** decodes Huffman codes by the method of Mark Adler's `puff.c`
  (zlib distribution). It follows RFC 1950/1951 and the PNG specification.
- **JPEG** follows ITU-T T.81 and JFIF. The IDCT is the Arai–Agui–Nakajima
  algorithm as arranged in the Independent JPEG Group's `jidctfst.c`. This
  software is based in part on the work of the Independent JPEG Group.

## License

MIT License; see [LICENSE](LICENSE). The PGCBMP notice above covers the parts
derived from PGCBMP.
