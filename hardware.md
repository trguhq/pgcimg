# Hardware notes

## IBM PGC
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
  - The IBM PGC's screen size is fixed at 640 × 480, and the VMI Image
    Manager 1024's comes from its type byte at 3FAh (see Driver analysis).
    Other boards are asked twice, since a wrong size would put the whole
    picture off the screen.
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

## Matrox Lib Shell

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

## Driver analysis

Other programs' drivers for these boards and boards like them, and the
Verticom M-series boards' own firmware, examined by disassembly. PGCIMG uses
the VMI Image Manager 1024's type byte and its `LUTX` colours (see the end
of the Image Manager notes), and for the Verticom M-series, the handshake
of AutoCAD's driver and what the ROMs show of the boards (see
[PGCIMG's program](#pgcimgs-program)).
(Matrox's Windows 3.1 drivers for the PG Series 1 boards are covered under
Matrox Lib Shell above.)

### AutoCAD Release 10

AutoCAD Release 10 (1989) came with display drivers for four boards like the
PGC: `DSPGC.DRV`, `DS1024.DRV`, `DSVRTH.DRV` and `DSVERT.DRV`. These notes
record how each driver reaches its board and every command it sends.

None of the drivers reads anything back from its board except to find it or
to wait for it: no replies, errors, pixels or colours. None of them looks
for an option ROM or calls the BIOS to reach the board.

| Boards | Where the PC reaches the board | How a command is handed over | Commands |
| --- | --- | --- | --- |
| IBM PGC, HP 82960, Matrox PG-640 | C6000h, 1 KB; no I/O ports | IBM's command ring, with pointers at 300h and 301h | IBM hex mode |
| VMI Image Manager 1024 | C6000h or C6400h, 1 KB; no I/O ports | always written at offset 0, with a count at 331h | IBM hex mode with 2-byte coordinates, plus VMI's own |
| Verticom H16, H256 | C6000h, 4 KB; no I/O ports | written at offset 0; a busy bit at FB0h, a request bit at FBFh | Verticom's own |
| Verticom M16, M256 | BC000h, and CGA ports 3D8h and 3DAh | written at BC000h; a busy bit in 3DAh, a request bit in 3D8h | Verticom's own, as for the H-series |

#### IBM PGC, HP 82960 and Matrox PG-640 (`DSPGC.DRV`)

One driver serves all three boards, and nothing in it tells them apart: each
board gets the same bytes. So the HP 82960 and the PG-640 take IBM's hex
commands through the same communication area.

- **The communication area is C600:0000, always.** The driver doesn't search
  for it, and doesn't check that a board is there. It uses only the command
  ring (0–FFh) and its two pointers: the write pointer at 300h and the read
  pointer at 301h. It never reads the reply or error rings, never reads
  302h–303h, and writes nothing else in the area.
- **Sending.** The driver reads 300h and 301h together. The free space is
  (read − write) mod 256, or 256 when they are equal; the ring is full when
  read = write + 1. It waits until the free space is greater than the
  length of the command, so a whole command goes in at once and one byte
  always stays empty. It copies the command into the ring (in two pieces if
  it wraps past FFh), then writes the new write pointer to 300h.
- **Start.** `CX ` in ASCII switches the board to hex mode. Then come
  `RESETF`, `LUT` for all 256 entries, `CLEARS`, the screen's areas
  (`VWPORT`, `AREAPT`, `FLOOD`), `WINDOW 0 639 0 479` and `DISPLA 0`. Its
  exit, presumably, is `CLEARS 0` and `DISPLA 1`.
- **Coordinates.** `WINDOW 0 639 0 479` makes one unit one pel, with y up
  from the bottom of the screen. The board's own power-up window puts 0,0 at
  the middle of the screen instead (−320 to 319 by −240 to 239). A 4-byte
  coordinate is a 16-bit integer, then a 16-bit fraction, each low byte
  first: `64 00 00 00` is 100, `00 00 64 00` is 0.0015. Both were checked
  on the emulated board with IBM's firmware (`tests/ibmpgc.py`). The driver
  sends each coordinate as a 32-bit integer, so its high word lands in the
  fraction. That word is 0, because all the coordinates it sends are 0 or
  more.
- **Colours.** The driver loads AutoCAD's palette at 4 bits a primary:
  0 black, 1 red, 2 yellow, 3 green, 4 cyan, 5 blue, 6 magenta, 7 to 9
  white; 10 to 249 are 24 hues, each in 5 brightnesses at full and half
  saturation; 250 to 255 are greys from 5 to 15 in steps of 2.

Every command the driver sends, all in hex mode except the first:

| Opcode | Name | Parameters | Purpose |
| --- | --- | --- | --- |
| `43 58 20` | `CX` (ASCII) | – | switch to hex mode, at the start |
| 04 | `RESETF` | – | at the start |
| 06 | `COLOR` | colour (1 byte) | the drawing colour |
| 07 | `FLOOD` | colour (1 byte) | fill the current viewport: clearing the drawing area, menu or status line |
| 08 | `POINT` | – | one pel at the current point, with `LINFUN 1` |
| 0F | `CLEARS` | colour (1 byte) | clear the screen |
| 10 | `MOVE` | x, y (4 bytes each) | set the current point |
| 28 | `DRAW` | x, y (4 bytes each) | line from the current point |
| 35 | `RECTR` | width, height (4 bytes each) | filled box from the current point (with `PRMFIL 1`): the 72 × 12 menu highlight, drawn with `LINFUN 1` |
| 80 | `TEXT` | a string in `"` quotes | menu and status text, 8 pels a character. A `"` in the text is sent as `80 27 22 27` |
| B2 | `VWPORT` | x1, x2, y1, y2 (2 bytes each) | select the drawing area, the menu, the status line or the whole screen |
| B3 | `WINDOW` | x1, x2, y1, y2 (4 bytes each) | 0 639 0 479, once |
| D0 | `DISPLA` | 0 or 1 (1 byte) | 0 shows the PGC's picture (AutoCAD's graphics screen), 1 the CGA emulator (its text screen) |
| E7 | `AREAPT` | 32 bytes | the fill pattern, always solid (all FFh) |
| E9 | `PRMFIL` | 0 or 1 (1 byte) | 1 around `RECTR`, then 0 |
| EA | `LINPAT` | pattern (2 bytes) | FFFFh solid; CCCCh or 3333h for highlighted (dashed) lines |
| EB | `LINFUN` | 0 or 1 (1 byte) | 0 for drawing; 1 for rubber-band lines, cursor pels and the menu highlight |
| EE | `LUT` | index, red, green, blue (1 byte each; red, green and blue 0–15) | AutoCAD's 256 colours |

