# PGCIMG

PGCIMG is an MS-DOS program that shows BMP, PNG and JPEG pictures on an IBM
Professional Graphics Controller (PGC) or a Matrox PG board. It runs on any PC
from an IBM XT (8088, no FPU, 640 KB) upwards. It is one C source file that
builds with Borland/Turbo C, Microsoft C and OpenWatcom.

PGCIMG aims to expand upon PGCBMP by John Elliott. Taking a fresh start, it
broadens support to other "PG" clone cards, works with 386-speed computers on
the IBM PGC which previously did not work, and adds compact .JPEG and .PNG support
to the .BMP. No C bindings for LibShell are need, the opcodes are sent directly
to the boards without the library being linked.

This is a preliminary release made with AI coding. It has been tested on real
hardware of each type and seems to work properly.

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

[downloads/pgcimg-0.1.18.zip](downloads/pgcimg-0.1.18.zip) holds `pgcimg.exe`
0.1.18, built with OpenWatcom as described under [Building](#building), and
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
- **LIB Shell boards.** The LIB Shell board-side code must already be loaded,
  for example with `c:\pg\ls\pgdown1 c:\pg\ls\ls.out`, as [Matrox's software](https://archive.org/details/matrox-pg-series) describes. If the board is not at C600h, set its segment in the
  environment as for Matrox's own programs, for example `set PG1281=0xCE00`.
  PGCIMG writes rows with `LSWRRST` and restores the board's colour table and
  adapter emulation (`LSEMULEN`) at the end.

  `LSWRRST` is the densest way the LIB Shell Command Reference documents:
  two pixels in each 16-bit word of the command FIFO. The others do not
  help here. `LSRLWRRST` sends one word per run of one colour, which only
  pays for long runs, not dithered photos. The bit map storage areas
  (`lscbm`, `lscpbmms`) copy within the board, so the pixels must cross
  the bus first anyway. What does matter is how the words are sent.
  Matrox's own library (`IOPUTBUF.ASM`) writes them to the FIFO back to
  back, with no spacing, and reads the FIFO count only when it may be full.
  PGCIMG does the same: it makes room for a whole row, then writes its
  words in one tight loop.

### What Matrox's Windows driver does on LIB Shell boards

Matrox's PG-Series Windows 3.1 display drivers (No. 1434-100, rev 1.00,
January 1993: `PGX1_8P.DRV` for 8-bit boards, `PGX1_4P.DRV` for 4-bit ones)
were examined by disassembly. They are built on Microsoft's Video Seven
sample driver. PGCIMG does not use what follows yet; it is recorded for
later work.

- **No hidden commands.** Every LIB Shell opcode the driver sends is in the
  Command Reference. Bit maps kept on the board use `LSCBM`, `LSSBM`, `LSFBM`
  (the raw pixels follow the opcode), `LSCPBMMS` and `LSRBM`. Screen copies
  use `KRHWCPSS`; colours and raster operations use `KRHWSFCOL`,
  `KRHWSBCOL`, `KRHWSTDEF` and `KRHWSBOP`. The cursor uses `KRGCEN`, `KRGCDI`
  and `KRGCFR`. `KRIOSSMODE` only sets how raster data is byte- and
  bit-swapped.
- **The board's window is 8 KB or more, not 1 KB.** The driver maps 12 KB
  from the board's segment. It finds the board by trying C600h, then every
  1 KB up to D000h, checking that the host interface's address register
  steps after a read. Its README tells users to keep memory managers off
  everything below C800h.
- **Colour pictures go straight into the frame buffer**, not through the
  command FIFO. The Command Reference describes this "4 Kbyte window" under
  `KRHWSDIRECT`, but leaves its registers to a board manual. The driver
  shows them (offsets from the board's segment):

  | Offset | What it is |
  | --- | --- |
  | 1000h–1FFFh | the 4 KB video memory window |
  | 3ACh (word) | PAGE: where the window starts in the frame buffer, in 256-byte units |
  | 3AEh (byte) | MODE: bit 6 clear enables the window |

  To use it, the driver sends `KRHWSDIRECT 10h` (8 bits a pixel, planes 0 to
  7), then `LSNOOP`, and waits for the command FIFO to empty. It also keeps
  the cursor disabled or frozen. For each row y it then writes y × 8 to PAGE,
  because a row is 2048 bytes on these boards, and writes the row's pixels
  at 1000h + x: single bytes, or words (two pixels each) at even addresses.
- **The command FIFO** is mapped over 64 words, 320h–39Fh. The driver writes
  up to 64 words at a time with `REP MOVSW`; Matrox's DOS library uses 56.
  It keeps its own count of free words. Only when that runs out does it
  read the FIFO count, through the host interface (GSP address 0018_0000h),
  until two reads agree.
- **What it would mean for PGCIMG.** Through the window, two pixels still
  cost one 16-bit write, the same as `LSWRRST`. The window would only save
  the LIB Shell's own work on the board, and PGCIMG's room checks. It would
  only help if the shell cannot keep up with the PC, which has yet to be
  measured. It also needs care:
  - The row size and PAGE units come from a driver written for
    1280 × 1024 boards. Other boards, such as the PG-641, may differ;
    `LSINQSYS` words 5 and 6 give the frame buffer's size.
  - 4-bit boards need another access mode.
  - MODE must be put back as it was found.

### Hardware notes

These come from testglobe's PGC driver and from pgc-gremlin's study of the IBM
PGC (see Credits).

- The IBM PGC's communication area is its own 8088's memory. Each host access
  stops that processor until the access ends. A fast PC that polled the
  board back to back would starve the command it was waiting for. So every
  wait in PGCIMG pauses between polls by reading port 61h, and timeouts count
  BIOS timer ticks, not loops. The waits therefore behave the same at
  4.77 MHz as on a fast 486.
- Host accesses must also not follow each other too closely. After each one,
  the board takes a few hundred nanoseconds to give the bus back to its 8088
  before it can hold it again. Its host logic (the U8 FPLA) judges an access
  only by the 8088's hold acknowledge. An access that arrives within that time
  can therefore be ended at once without reaching the board's RAM: the write
  is lost, or the read returns rubbish. An XT never makes two accesses that
  close together, but a 386 does. PGCIMG therefore makes ISA I/O cycles (reads
  of port 61h) before every access to the board: two of them, the fastest on a
  386 with an IBM PGC, where a port read takes 3.6 µs. The environment
  variable `PGCWAIT` (1 to 1000, for example `set PGCWAIT=16`) sets another
  number, which then stays as it is. Without it, the spacing rises by a
  quarter, up to 16, if one access fails twelve times in a row, and again
  every four failures after that; between tries, PGCIMG pauses longer each
  time, so that a moment when the board is busy can pass. After 256 writes
  with no further rise, the spacing goes back to 2. If accesses then fail
  again at once, the PC really needs more, and PGCIMG waits twice as long
  before going back again. (Up to 0.1.15 the spacing never went back, so on a
  386 with an IBM PGC it crept up during a picture and slowed it more and
  more; `PGCWAIT=2` cured that.)
- Some accesses fail on a fast PC at any spacing. On one 386 with an IBM
  PGC, about 1 write in 12 still failed at 64 port reads. Spacing beyond
  the best then only slows every access down. PGCIMG checks every access to
  a PGC so that the failures do not matter:
  - Every byte written must read back correctly twice, or it is written
    again, and every byte read must read the same three times in a row.
  - Once 2,048 writes in a row have stuck at the first try, one read-back
    and one port read of spacing are enough ("light checking"). The first
    write that fails, or a pointer that cannot be right, brings back full
    checking until the next 2,048. A board that never fails, such as a
    Matrox board or an IBM PGC in an XT, runs lightly checked almost all
    the time. (One port read stays, so that a failed read returns the port
    value rather than the byte just written.)
  - After a further 16,384 lightly checked writes with no failure, picture
    bytes are not read back at all. These are the pixels inside `IMAGEW`
    packets, which the board counts but does not interpret, so a lost one
    could only leave one wrong pixel, or one run of the wrong colour. Every
    other byte is still checked, and the first failure brings back full
    checking. A PC and board that do lose writes never get this far. These
    writes have no spacing before them either, since nothing is read back.
  - A read that fails returns what is left on the PC's data bus: FFh, or the
    value of the port 61h read just before it. A byte with one of those
    values may therefore not have come from the board, so it is checked
    again after a pause. For a command byte, that happens just before the
    byte is handed to the board. So does a byte that needed retrying, since
    the failed reads around it may have happened to return it. Replies and
    error codes are read with the same care.
  - PGCIMG keeps its own copy of every pointer it owns, and checks the ones
    the board owns. The board's command read pointer only moves forward,
    and never past what it was given. Believing a misread one would let new
    commands overwrite ones the board has not run yet, so a doubtful value
    counts as no progress. The board's reply pointer may not claim more
    replies than were asked for. A pointer read when the board is not
    moving it must read the same, a pause apart, twice (eight times for a
    doubtful value).
  - If a misread ever puts one of PGCIMG's read pointers just ahead of the
    board's write pointer, PGCIMG steps it back. The board would otherwise
    take its ring for full and wait for ever.
  - An error code outside 1 to 11 is a misread too, and is not counted.
  - The board type counts as IBM's whenever IBM's self-test results
    (A5 5A 55 AA at 3FBh) are there, so that a misread type does not send
    IBM's firmware commands meant for Matrox boards.
  - The IBM PGC's screen size is fixed at 640 × 480. Other boards are asked
    twice, since a wrong size would put the whole picture off the screen.
- `-v` reports the writes that had to be repeated ("bus retries"), the
  pointers misread, the final spacing, the share of writes checked lightly,
  and the time taken to read and send the picture, with how much of it was
  spent waiting for the board. Little waiting means PGCIMG, not the board,
  sets the pace. The time spent sending rows is shown too; the rest is reading
  and decoding the file. `-d` also shows each rise of the spacing, each change
  of checking, the first few failed writes with what came back, and the first
  errors the board reports, and measures how long a port read and a board read
  and write take ("bus timing"). To find the fastest spacing for a PC, try a
  few `PGCWAIT` values and compare the times. If retries are many at every
  spacing, the bus timing is the cause. Lowering the ISA bus clock to about
  8 MHz, adding wait states for 8-bit memory cycles, or turning off "fast" bus
  options in the BIOS setup may then help.
- If the board stops answering while its picture is on show, PGCIMG sets the
  cold restart flag. The board then starts afresh on the emulator display,
  so the PC's text comes back without a reboot, and PGCIMG says so. (A PC
  reset alone does not reset the PGC; switching off does.) The same happens
  if, at the end, the board does not take its last commands, or an IBM PGC
  does not go back to its text display: its display flags at 30Ch and 30Dh
  tell, and PGCIMG asks once more before restarting it. (Once, on a 386, an
  Esc left the picture on show with its colours already restored.)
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
- The board stretches every host bus cycle. If it is unreliable in a fast
  machine, try an 8 MHz ISA bus clock.
- A board that was just switched on, or reset by another program, is given
  time to finish its self-tests. PGCIMG then discards replies left unread by
  an earlier program, since a board whose reply buffer is full stops working.
- To count as found, the board must answer `COLOR 5Ah` and `FLAGRD 4` with
  5Ah, then `COLOR A5h` with A5h, so a stale reply cannot be mistaken for an
  answer. A board left in order answers at once.
- If it does not answer, PGCIMG sets the warm restart flag, which clears
  anything a previous program left running. On a PG-640A this also ends
  Self-test B, which otherwise keeps the board busy. If the board still does
  not answer, PGCIMG sets the cold restart flag once. The board then starts
  afresh as at power-up, which also frees one stuck in the middle of a
  command.
- PGCIMG does not restart a board that answers. The firmware acts on a
  restart flag at its next vertical interrupt, which resets its command
  buffer and abandons a display switch that is not finished. A restart
  arriving late, in the middle of PGCIMG's commands, would garble them. For
  the same reason, PGCIMG waits a few frames before returning to DOS, so
  that the switch back to the emulator display is complete.

### If PGCIMG seems to hang

Looking for a board that does not answer can take from a few seconds to about
a minute. If it takes more than two seconds, PGCIMG prints "waiting for the
board at C600:0000 (Esc gives up)...". It then says "no board found" or shows
the picture. Esc or Ctrl-C stops the search.

Once the picture is on show, PGCIMG waits for a key. If the screen stays on
the PC's text but PGCIMG does not return, press a key: it then restores the
board and returns to DOS.

To see where it stops, run it with `-d`, for example `pgcimg -d picture.bmp`.
It reports each step as it happens:

- the communication area's flags and the ROM signature;
- the warm restart, and whether the board answers in hex mode;
- the board type, display and screen size;
- the rows sent, and the final wait for the board.

On a PGC that is also the PC's only display, the text disappears when PGCIMG
switches to the picture. To keep all of it, send it to a file:
`pgcimg -d picture.bmp > pgclog.txt`. The messages still appear on the
screen as well. The file is saved to disk after each line, so it keeps
everything up to the point where PGCIMG stopped, even if the PC had to be
restarted.

To check, without PGCIMG, that the PC really reaches the board, use DEBUG:

```text
debug
-d c600:300 l10
-e c600:308 1
-d c600:308 l1
-e c600:308 0
-q
```

The byte at 308h (the error enable flag, which the board itself only reads)
must read back as 01. If it stays 00, the PC is not writing to the board: see
the shadowing note above.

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

PGCIMG uses no floating point. Loaded, it takes 66,144 bytes: 37.6 KB of code
and 28.5 KB of tables, other data and stack. With the 256-byte PSP and all
640 KB free, about 589 KB is left for picture buffers.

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
with the simulated boards described under [Testing](#testing). One pixel wider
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
  limit is about 11,400 pixels wide. For the largest legal MCU of 10 blocks,
  it is about 13,600.
- **Machines with less free memory.** DOS and drivers usually leave 550 to
  620 KB. With 560 KB free, a 4:4:0 JPEG fits up to about 14,300 pixels wide.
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

## Testing

The tests run on a PC host (Linux or similar) and live in `tests`:

| File | What it is |
| --- | --- |
| `run_tests.py` | Builds `pgcimg.c` with gcc against simulated boards, makes test pictures, shows them and compares the screens. |
| `simboard.c` | The simulated boards: IBM PGC (4-bit LUT), Matrox PG-640A and PG-1280 in PGC mode, LIB Shell boards with 8- and 4-bit DACs. |
| `ibmpgc.py` | Runs a DOS program on an emulated PC whose PGC runs IBM's own firmware. |

```bash
python3 tests/run_tests.py
```

The suite needs Python 3 with Pillow, and gcc. ImageMagick's `convert` is
optional; without it, the tests that need it are skipped.

It checks every BMP and PNG variant listed under Pictures; their screens must
match exactly. JPEG must match within the usual ±1 of IDCT rounding. It also
covers shrinking, cropping, grey scale, no dithering, the alternate
addresses, error messages and boards that do not answer. The simulated boards
check each command PGCIMG sends, and that every wait pauses between polls.
Everything is built and written in a temporary directory.

To also run a DOS build on IBM's firmware, install the unicorn CPU emulator
(`pip install unicorn`). Then give the tests the PGC ROMs and the program:

```bash
python3 tests/run_tests.py --roms pgc_roms --exe pgcimg.exe
```

The ROMs are IBM copyright and are not included: `6137323.u44` (CRC32
`f564f342`) and `6137322.u43` (`5e6cc82f`), the same as MAME's `pgc` set.
`.gitignore` keeps `pgc_roms/` and ROM files out of the repository.

`ibmpgc.py` emulates two CPUs, with pgc-gremlin's model of the PGC hardware:

- **The PC** runs in real mode with a minimal DOS, the BIOS timer and port
  61h, at 386 speed by default.
- **The PGC's 8088** runs the 1984 firmware and shares its 2 KB RAM with the
  PC at C6000h.

First, `--modes` checks the model itself against IBM's display memory test.
The PGC's 8088 writes pel 6 of a line in write modes 1, 2, 3, 5, 9 and 13, at
both MODE addresses (32000h and 32020h, plus twice the mode). Pels 4-7, 4-6,
6-7, 0-19, 0-7 and 4-19 must change. With the high or the low nibble write
disabled, 55h written over FFh must read back 5Fh or F5h.

The tests then run `pgcimg.exe` on it 24 times. Each run must also hand the board
exactly the command bytes PGCIMG meant, without writing over any it has not
run yet (the tool checks both), and the board must report no errors:

- **A normal run:** it must find the IBM PGC and draw exactly the expected
  screen, then restore the emulator display.
- **A fast PC (`--race 400`):** any access that starts within 400 ns of the
  previous one is cut short. No access may be cut short, and the screen must
  still be exact.
- **Two runs in a row (`--runs 2`):** the second, on the board as the first
  left it, must also succeed.
- **An XT-class PC (`--mips 0.4`):** the spacing must stay at 2, with no
  retries.
- **PCs that need more spacing (`--race 3000`, `--race 12000`):** accesses
  less than 3 or 12 µs apart are cut short. The spacing must rise from 2 to
  3, or to 14, and the screen must still be exact.
- **A busy board (`--flaky 3000 --burst 40`):** every so often, 40 accesses
  in a row fail. The spacing must go back to 2 after each rise.
- **A fifth of all accesses failing at random (`--fail 20`):** the screen
  must still be exact, the spacing must stay at 2, and no write may be
  checked lightly.
- **No failures:** light checking must start; with a longer picture, so
  must leaving picture bytes unread.
- **Failures that start later (`--fail-from`):** full checking must come
  back, and the screen must still be exact.
- **`PGCWAIT=8` (`--env`):** the spacing must stay at 8.
- **Esc while drawing (`--esc-after`):** the board must end on its text
  display, also with a tenth of accesses failing.
- **`-r`:** the board must restart and show its text display.
- **Output sent to a file (`--log`):** the `-d` messages must reach both the
  file and the screen.
- **Unreliable accesses (`--flaky 50`):** every 50th access is cut short
  anyway. The checked accesses must still give the exact screen.
- **Bursts of failures (`--flaky`, `--burst`, `--rubbish`):** runs of 4, 16
  and 32 accesses in a row are cut short. The failed reads return the last
  value on the bus, FFh, or a random byte. The screen must still be exact.
- **A board left in the middle of a command (`--stuck`):** it must recover.
- **A board with a full reply buffer (`--wedged`):** it must recover.
- **BIOS shadowing, reads stale (`--shadow ro`):** it must say that writes
  to the PGC's memory do not stick.
- **BIOS shadowing, writes lost (`--shadow rw`):** it must say "waiting for
  the board", then "no board found".

To run one case by hand, use the same tool:

```bash
python3 tests/ibmpgc.py --roms pgc_roms --emu --out screen.ppm pgcimg.exe -d picture.bmp
```

The OpenWatcom build of `pgcimg.c` compiles without warnings.

On real hardware, PGCIMG has so far been tried on a 386:

- **IBM PGC:** some accesses fail at any spacing, which is why every access
  is checked. With the checks, pictures show correctly, fastest at a
  spacing of 2 port reads.
- **Matrox PG-640A (PGC):** no failures. 78% of the writes are picture
  bytes sent without a read-back, and PGCIMG hardly ever waits for the
  board. Each write to it takes 43 µs, each read 17 µs. A 640 × 480 photo
  takes 24 s (35 s with 0.1.11), 19 s of it sending rows; about 12 s of
  that is the writes themselves, which no program can avoid.
- **Matrox PG-641 (LIB Shell):** pictures show correctly, and quickly.

Still to be confirmed:

- the other PGC-compatible Matrox boards, and Matrox's `LUTX` colours;
- the PG2-1281 and the other LIB Shell boards;
- an XT, where the spacing should never need to rise;
- the best spacing on other fast PCs.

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
