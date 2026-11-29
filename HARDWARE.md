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