`LINFUN 1` must be XOR, since AutoCAD erases rubber-band lines by drawing
them again. The emulated board doesn't reproduce it yet: there, `LINFUN 1`
pels come out as colour 7 whatever was under them.

#### VMI Image Manager 1024 (`DS1024.DRV`)

The Image Manager takes IBM's hex-mode commands at C6000h, but they reach it
another way, and it has commands and screen sizes of its own.

- **Finding the board.** The driver writes 0Ah to C600:03DBh and reads it
  back, then does the same with A0h. If either fails, it tries C640:03DBh.
  It then reads the type byte at 3FAh: 02h is the 1024 × 800 mode, 06h the
  640 × 480 mode. Anything else, or no RAM at either address, gives "VMI
  IMAGE MANAGER not present". The rest of these notes give offsets from
  whichever of the two addresses was found.
- **Start.** It writes FFh to 307h (IBM's warm restart flag) and waits for
  the board to set it back to 0. It then writes 01h to 330h. What 330h does
  is unknown; it is probably what makes the board take commands as
  described next.
- **Sending commands.** The driver never writes a write pointer. It reads
  the byte at 331h, the number of bytes still waiting, and takes FFh minus
  that as the free space. It writes as much of the command as fits at
  offset 0, and the next piece of a long command at offset 0 again, reading
  331h before each piece. So offsets 0–FEh seem to act as the input of a
  255-byte queue.
- **IBM's ring pointers are still there.** Before moving the hardware
  cursor, the driver waits until 300h and 301h are equal. Whether the board
  also takes commands through IBM's ring, as PGCIMG sends them, with 330h
  left at 0, the driver doesn't show.
- **Numbers are 2 bytes**, low byte first, even for `MOVE`, `DRAW`, `RECT`,
  `RECTR`, `POLY` and `WINDOW`, where the IBM PGC takes 4. Something in the
  start sequence may select that (`E4 01` or `4E`, perhaps). Coordinates
  are pels, with y up from the bottom of the screen.
- **Screens.** With one screen, `DISPLA 1` shows AutoCAD's text screen
  (the board's CGA emulation) and `DISPLA 0` the graphics. With two,
  `DISPLA 0` is sent once, at the start. Its exit, presumably, is just
  `CLEARS 0`.
- **Colours.** 256, from 8 bits a primary, loaded with `E6`, which is
  Matrox's `LUTX`.

The start sequence is `CX `, `RESETF`, `CLEARS 0`, 256 × `E6`, `E4 01`,
`4E`, `TSIZE`, `B4 2`, `CLEARS` with the background colour, the screen's
areas, then `DISPLA 0`. Every command the driver sends (VMI's own are marked
"VMI"):

| Opcode | Name | Parameters | Purpose |
| --- | --- | --- | --- |
| `43 58 20` | `CX` (ASCII) | – | switch to hex mode, at the start |
| 04 | `RESETF` | – | at the start |
| 05 | `WAIT` | n (2 bytes) | `WAIT 1`, then `WAIT 0`, after each change to the cursor |
| 06 | `COLOR` | colour (1 byte, 0–255) | the drawing colour |
| 07 | `FLOOD` | colour (1 byte) | fill the current viewport: clearing the drawing area, menu or prompt lines |
| 08 | `POINT` | – | one pel at the current point |
| 0F | `CLEARS` | colour (1 byte) | clear the screen |
| 10 | `MOVE` | x, y (2 bytes each) | set the current point |
| 1D | VMI | x, y (2 bytes each) | move the hardware cursor (crosshairs) |
| 28 | `DRAW` | x, y (2 bytes each) | line from the current point |
| 30 | `POLY` | n (1 byte), then n × x, y (2 bytes each) | polygon, filled with `PRMFIL 1` |
| 34 | `RECT` | x, y (2 bytes each) | rectangle from the current point to the opposite corner |
| 35 | `RECTR` | width, height (2 bytes each) | rectangle from the current point: the menu highlight, with `LINFUN 1` |
| 4E | VMI | width, height (2 bytes each), then 08h and 01h (1 byte each) | at the start, with 1024 × 800 or 640 × 480. Unknown: perhaps the screen format, with 8 bits a pel |
| 6C | VMI | 0 or 1 (1 byte) | 1 on entering the drawing area, 0 on leaving it, after the cursor is turned off. Unknown |
| 81 | `TSIZE` | size (2 bytes) | at the start: 12 at 1024 × 800, 8 at 640 × 480 |
| 88 | VMI | n (1 byte, at most 85), then n characters | text at the current point, in the current colour. The driver turns `"` into `'` first |
| B2 | `VWPORT` | x1, x2, y1, y2 (2 bytes each) | select the drawing area, menu, prompt lines, status line or whole screen |
| B3 | `WINDOW` | x1, x2, y1, y2 (2 bytes each) | the units for that area: pels, except while zoomed |
| B4 | VMI | n (1 byte, always 2), then x1, x2, y1, y2 (2 bytes each) | defines window n: the drawing area, and for AutoCAD's hardware zoom an area around the cursor. Perhaps the area the board shows enlarged |
| D0 | `DISPLA` | 0 or 1 (1 byte) | 0 shows the graphics, 1 the CGA emulation |
| E2 | VMI | 0; or 1, then width, height (2 bytes each); or 2, then 1 byte | the hardware cursor: off, or crosshairs (the driver gives twice the viewport's size, so they span the screen). 2 is never sent |
| E4 | VMI | 1 (1 byte) | at the start. Unknown |
| E6 | (Matrox `LUTX`) | index, red, green, blue (1 byte each) | AutoCAD's 256 colours, at 8 bits a primary |
| E7 | `AREAPT` | 32 bytes | the fill pattern: solid, or for highlighted fills a checker (two rows of CCCCh, then two of 3333h, in turn) |
| E9 | `PRMFIL` | 0 or 1 (1 byte) | filled shapes (1) or outlines (0) |
| EA | `LINPAT` | pattern (2 bytes) | FFFFh solid; 3333h for highlighted lines |
| EB | `LINFUN` | 0 or 1 (1 byte) | 0 for drawing; 1 (XOR, presumably) for rubber-band lines, blips and the menu highlight |

**What PGCIMG takes from this** (from 0.1.20). PGCIMG drives the Image
Manager like any other PGC-compatible board: through IBM's command ring,
with 330h left as it is, and reading IBM's reply ring for `FLAGRD` and
`LUTSAV`. From the driver it takes only the type byte and `LUTX`. A board
that is neither IBM's (no self-test results at 3FBh) nor Matrox's (no
answer to `FLAGRD 30`), and has 2 or 6 at 3FAh, counts as an Image
Manager. It gets `LUTX` colours at 8 bits a primary, and the screen size
its type byte gives, instead of being asked with `FLAGRD 21`. No command PGCIMG sends
has a 4-byte coordinate (`IMAGEW`'s row and columns are 2 bytes on every
board), so the Image Manager's 2-byte coordinates make no difference.
Whether the board takes commands through IBM's ring and answers through
IBM's reply ring, as PGCIMG needs, is still unknown: if it doesn't, PGCIMG
doesn't find it.

#### Verticom H-series: H16 and H256 (`DSVRTH.DRV`)

The H-series is not a PGC at this level, although it sits at C6000h too. It
has a window of another size and layout, no rings, a different handshake
and different commands. A PGC command written at C6000h would just lie in
its command buffer, because nothing tells the board it is there.

- **The window is C600:0000–0FFF (4 KB), always.** The driver uses no I/O
  ports.

  | Offset | What it is |
  | --- | --- |
  | 000h–EFFh | the command buffer, written only. Each command is written from offset 0, up to 3,840 bytes |
  | FB0h, bit 4 | the board's busy/acknowledge flag, read only |
  | FBFh, bit 6 | "command ready", from the PC. The driver sets and clears only this bit and keeps the others |

- **Sending a command** (one command at a time):
  1. Wait until bit 4 of FB0h is 0.
  2. Copy the command to offset 0, opcode first. No length is written, so
     the board must know each command's length from its opcode and counts.
  3. Set bit 6 of FBFh.
  4. Wait until bit 4 of FB0h is 1.
  5. Clear bit 6 of FBFh.

  There are no timeouts, and the driver doesn't look for the board. With
  no board, FB0h reads FFh and the driver waits for ever at step 1.
- **The screen is 1024 × 768,** with y up from the bottom. The board's
  memory is larger: AutoCAD keeps copies of parts of the screen to the right
  of it (x from 1080) and from x = 4096 (1000h) on, perhaps a second page,
  with command `83`.
- **H16 or H256.** Only the number of colours differs: 16 or 256. The
  driver takes the model from the user's answer.
- **One screen or two.** The commands are the same either way. With the
  board as the PC's only display, `40` and `41` switch its monitor between
  its emulation of the PC's text screen and the graphics.

#### Verticom M-series: M16 and M256 (`DSVERT.DRV`)

The M-series has the H-series' commands, but takes them through BC000h and
two spare bits of the CGA that it emulates. The driver never touches
C6000h. (So the RAM that `pgcimg -d` found at C6000h on an M-16 and an
M-16E plays no part in this interface.) What the boards' own ROMs do with
these commands is under [Verticom M-series firmware](#verticom-m-series-firmware)
below: most of them are carried out by a program the PC loads into the
board first, not by the ROM.

- **The interface:**

  | Where | What it is |
  | --- | --- |
  | BC00:0000 (BC000h) | the command mailbox, written only, up to 192 bytes a command. On a real CGA this is a mirror of B8000h |
  | port 3D8h, bit 6 (CGA mode control) | "command ready", from the PC. The other bits come from the BIOS's copy of the register (byte 40:65), so the CGA mode is kept |
  | port 3DAh, bit 4 (CGA status) | the board's busy/acknowledge flag |

  A real CGA leaves both bits unused. The driver uses no other ports or
  memory.
- **Sending a command** works as on the H-series: wait until bit 4 of 3DAh
  is 0; copy the command to BC000h; write 3D8h with bit 6 set; wait until
  bit 4 of 3DAh is 1; write 3D8h with bit 6 clear. There are no timeouts,
  and the driver doesn't look for the board. It asks "You must have an M16
  or M256 installed. Is it an M16".
- **The screen is 640 × 480,** with y up from the bottom.
- **M16 or M256.** An M16 has colours 0 to 15 and an M256 0 to 255, from
  4,096 (4 bits a primary). The commands are the same; the driver loads all
  256 of AutoCAD's colours at the start on an M256, and takes the model from
  the user's answer.
- **One screen or two.** As on the H-series.

#### Verticom commands

Both Verticom drivers send these commands; the few that only one of them
sends are marked H or M. Numbers are 2 bytes, low byte first, unless marked.
Coordinates are pels from the bottom left of the screen.

| Opcode | Parameters | Purpose |
| --- | --- | --- |
| 31 | 03 (1 byte) | M: the first command at the start. On the M-16E it starts the program loaded into the board (see [Verticom M-series firmware](#verticom-m-series-firmware)); with 04 it would also reload the text screen's colours |
| 37 | 03 (1 byte) | H: the same, in place of `31 03`. (The M-16E's ROM treats `37` exactly as `31`) |
| 40 | – | show the board's emulation of the PC's text screen (AutoCAD's text screen) |
| 41 | – | show the graphics, at the start and for AutoCAD's graphics screen |
| 44 | colour (1 byte) | at the start, with the text background colour (M: also with 0 elsewhere). Unknown: perhaps the border colour, or clear the screen |
| 60 | x, y | move to x, y |
| 62 | x, y | one pel at x, y (with `9C 07`) |
| 64 | x, y | line from the current point to x, y, which becomes the current point |
| 68 | x, y | filled rectangle from the current point to x, y. The drivers also clear the screen with it |
| 69 | width, height | M: filled rectangle from the current point, by size: the menu highlight |
| 6C | k (1 byte), then x, y for each corner | filled polygon, after a `60` to its first corner; k is the number of corners after the first. One that doesn't fit in 192 bytes goes as more `6C k` packets with the same k, split anywhere, even between an x and its y |
| 7C | n (1 byte), then n characters | text at the text position |
| 83 | x1, y1, x2, y2, x, y, 1, then 00 (1 byte) | H: copy the rectangle x1,y1–x2,y2 to x,y, within the board's memory. AutoCAD saves and restores parts of the screen with it, off the screen. The last word is perhaps the copy mode |
| 84 | x, y | the text position: bottom left of an 8 × 16 cell |
| 90 | 00, 10h, 00, s, 00, background, colour (1 byte each) | the text set-up, at the start only. s is 0, or 2 for the H-series' large menu text (16 pels a character). Perhaps 10h is the cell height |
| 92 | i (1 byte), red, green, blue (2 bytes each, 0–1000) | set colour i. The board must scale 0–1000 to its 4 bits a primary |
| 96 | 01, 00, background, colour, s (1 byte each) | line colour. s is 1 for AutoCAD's highlighted lines (dashed, presumably), 0 otherwise. `01 00` may be the line width |
| 98 | background, colour, p (1 byte each) | fill colour. p is 8 for highlighted fills (a pattern, presumably), 0 for solid |
| 9C | m (1 byte) | 07 before rubber-band lines, cursor pels and highlights, 04 after: so 07 is XOR, 04 replace |

### Verticom M-series firmware

The 68000 firmware of two Verticom M-series boards, read from dumps of their
ROMs (on each board, a pair of 16 KB EPROMs: one holds the even bytes, the
other the odd): an M-16 whose ROMs are labelled 2.1, and an M-16E. Neither
ROM has a version string or a copyright notice. Addresses in this section
are the 68000's own, not the PC's, unless they say otherwise.

In short:

- **Neither ROM draws on its own.** Each runs the board's side of the host
  interface and the emulation of the PC's text screen, and holds a library:
  drawing routines, fonts, a stroke font, floating point. (Every routine of
  both ROMs is listed in [Verticom ROM routines](verticom-routines.md).)
  Verticom's drawing
  commands, the ones AutoCAD sends, belong to a program that the PC loads
  into the board first. The M-16's ROM names it: "Please insure that
  VERT.COM is included in your CONFIG.SYS file". Version 2.1 never shows
  that message, since the call that would draw it has been replaced by
  three `NOP`s.
- **Both ROMs load and run a program from the PC.** Anything can be loaded
  that way, so a program other than VERT.COM can drive either board.
  PGCIMG does: see [PGCIMG's program](#pgcimgs-program).
- **The boards have no jumpers or DIP switches,** and the ROMs read no
  other settings. Neither ROM emulates the PGC either: see
  [Switches, jumpers and PGC compatibility](#switches-jumpers-and-pgc-compatibility).
- **The two boards differ more than their names suggest.** Their memory
  maps, display controllers, colour tables and host protocols all differ.
  Only the drawing engine is the same.

#### M-16 (ROM 2.1)

**Memory map:**

| Address | What it is |
| --- | --- |
| 00000h–07FFFh | ROM, 32 KB. Its bytes XOR to 0, which the ROM test checks |
| 10000h–17FFFh | RAM, 32 KB. 18000h–1FFFFh is tested too if it answers: room for a second 32 KB |
| 20000h | a colour for the colour table (a word, written only) |
| 40000h | written to tell the PC that a packet was taken or a reply is ready |
| 68001h–6801Fh | the mailbox: byte k at 68001h + 2k, on the odd addresses only |
| 80001h–8000Fh | a Signetics SCN2674 video display controller |
| 100001h–100015h | the colour unit: eleven 4-bit registers, on the odd addresses |
| 300000h–303FFFh | the drawing engine: position registers, a pel port and its registers |

The stack starts at 10200h and grows down; the ROM's variables follow it.

**Display.** The bitmap is 640 × 512, 4 bits a pel; the top 480 lines are
shown, and y = 0 is the top line. The SCN2674's registers are at 80001h + 2n
for its register n. The ROM loads it once, from the table at 3A08h:

- 32 "characters" of 20 pels a row, and 120 rows of 4 lines: 640 × 480;
- 44 characters a line (880 pel clocks) and 519 lines a frame, not
  interlaced. The pel clock is not in the ROM; about 27.4 MHz would give
  60 frames a second at 31.1 kHz.

Commands used: 00h (master reset), 10h (load the initialisation registers),
29h (display on), 2Bh followed by 22h when the display is set up, and 9Fh
(all its interrupts off). The ROM never turns the 2674's interrupts on and
never scrolls with it, and parks its cursor at 3FFh, off the screen.

**Colour table.** 16 entries from 4,096: wait until bit 0 of 100011h is 0,
write the colour to 20000h as 0RGB (4 bits a primary), then write the entry
number to 10000Bh. The default colours (39BEh, loaded at power-up):

| Entry | Colour | | Entry | Colour |
| --- | --- | --- | --- | --- |
| 0 | 000 black | | 8 | 6A6 grey-green |
| 1 | 00A blue | | 9 | 00F light blue |
| 2 | 0A0 green | | 10 | 0F0 light green |
| 3 | 0D8 cyan | | 11 | 0EB light cyan |
| 4 | A00 red | | 12 | F00 light red |
| 5 | A0A magenta | | 13 | F0F light magenta |
| 6 | 860 brown | | 14 | FF0 yellow |
| 7 | BEA light grey | | 15 | FFF white |

**Colour unit** (100001h–100015h; only the low 4 bits of each register
count, and the ROM often writes the same value in both halves of the byte):

| Register | What it does |
| --- | --- |
| 100001h | the background colour (the "off" colour of patterned lines) |
| 100003h | the drawing colour |
| 100005h | selects the function, together with the engine's mode at 303014h |
| 100007h | an operand for some functions (0 or 0Fh, or the drawing colour) |
| 100009h | set straight from a host command byte; unknown |
| 10000Bh | the colour table entry to load with the colour at 20000h |
| 10000Dh | the plane write mask |
| 10000Fh | the display enable mask: 0 while the board starts and tests, FFh once it is ready |
| 100011h | bit 0: a colour table write is still pending |
| 100013h | the logic function: 66h is XOR |
| 100015h | bit 0: a mode flag. Bits 1–3 can't be written, and nothing but the self-test reads them |

**Drawing engine** (the same on the M-16E):

- Pels are grouped five at a time: inside the engine, x is
  (x div 5) × 8 + x mod 5. A self-test checks that translation for all
  640 columns.
- Writing y to 301000h + 2x makes x, y the current position, in one write.
  300000h + 2x sets a second point the same way. Reading 300000h and
  300002h gives the current position.
- **The pel port.** A byte read or write at 302001h + 2(X + Y) reads or
  writes the pel at the current position (through the plane write mask),
  then steps the position: X is 0 (no step), 5 (left) or 15 (right); Y is
  0 (no step), 20 (up) or 60 (down).
- **Registers:**

  | Register | What it does |
  | --- | --- |
  | 303014h | the mode: 1000h plus an operation code. Bit 3 counts widths in groups of five pels |
  | 303028h | (count × 8) + operation, which starts the operation: 6 fills a rectangle, count lines high, going down; 2 draws count rows of an 8-bit pattern going up (a character); 1 or 3 draws a line, count pels long, to the right or the left. 0 stops |
  | 303050h | the width (400h + width) or the pattern (400h + 8 bits, bit 0 the leftmost pel); 800h is also used |
  | 303140h, 303280h, 303800h | a line's terms: the minor delta (+400h when y is the major axis), major − minor, and major / 2 |
  | 303002h, 303004h, 303008h, 30300Ah | the clip window: y maximum, y minimum, x minimum, x maximum (x in the engine's form) |
  | 303015h | status: bit 0 ready, bit 1 the position is outside the clip window, bit 2 it went further outside |

  Every operation waits until bit 0 of 303015h is 1, then writes 0 to
  303028h before setting up.

**Host interface:**

- **The mailbox** is 8-bit RAM on the odd addresses: byte k at 68001h + 2k,
  presumably BC000h + k on the PC. The ROM uses bytes 0 to 15 and writes
  its replies into them, so the PC can read the mailbox too.
- **Interrupt 254** means the PC has put a packet in the mailbox
  (presumably raised by bit 6 of the PC's 3D8h). The handler reads byte 0,
  which presumably clears the request, and wakes the main loop.
- **Writing 40000h** answers the PC (presumably as bit 4 of its 3DAh): after
  clearing byte 0 when a packet has been taken, and on its own when a reply
  is in the mailbox.
- Interrupts 252 and 255 go through pointers in RAM that only a loaded
  program changes. The ROM leaves them pointing to an `RTS`.

**Packets.** Each transfer is one packet. Byte 0 is a header:

| Bits | Meaning |
| --- | --- |
| 7 | the first packet of a command, or a request |
| 6 | the last packet (a command is complete, or loading ends) |
| 3–0 | the number of bytes after the header, 1 to 15 |

The ROM's own requests (header bit 7 set; byte 1 is the request):

| Bytes | What the ROM does |
| --- | --- |
| `BC`, a (3 bytes, low byte first), data | loads the data into RAM at a. Later packets without bit 7 carry more data, stored on from where the last ended; bit 6 ends loading. Every packet is acknowledged |
| `50` n | a self-test or a utility (below), with a reply |
| `05` hi lo c | draws character c in the text cell at offset hi:lo of the PC's text buffer (below) |
| `71` f | f other than 0 turns the y axis over for later drawing |
| `B7` | jumps to the loaded program, through the pointer at 1064Ah |

Any other request is acknowledged and ignored.

`50 n`:

| n | What it does | Error codes |
| --- | --- | --- |
| 0 | reports the power-on test's result | – |
| 1 | all the tests below | the first failure |
| 2 | the 68000's registers | 1 |
| 3 | the ROM's checksum, and the engine's x translation | 2, 3 |
| 4 | RAM, and the 640 × 512 bitmap | 5 (with the address), 6 (with x, then y) |
| 5 | the SCN2674's registers | 4 |
| 6 | the engine: the pel port's stepping, fills, the clip window | 7 (with which) |
| 7 | the colour unit's registers and the write mask | 8 (with which) |
| 8 | shows 15 bars of colour | – |
| 9 | echo: waits for another packet and writes the 16 bytes back. No reply | – |
| 10, 14 | draws text: byte 3 is the count, the characters follow | – |
| 11–13 | none: they index past the table, so the board crashes | – |
| 15 and above | reloads the default colours | – |

The reply is byte 0 = C0h + its length, then the error code (0 if all is
well). Codes 5 and 6 add 4 bytes, low byte first; codes 7 and 8 add one. At
power-up the board runs the tests for the 68000, the colour unit, the 2674,
the ROM, RAM, the engine and the bitmap, and keeps the result for `50 00`.

**The loaded program's command loop.** The ROM holds a command loop (4B8h)
and a dispatcher (646h) that nothing in the ROM calls. In a command's first
packet, byte 1 is the opcode, which selects a routine from a table at
10328h in RAM, and the parameters are kept from 1021Ah. The loaded program
must fill the table and point 1064Ah at the loop. The loop still hands `BC`
and `50` to the ROM, so the PC can always get back to it. Opcodes 50h–5Fh
reply, so they are acknowledged only after they have run.

This loop reads numbers high byte first, in packets of at most 15 bytes. So
AutoCAD's driver (192-byte commands, low byte first, no header) can't be
talking to it as it stands: VERT.COM must bring its own loop.

About 40 ROM routines read their parameters from 1021Ah like command
handlers, though nothing in the ROM calls them. The opcodes they would have
are set by the loaded table, so the guesses below are only guesses. The
table shows the main ones; [Verticom ROM routines](verticom-routines.md#commands)
lists them all.

| Routine | Parameters | What it does | Perhaps |
| --- | --- | --- | --- |
| 75FCh | x, y | moves to x, y | `60` |
| 751Ch | x, y | a point at x, y | `62` |
| 6C14h | x, y | a line from the current point, which moves to its end | `64` |
| 6CB4h | x, y | the same, with only the translation applied to x, y | `64` |
| 5114h | x, y | a filled rectangle from the current point | `68` |
| 688Ah | x1, y1, x2, y2, x3, y3, flags, n, colour | copies a rectangle | `83` |
| 6738h | m (1–12h) | the drawing mode: 4 replaces, 7 XORs | `9C` |
| 66C0h | i, w | a colour or attribute word | `96`, `98` |
| 70C2h | w, s (0–12), L, pattern | the line width and style; style 0 is solid | `96` |
| BEAh | i, –, r, g, b | one colour table entry: r, g and b, 4 bits each | `92` |
| C56h | –, then r, g, b … | colour table entries 0, 1, 2 … | |
| C2Eh | a, b | the colour unit's background (100001h) and drawing colour (100003h) | |
| C9Eh | a | the colour unit's 100009h | |
| CB0h | – | swaps the background and drawing colours | |
| 79E6h, 7A3Ah | 4 numbers | the window and the viewport | |
| 6C2h, 790h | points and radii | set up arcs, in floating point, but draw nothing | |
| 3374h | x, y | replies with the colour of the pel at x, y | |
| 332Ah, 334Ch | x | reply with x converted between pels and 0–32767 | |
| 33CAh | – | replies FFh if the last point or line was clipped | |
| 33B4h | – | replies 14h | |

**Text.** Request `05` draws one character into the bitmap: cell = the
offset / 2, which must be 0 to 1999 (80 × 25); x = 8 × (cell mod 80); the
cell's 16 lines start 40 lines from the top. It uses an 8 × 16 font of 128
characters (16 bytes each from 2439h, the bits mirrored: bit 0 is the
leftmost pel), in colour 7 on 0. Attributes are ignored, the top bit of the
character is dropped, and there is no cursor. The ROM sets the 2674 up for
the bitmap only and drives no other display hardware, so the M-16
presumably shows the PC's text this way, drawing each character as it
arrives. What sends these requests, the board's logic or a program on the
PC, the ROM can't show. A stroke
font (2C48h–32F3h) is there for the loaded program; nothing in the ROM uses
it.

#### M-16E

**Memory map:**

| Address | What it is |
| --- | --- |
| 000000h–007FFFh | ROM, 32 KB, empty from 4200h. 400h–405h are six bytes that opcode `B0` reports (all 0 in this one) |
| 020001h | written to acknowledge interrupt 252 |
| 040001h, 040005h, 040009h | the colour table (a VGA-style RAMDAC): the entry number, its data (red, green, blue, 6 bits each), the pel mask |
| 050001h | written 10h at power-up. Unknown |
| 060001h onward | the mailbox: byte k at 60001h + 2k. Byte 0 takes the opcode and returns the status |
| 0A0001h (written) | control: bit 0 shows the text emulation (1) or the graphics (0); bit 1 acknowledges interrupt 251; bit 4 is "busy" (presumably bit 4 of the PC's 3DAh) |
| 0A0001h, 0A0003h (read) | the register number and value the PC last wrote to its CRTC at 3D4h and 3D5h |
| 0A0005h (read) | bit 5: the PC's request (presumably bit 6 of its 3D8h). Bit 1: see below |
| 0C0001h, 0C0003h | a 6845-type CRTC for the text emulation: register number, value |
| 0E0001h, 0E0003h | a 6845-type CRTC for the graphics: register number, value |
| 100001h–100015h, 300000h–3030A0h | the colour unit and drawing engine, as on the M-16 |
| 200000h onward | RAM, sized at power-up in 128 KB steps. The stack starts at its top |

**Display.** The graphics CRTC is loaded once (19EEh): 44 characters of 20
pels a line (880 pel clocks), 32 of them shown; 128 rows of 4 lines plus 1,
513 lines a frame, 120 rows (480 lines) shown: 640 × 480. The board has 4 or
8 bit planes. The ROM tells them apart by writing 0 to a pel and reading it
back: 0 means 8 planes (an M-256E, pel mask FFh), anything else 4 (an
M-16E, pel mask 0Fh).

**Text.** The text emulation is the board's own hardware; the 68000 only
looks after its CRTC. When the PC writes its CRTC (interrupt 251), the ROM
passes the value on to the text CRTC, changed to suit a 400-line display on
the same monitor as the graphics:

| PC's CRTC register | What the board's text CRTC gets |
| --- | --- |
| R0 (horizontal total) | 36h if below 50h, else 6Dh |
| R1 (horizontal displayed) | 28h if below 35h, else 50h |
| R2 (horizontal sync) | 2Dh if below 40h, else 5Ah |
| R3 (sync widths) | 34h |
| R4 (vertical total) | 1Fh if below 30h, else 7Fh |
| R5 (vertical adjust) | 1 if bit 1 of A0005h is 1, else 4; the PC's value is ignored |
| R6 (vertical displayed) | the PC's value if below 50h, else 64h |
| R7 (vertical sync) | 1Bh if below 30h, else 6Fh |
| R9 (maximum scan line) | 3 if below 5, else 0Fh: 16 lines a text row, 4 a graphics row |
| R10, R11 (cursor) | the start and end lines doubled if below 8, blink bits kept |
| R8, R12–R17 | the PC's value |

(A register number of 12h would run off the end of the ROM's 18-entry table
of handlers, a latent bug.) The ROM never reads 3D8h or 3D9h and draws no
text itself, so the emulation's hardware must take those registers
directly. Its 16 colours go in colour table entries 00h, 10h, … F0h, shown
with the pel mask F0h. They are CGA's colours, slightly retuned: the greys
(7 and 8) and the cyans (3 and 11) are a little green. The text emulation is
shown at power-up.

**Host protocol.** The main loop:

1. waits until bit 5 of A0005h is 1, the PC's request;
2. sets the busy bit (bit 4 of A0001h);
3. carries out the opcode in mailbox byte 0, with its parameters from byte 1;
4. writes a status to byte 0: 00 for done, 05 for an opcode it doesn't
   know;
5. waits until the request bit is 0 again, then clears the busy bit.

That is exactly the handshake of AutoCAD's driver, if bit 5 of A0005h is
bit 6 of the PC's 3D8h and the busy bit is bit 4 of its 3DAh. The ROM's own
opcodes:

| Bytes | What the ROM does |
| --- | --- |
| `00` x p1 p2 p3 a (3 bytes) | keeps p1–p3 and a for the loaded program (x is ignored). Replies with the load address 200600h in bytes 1–3, low byte first, and the status at 200038h (0 after power-up) |
| `01` x n a (3 bytes, low byte first) d1 … dn | copies the n bytes (1 to 255) to address a (x is ignored). Writes no status |
| `31` m, or `37` m | if anything has been loaded: status 00; with m = 4, reloads the text colours; then jumps to the address stored at 200600h. If nothing has been loaded, status 05 |
| `40` | shows the text emulation (status 00) |
| `41` | shows the graphics, with the colours at 200052h (status 00) |
| `B0` | an inquiry. Replies in bytes 1–14: the model (1 for 16 colours, 3 for 256), 34h, 34h (ASCII "44", perhaps a version), the width 640 and the height 480 (2 bytes each, low byte first), the bits a pel (4 or 8), and the six bytes at ROM 400h. Status 00 |
| anything else | status 05 |

So the start of AutoCAD's driver, `31 03`, starts the loaded program: a
program loaded with `01` that begins with its own start address, at
200600h. `40` and `41` work without it; all the other commands are the
loaded program's.

**Interrupts.** 251: the PC wrote its CRTC (above). 252: presumably the
frame (vertical retrace) interrupt: a copy of the handler in RAM, with 512
bytes of `NOP`s that the loaded program can patch and a countdown that runs
while the graphics are shown. 254: a stub in RAM that only returns until
the loaded program replaces it. The others only return.

**Library.** For the loaded program; nothing in the ROM uses it:

- an 8 × 12 font of 256 characters at 1F40h, and an 8 × 16 font of 256
  characters at 2B40h–3B3Fh (80h–FFh first, then 00h–7Fh), both with the
  bits mirrored;
- the M-16's stroke font, at 3B52h–41FDh;
- floating point, with square root, powers, sine, cosine and tangent
  (constants at 1782h–17CDh): the same code as the M-16's;
- about 20 drawing routines: points, rectangles, clearing, the clip window,
  the colours (listed in [Verticom ROM routines](verticom-routines.md));
- a routine that builds a default 256-colour table.

Two slips show that the library was linked for another memory map: its
drawing routines write to 7ACh–7ADh and its floating point keeps error flags
at 1666h–1669h, both in ROM.

#### Switches, jumpers and PGC compatibility

- **The boards have no jumpers or DIP switches, and the ROMs read no
  other settings.** The PC-side addresses (BC000h, 3D8h, 3DAh, and whatever
  answers at C6000h) are therefore fixed.
- **The inputs the ROMs can't explain:**
  - on the M-16, bits 1–3 of 100015h, which the power-on test allows to be
    anything and nothing else reads;
  - on the M-16E, bit 1 of A0005h, which picks the text emulation's
    vertical adjust: 1 line or 4. With no jumpers or switches on the
    board, it may be something the PC sets, such as a bit of its 3D8h.
- **16 or 256 colours.** The M-16's ROM 2.1 is 4 bits a pel throughout:
  nothing in it selects 8. The M-16E's ROM finds the M-256E's extra planes
  by testing them, so it depends on what is fitted, not on a setting.
- **No PGC emulation in either ROM.** Neither has the PGC's command names,
  reads a PGC communication area (no ring pointers at 300h and 301h, no
  type byte at 3F8h) or answers in one. Their only command interpreters
  are Verticom's own. `pgcimg -d` found RAM at C6000h on both boards; the
  ROMs can't show whether that is the mailbox or something else. Since
  neither ROM has any PGC code, PGC compatibility, if Verticom offered it,
  could only have been a program loaded into the board, as VERT.COM is.

#### PGCIMG's program

PGCIMG drives all three boards with a 68000 program of its own,
`m68k/vert.s`, which it loads into the board through the ROM. It is built
twice from the one source, about 950 bytes for the M-16 and 1,130 for the
M-16E and M-256E, and both are compiled into `pgcimg.exe` from `vert68k.h`.
The program uses only what the ROMs show: the mailbox and handshake, the
colour tables, and the drawing engine's pel port, fill, clip window and
position read-back.

**The PC's side** is AutoCAD's handshake (see `DSVERT.DRV` above): write
the mailbox at BC000h, set bit 6 of 3D8h (keeping the BIOS's mode byte at
40:65 in the other bits), wait until bit 4 of 3DAh is 1, clear bit 6, wait
until bit 4 is 0; the reply is then in the mailbox. AutoCAD waits for
ever; PGCIMG gives up after 3 timer ticks (about 0.16 s) while it looks for
the board, and after 2 seconds once it has found it.

**Finding the board:**

1. Bit 4 of 3DAh must be 0.
2. PGCIMG saves the first 16 bytes at BC000h (on a real CGA they are its
   display memory) and sends the M-16's status request, `82 50 00`.
3. An M-16 answers with header C1h, C2h or C5h and its power-on result,
   0 to 8. The M-16E's ROM answers 05, an opcode it doesn't know; PGCIMG
   then sends `B0`, and the reply must give 640 × 480 and 4 bits a pel (an
   M-16E) or 8 (an M-256E).
4. Otherwise PGCIMG puts the 16 bytes back. If something changed byte 0
   all the same, it says that VERT.COM may be loaded: a board running
   Verticom's program no longer answers as its ROM does.

**Loading:**

- **M-16:** `BC` packets of up to 15 bytes load the program at 11000h;
  one more puts its start address at 1064Ah; `B7` starts it.
- **M-16E and M-256E:** `00` must answer 200600h, the load address; `01`
  packets load the program there; `31 03` starts it, as AutoCAD's driver
  starts VERT.COM's.

**The mailbox's size.** PGCIMG writes 256 bytes at BC000h and reads them
back, halving down to 16 until they all stick without repeating. The
program then echoes a command that fills what is left; if the 68000 saw
less than the PC did, PGCIMG halves the size until both agree.

**The program's commands** use the same handshake. On the M-16, byte 0 is
a header, 80h, and the command starts at byte 1; the program reads the
mailbox itself, so the header's count is not used. The program writes A5h
to byte 0 when it has finished.

| Bytes | What the program does |
| --- | --- |
| `C0` n d1 … dn | echo: replies with the sum of the n bytes and the sum of the running sums (bytes 1 and 2), what the board showed at first (byte 3: 3 the graphics, 4 the text emulation) and the bits a pel (byte 4) |
| `C1` i n, then r g b for each | n colours from entry i, 8 bits a primary. The M-16 keeps the top 4 bits of each, through 20000h and 10000Bh. The M-16E and M-256E keep 6, in the ROM's copy at 200052h, and load the RAMDAC at once if the graphics are shown |
| `C2` c | clears the screen to colour c with the engine's fill. It then reads back the pels at (0, 0), (639, 240) and (320, 479); if any is not c, it writes every pel instead. Byte 1 of the reply is 0, or 1 if it had to |
| `C3` n x y p1 … pn | n pels (1 to 255) from x, y (2 bytes each, low byte first; y = 0 is the top line) through the pel port, stepping right |
| `C4` n p1 … pn | n more pels, on from where the last ended |
| `C5` | shows the graphics, as the ROM's `41` does. The M-16 shows only the graphics, so there it does nothing |
| `C6` | goes back to the ROM's command loop |
| `C7` x y | sets the position. Reply: the position as the engine reads it back, X from 300000h (in its internal form, x div 5 × 8 + x mod 5) and Y from 300002h, 2 bytes each, low byte first, then the status at 303015h |
| `C8` n x y | reads n pels from x, y, stepping right. Reply: the pels |
| `C9` k n | n reads at 302001h + 2k, each of which steps the position (k = 15: x + 1; 5: x − 1; 60: y + 1; 20: y − 1). Reply as `C7` |
| `CA` c | writes c at the position, at 302001h, which doesn't step. Reply as `C7` |
| `CB` m w g f l c d | an engine operation from the position: mode m, width w and command g (2 bytes each, low byte first), colour unit function f and logic l, colour c; then d waits of about 0.1 s. Reply as `C7`, then (bytes 6 and 7) how many times bit 0 of 303015h read 0 before it read 1: FFFFh if it never did |
| `CC` c | clears the screen to colour c by writing every pel |
| anything else | handed to the ROM, as if the program weren't there, so `pgcimg` finds the board again next time |

`C7` to `CC` are for `pgcimg -d`'s test of the drawing engine (below).

At the start the program sets the engine up as the M-16E's ROM does at
power-on: plane write mask and display mask FFh, 100015h and 3030A0h 0,
the clip window the whole screen, then two reads of the pel port. Pels are
written with mode 1020h, colour unit function 0 and logic 88h, the same as
the ROMs' own pel writes. At the end PGCIMG sends `C6`, and on the
M-16E and M-256E, `40` if the text emulation was shown at first.

**The PC's side** comes from AutoCAD's driver, whose commands are the
M-16E ROM's, and a real M-16E answers it (below). For the M-16 it is an
assumption: its ROM takes a different format, answers by writing 40000h,
and is woken by interrupt 254, and PGCIMG takes these to be bit 4 of 3DAh
and bit 6 of 3D8h, as on the M-16E.

#### On a real M-16E

PGCIMG 0.1.21 found a real M-16E, loaded its program and drew a 640 × 480
8-bit BMP. The colours, and each row's pels, were right, but the rows were
not all on their own lines. The video shows this (it was the second run,
and the screen capture lost the bottom 20 lines or so):

- **Rows landed on the lines with bit 6 of y set.** PGCIMG sends a BMP's
  rows from the bottom up, each once. Rows 448–479, 320–383 and 192–255
  landed where they should. Rows 384–447 landed on 448–511, 256–319 on
  320–383, and 128–191 on 192–255, over the rows already there. So each
  of those 64-line bands was drawn twice, and lines 128–191, 256–319 and
  384–447 were never drawn. Rows 0–127 did not show up on lines 0–127 in
  the 2.5 s before the video ended, so where they went is not known.
- **The clear did nothing.** The screen kept what the first run had left:
  that run's picture, in the same bands, and between them stripes 2 lines
  light and 2 lines dark. The stripes look like what the video RAM held at
  power-on, so the ROM's own clear at start-up didn't take either.
- **The picture started about 42 pels in** from the left of the captured
  screen, and those 42 pels kept one colour on every line drawn.

PGCIMG 0.1.22's test of the drawing engine (below) shows why: **the board
is faulty.** Bit 6 of its drawing engine's bus is stuck at 1, so every
value the 68000 writes to the engine, and every value it reads from it,
has bit 6 set:

- **Every position set read back with bit 6 set,** in X and Y alike, for
  all 41 positions tried: (0, 0) as `64,64`, (0, 128) as `64,192`,
  (0, 384) as `64,448`, (1, 10) as `65,74` and (255, 10) as `472,74`
  (X 408 with bit 6 set). Positions that already had bit 6 set read back
  as they should.
- **Pels set at y and at y with bit 6 set landed on one pel:** of eight
  pels written 1 to 8 at (200, 64k + 7), the pairs from y = 135 up read
  back as `4 4 6 6 8 8`.
- **The four fills each ended after 22 reads of the busy bit,** far too
  soon for a whole screen, and the pels read back after them were not
  their colour. With bit 6 set in its mode, width and command, the engine
  is probably not doing what was asked.
- **Pels did not read back reliably** after they were written, and reads
  through the stepping ports did not step the position as they should.
  The fault on bit 6 doesn't explain these, so the board may have more
  than one.

So a position can only be set with bit 6 of X (bit 3 of x's 5-pel group)
and of y set. Writing on from there works, which is why each row's pels were right but rows landed
up to 64 lines low and up to 40 pels to the right. An emulated board with
that one fault gives the same position read-backs, value for value, and
the same picture as the video. The likely cause is an open connection on
that bit (an unconnected TTL input reads as 1), a poor socket contact or a
failed bus buffer. PGCIMG does not work around it.

What this board does show is that the PC's side is right on the M-16E:
PGCIMG found it, loaded and ran its program, and set its colours.

#### Testing the drawing engine

`pgcimg -d` on a Verticom board tests the drawing engine through PGCIMG's
program before it shows the picture, and logs what it finds. On a board
that works as the ROMs show, it reports:

- **The position, set at (0, y)** for 26 values of y from 0 to 511, then
  read back: each as `y:0,y`. Then at (x, 10) for 15 values of x: X is
  then x div 5 × 8 + x mod 5, so `5:8,10` and `639:1020,10`. A bit of y
  stuck at 1 would show here, if it is stuck in the engine's position.
- **Eight pels,** at (200, 64k + 7) for k = 0 to 7, written 1 to 8 and
  read back: `1 2 3 4 5 6 7 8`. Pels that land on one line read back the
  same number.
- **Bits of y and x:** for each bit b, a pel of 1 at (300, y0) and of 2 at
  (300, y0 xor 2^b), then both read back: `b:12`. `b:22` means the two
  land on one pel: bit b of y doesn't reach the bitmap. It is done from
  y0 = 0 and 351 (bit 6 clear and set), and the same for x from (0, 20) and
  (600, 20).
- **Steps** through the pel port: 64 steps of y + 1 from (0, 0), 64 of
  y − 1 from (0, 64), one of y − 1 from (0, 64), and 100 of x + 1 from
  (0, 0), each read back: `0,64; 0,0; 0,63; 160,0`.
- **Four fills** from (0, 0), and the pels at (0, 0), (639, 0), (320, 64),
  (320, 100), (100, 128), (5, 300), (600, 479) and (320, 240) after each:
  1. as the ROM clears, mode 1038h, width 480h, command F06h, function
     88h, colour 5, at once;
  2. the same with colour 6, after 10 waits, in case the engine takes a
     while to start;
  3. widths in pels instead of groups of 5: mode 1030h, width 680h
     (400h + 640), function 0, colour 9;
  4. as the first, without clipping (mode 0038h), colour 10.

  Each reports how many times the engine read busy before it was done
  (0 on the emulated board) and where it ended, (0, 479). Each should
  leave all eight pels its colour.
- **Every pel written** with colour 3 by `CC`, then the eight pels:
  `3 3 3 3 3 3 3 3`.

Then PGCIMG shows the picture as usual; if the fill doesn't clear the
screen, `-d` says that the program wrote every pel instead.
