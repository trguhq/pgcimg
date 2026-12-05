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

Other programs' drivers for these boards and boards like them, examined by
disassembly. PGCIMG uses only a little of it: the VMI Image Manager 1024's
type byte and its `LUTX` colours (see the end of the Image Manager notes).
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
doesn't find it. `pgcimg -d` shows the type byte at 3FAh and the bytes at
330h–331h.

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
M-16E plays no part in this interface.)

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
| 31 | 03 (1 byte) | M: the first command at the start. Unknown, perhaps a mode |
| 37 | 03 (1 byte) | H: the same, in place of `31 03` |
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
