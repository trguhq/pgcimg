# Testing

The tests run on a PC host (Linux or similar) and live in `tests`:

| File | What it is |
| --- | --- |
| `run_tests.py` | Builds `pgcimg.c` with gcc against simulated boards, makes test pictures, shows them and compares the screens. |
| `simboard.c` | The simulated boards: IBM PGC (4-bit LUT), Matrox PG-640A and PG-1280 in PGC mode, the VMI Image Manager 1024 in both its modes, LIB Shell boards with 8- and 4-bit DACs, and the Verticom M-16, M-16E and M-256E. |
| `ibmpgc.py` | Runs a DOS program on an emulated PC whose PGC runs IBM's own firmware. |
| `verticom.py` | Runs a DOS program on an emulated PC whose Verticom board runs its own ROM on an emulated 68000. |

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

The simulated Verticom boards run no 68000 code: they carry out the
commands of PGCIMG's program (`m68k/vert.s`) and the ROM requests PGCIMG
uses, and check them byte by byte. The tests show palette, true-colour and
grey pictures on all three, and also cover:

- a mailbox of only 16 bytes, and a 68000 that sees only 32 of the PC's
  256 (PGCIMG must measure down until both agree);
- an M-256E that shows its graphics at the start, not its text emulation;
- a CGA or a VGA at BC000h and ports 3D8h and 3DAh, with or without a PGC:
  nothing must be found there, and the display memory must be put back;
- a board running `VERT.COM`, which PGCIMG must name;
- `pgcimg -d`'s test of the drawing engine on all three, whose log must
  show every position, pel, step and fill as the ROMs predict.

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

### The Verticom ROMs

To run the DOS build on the Verticom boards' own firmware, give the tests
the ROMs as well as the program:

```bash
python3 tests/run_tests.py --vroms verticom_roms --exe pgcimg.exe
```

`--roms` and `--vroms` can be given together. The ROMs are Verticom's and
are not included: `M-16-2.1-even.bin` and `M-16-2.1-odd.bin` (CRC32
`60873cb3`, `bf764b43`) for the M-16, and `M-16e-even.bin` and
`M-16e-odd.bin` (`1196cfa1`, `1dbddfb9`) for the M-16E, which also serves
as the M-256E with 8 bit planes. `.gitignore` keeps `verticom_roms/` and
these files out of the repository.

`verticom.py` runs the PC as `ibmpgc.py` does, with the BIOS's CGA mode
byte at 40:65, and the board's 68000 running its ROM from reset. The
mailbox, the two CGA port bits, the colour tables and the drawing engine
(position, pel port, fills, clip window) are modelled from the ROMs, so
the M-16's power-on self-tests all pass, and the emulated board finishes
them before the PC starts, as a real one does. The run fails if the 68000
stops, reads past the mailbox, or draws in a way that isn't modelled.

The tests show palette, true-colour and grey pictures on all three boards,
and on the M-16 and M-16E also two runs in a row and a 16-byte mailbox, and
on the M-16E and M-256E a board that shows its graphics at the start. Each
board also runs `pgcimg -d`, whose test of the drawing engine must log what
the ROMs predict and leave the picture exact. The screens must be exact,
and the M-16's power-on result must be 0.

To run one case by hand:

```bash
python3 tests/verticom.py --roms verticom_roms --board m16e --out screen.ppm pgcimg.exe -d picture.bmp
```

The 68000 runs on unicorn, which needs three workarounds, all in
`verticom.py`:

- **Stopping.** unicorn's own instruction count stops the 68000 in the
  middle of a block of code and loses its condition flags: the ROM's
  checksum then fails, and branches go astray. The 68000 is stopped only
  at the start of a block instead.
- **`RTE`.** unicorn leaves it to the caller, which pops the 68000's
  6-byte frame itself. (Its stack pointer must be set after the status
  register, or unicorn swaps in the other stack.)
- **`CLR`.** A real 68000 reads before it clears; unicorn only writes. The
  M-16's pel-stepping self-test counts on the read, which steps the pel
  port too, so the read is added there.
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

- the Verticom M-16E: 0.1.21 reached it through the mailbox at BC000h and
  the bits of 3D8h and 3DAh and drew in the right colours, but some bands
  of rows landed 64 lines low and the clear did nothing (see On a real
  M-16E under [Hardware](hardware.md)). A `pgcimg -d` log of 0.1.22's
  engine test should show why;
- the Verticom M-16 and M-256E: above all the PC's side on the M-16 (see
  Verticom M-series firmware under [Hardware](hardware.md), which has a
  DEBUG session to check it);
- the VMI Image Manager 1024;
- the other PGC-compatible Matrox boards, and Matrox's `LUTX` colours;
- the PG2-1281 and the other LIB Shell boards;
- an XT, where the spacing should never need to rise;
- the best spacing on other fast PCs.
