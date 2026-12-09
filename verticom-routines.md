# Verticom M-series ROM routines

This page lists every routine in the 68000 firmware of two Verticom boards,
the M-16 (ROM 2.1) and the M-16E. The routines were read by disassembling
dumps of the boards' ROMs. [Verticom M-series firmware](hardware.md#verticom-m-series-firmware)
in the hardware notes describes the boards themselves: their memory maps,
host interfaces and displays. Nobody has run these routines on a board, so
everything here is read from the code; "probably" and "perhaps" mark what
is inferred.

## In short

- **Apart from one shared library, the two ROMs are different.** The
  library is the floating point and 11 drawing set-ups: the same code, at
  different addresses ([34 routines](#the-shared-library)).
  Everything else differs: the host protocol, the start-up, the self-tests
  and the display hardware.
- **The M-16's ROM holds a full set of drawing commands; the M-16E's
  doesn't.** The M-16 has 274 routines of its own. They include about
  40 [command handlers](#commands): lines, points, rectangles, polygons,
  arcs, fill patterns, line styles, drawing modes, block copies, a cursor
  with a rubber band, and a window and viewport with a transform matrix.
  Nothing in the ROM calls them. The program that the PC loads into the
  board decides which opcode runs which handler. The M-16E has
  [44 routines of its own](#m-16e). They cover the host interface,
  the emulation of the PC's text screen and small engine set-ups. Its
  drawing commands must all come from the loaded program.
- **The library has bugs, in both ROMs,** and so do the M-16's commands:
  see [Bugs and loose ends](#bugs-and-loose-ends).

## Conventions

- Addresses are the 68000's own, in hex. RAM is at 10000h–17FFFh on the
  M-16 and from 200000h on the M-16E.
- **Called from** gives the callers in the same ROM. "–" means that
  nothing in the ROM calls the routine. A program the PC loads could
  call it, directly or through its opcode table, or the routine is dead.
  "(command)" marks a routine that reads its parameters from 1021Ah, where
  the M-16's command loop leaves them, as a command handler would.
- **Waits, stops** means that the routine waits until the drawing engine is
  ready (bit 0 of 303015h), then stops it (0 to 303028h).
- **Mode base** is the engine mode kept in RAM: 10212h on the M-16, 200016h
  on the M-16E, normally 1000h. A routine adds an operation to it and
  writes the sum to 303014h.
- `:=` means "is set to"; [x] is the contents of address x.
- Floating-point numbers are IEEE single precision, passed on the 68000's
  stack under the return address. A routine pops its operands and pushes
  its result. Of two operands, B is the one pushed first and A the one on
  top.

## The shared library

The same code in both ROMs, apart from what the last sentence of a row
says. Rows give the M-16's RAM addresses; on the M-16E the mode base is
200016h.

The floating point keeps a status for the last result (0 OK, 1 underflow,
2 overflow, 3 invalid) and three sticky flags (invalid, overflow,
underflow), set to FFh and never read or cleared by the ROM. These are at
1064Eh–10651h on the M-16. On the M-16E they are at 1666h–1669h, which is
in its ROM, so they are lost: the M-16E's library was linked for another
memory map. Nothing outside the library calls the floating point on the
M-16E. On the M-16, the arcs, transforms and circles use it.

| M-16E | M-16 | Called from | Inputs | What it does |
| --- | --- | --- | --- | --- |
| 7AEh | 219Eh | – | a6 → 8 words: x2, y2, x, y, w, f, n, op | General engine start: waits for the engine, stops it, sets the second point (x2, y2) and the position (x, y), 303050h := w + f, then starts it with 303028h := n × 8 + op. |
| 7FAh | 21EAh | M-16: 3396h (3374h) | a6 → x, y (words), pel-port address (long); d7 | Without waiting for the engine: position (x, y), 303050h := 0; then, if the high word of d7 is 0, reads the pel at that pel-port address into d7, otherwise writes the low byte of d7 there. **Differs:** a read is ANDed with 0Fh on the M-16, with the pel mask [200042h] (0Fh or FFh) on the M-16E. |
| 832h | 2220h | – | a6 → 7 words: x, y2, y, w, f, n, op | As 7AEh/219Eh, with one x for both points. |
| 87Ah | 2268h | M-16: 6A46h, 6B2Eh | a6 → x1, y1, x2, y2; d0 = colour | Filled rectangle in colour d0: fill set-up (A20h/23C8h), position (x1, y1), 303050h := 400h + x2 − x1 + 1, 303028h := (y2 − y1 + 1) × 8 + 6 (rows going down). Waits for the fill to end, stops the engine and restores the drawing colour 100003h. Needs x1 ≤ x2 and y1 ≤ y2. **Differs:** the M-16E's copy also writes to 7ACh–7ADh, which are in its ROM. |
| 908h | 22D2h | M-16: 3B1Eh | d0 = colour | Clears the visible screen to d0: fill set-up with widths in 5-pel groups (mode base OR 8), position (0, 0), 128 groups (303050h := 480h) × 480 rows (303028h := F06h). Does not wait for the fill; lines 480–511 are left alone. **Differs:** as 87Ah. |
| 956h | 230Eh | M-16E: 1AD8h (1A1Ah); M-16: the self-tests (6 places), 337Eh | d7 = logic | Set-up for single pels through the pel port: waits, stops, 303050h := 0, mode base + 20h, logic 100013h := d7 (88h: a write stores the data; 0: it stores the drawing colour). **Differs:** the function 100005h is the mode's low byte (20h) on the M-16 but 0 on the M-16E, which works out an 8-plane value and then drops it. |
| 9A4h | 2346h | M-16: 4564h, 6B80h, 6BE4h, 6BF6h, 77B8h | d7: operand (low byte), logic (bits 16–23) | Set-up for mode base + 5 (block copies, XOR lines): waits, stops, 303050h := 0, function 100005h := 55h, operand 100007h, logic 100013h. Returns d7 with its halves swapped. |
| 9E6h | 2388h | M-16: 4296h, 48B2h, 6C0Ch | d7 = operand | Set-up for mode base + 1 (colour-expanding copies): waits, stops, 303050h := 0, function 11h, operand 100007h := d7. **Differs:** the M-16's also clears 100015h. |
| A20h | 23C8h | M-16E: 87Ah, 908h; M-16: 11D4h, 140Eh, 226Ch, 22E2h, 4216h, 4324h | – | Solid-fill set-up: waits, stops, 303050h := 0, mode base + 30h, logic 100013h := 0. **Differs** in the function 100005h: on the M-16 the mode's low byte (30h, or 38h with widths in groups); on the M-16E 0, or with widths in groups 88h on 4 planes and 08h on 8. |
| B84h | 2402h | M-16: 7D68h | – | Set-up for mode base + 2 (pattern rows): waits, stops, function 22h, logic 0; 303050h is left alone. **Differs:** the M-16E's also writes 10h to 50001h. |
| BF0h | 4762h | M-16E: C6Ah (C2Ah); M-16: 47F0h | M-16: a0 → 4 words; M-16E: the words at 200044h | Waits, stops the engine and loads its clip window: xmin (303008h), ymax (303002h), xmax (30300Ah), ymin (303004h), x in the engine's form. **Differs** only in where the words come from. |
| 11EEh | 1D26h | M-16: D84h, DF4h, 1C30h, 1C5Ch, 38B2h, 38E8h | d0 = signed long | Integer to float: pushes float(d0), normalised and rounded by the packing exit. d0 = 0 pushes 0 without touching the status. Returns through a0. |
| 122Ah | 1D62h | M-16: 8A8h, 9AAh, B60h, 3918h, 5790h, 7972h | a float (popped) | Float to integer, rounding toward 0: d0 := trunc(x), saturating at 7FFFFFFFh and 80000000h. |
| 1234h | 1D6Ch | the library | unpacked x: d0 exponent, d2 mantissa, a2 sign | The core of the two conversions to integer: d0 := the signed integer part, with C and X set if a fraction was dropped. An exponent of 9Eh or more saturates. |
| 1278h | 1DB0h | the library | a float (popped) | Float to integer, rounding down: as 122Ah/1D62h, then d0 − 1 if x < 0 and a fraction was dropped. x ≤ −2³¹ gives 7FFFFFFFh. |
| 128Eh | 1DC6h | – | a float | floor(x) as a float: clears the fraction bits and steps negative non-integers down by 1; abs(x) ≥ 2²³ is returned unchanged. Wrong for abs(x) < 1 (see [Bugs](#bugs-and-loose-ends)). |
| 12E0h | 1E18h | M-16: 366Ch, 3696h, 36ACh, 548Ch, 5494h, 56DCh; the library | floats B, A (popped) | Add: pushes B + A. Exponents more than 24 apart return the larger operand; denormals count as 0; rounding is half up. inf + −inf or a NaN gives NaN, and exact cancellation gives +0. To subtract, negate (1648h/2180h), then add. |
| 1382h | 1EBAh | M-16: 35F8h, 367Eh, 547Ah, 5486h, 56C8h, 56D6h; the library | floats B, A | Multiply: pushes A × B, from three MULU partial products (low × low dropped). 0 × inf gives NaN, and so, wrongly, does finite × inf when the infinity was pushed first. |
| 1408h | 1F40h | M-16: A6Ch, AFAh, 1A72h, 1BEEh | floats B, A | Divide A / B (the top one by the one below: push 1.0 last for 1/x): swaps the operands and joins 1416h/1F4Eh. |
| 1416h | 1F4Eh | M-16: 1BE6h, 7928h | floats B, A | Divide B / A. A = 0 gives +inf (the overflow exit); 0/0 and inf/inf give NaN; finite/inf gives 0 through the underflow exit. |
| 14B2h | 1FEAh | – | floats B, A (popped) | Compare B with A, the result in the condition codes only: V = unordered (a NaN, or both the same infinity), Z = equal, N = B < A. It subtracts with the add code, so values within about 2⁻²⁰ of each other compare equal. |
| 1532h | 206Ah | the return address 14B2h/1FEAh sets | B − A on the stack | The compare's tail, not a routine of its own: pops the difference and sets Z (zero or relatively tiny) or N (its sign), then returns to the compare's caller. |
| 1558h | 2090h | the library | two floats under two return addresses | Unpacks two operands: A into a2 (sign, 0 or −1), d0 (biased exponent) and d2 (mantissa, hidden 1 at bit 31); B into a3, d1 and d3. An exponent of 0 leaves the raw bits (zero or denormal). |
| 1596h | 20CEh | the library | one float under two return addresses | Unpacks one operand into a2, d0 and d2. Also holds the shared exits, which push the result and return through a0: pack (round, normalise; status 0), NaN (FFFFFFFFh; status 3), overflow (+inf, the sign lost; status 2), underflow (0; status 1), exact 0 (status 0). **Differs** only in where the status goes. |
| 1648h | 2180h | M-16: A60h, A84h, B1Ch, B3Ch, 3666h, 36A0h | a float at 4(a7) | Negates the float in place, unless it is 0 or a NaN. Plain `RTS`; the stack is unchanged. |
| 166Ah | 19ECh | – | float x on the stack; d0.w = n (signed) | xⁿ, by squaring and multiplying, then 1/result if n < 0. NaN gives NaN; ±inf gives NaN for n = 0, 0 for n < 0 and inf for n > 0; +0 gives +inf for n < 0, NaN for n = 0 and 0 for n > 0; otherwise n = 0 gives 1.0. Returns through a4. |
| 16FCh | 1A7Eh | M-16: 56E2h, 9A4h, B5Ah | float x | Square root: halves the exponent, takes a linear first guess, then 3 Newton steps with DIVU. x < 0 (−0 included) or NaN gives NaN, +inf gives +inf, +0 gives 0. |
| 17CEh | 1B50h | M-16: E1Ch (DF4h) | float x (radians) | cos(x): reduces x to r (quarter turns, −0.5 to 0.5) and quadrant q (1874h/1BF6h), takes a 5-term series for cos (even q) or sin (odd q), and negates the result for q = 1 and 2. |
| 1800h | 1B82h | M-16: E0Ch (DF4h) | float x (radians) | sin(x): the same, with the series swapped. |
| 1822h | 1BA4h | – | float x (radians) | tan(x) = r·Q(r²)/R(r²), 4 terms each, or −R/(r·Q) for odd q. The coefficients match tan(πr/2) to about 10⁻⁷. |
| 1874h | 1BF6h | the three trig routines | float x | Argument reduction: inf, NaN or abs(x) ≥ 65536 give NaN. Otherwise t = frac(abs(x)/2π), octant = floor(8t), q = (octant + 1)/2, r = (8t − 2q)/2. Leaves r and a flag long (the sign of x, q) on the stack. |
| 18F8h | 1C7Ah | the trig routines | float x; a6 → coefficients, highest first; d0 = count | Replaces x with P(x²), by Horner's rule. |
| 190Ch | 1C8Eh | – | as 18F8h/1C7Ah | As 18F8h/1C7Ah, but P(x). |
| 193Ch, 1984h | 1CBEh | the library | float x under two return addresses | Classifies the argument of a one-operand routine (V = NaN, C = ±inf, Z = +0, N = negative) and leaves x on the stack twice. The shared exits follow: +inf, NaN, 0, underflow 0 and 1.0. **Differs:** the M-16E keeps three of the exits apart, at 1984h. |

## M-16E

Its own routines, besides the shared library above. Its command opcodes
`00`, `01`, `31`, `37`, `40`, `41` and `B0` are described under
[M-16E](hardware.md#m-16e) in the hardware notes.

| Address | Called from | Inputs | What it does |
| --- | --- | --- | --- |
| 406h | reset vector | – | Power-up: sizes RAM in 128 KB steps from 200000h and puts the stack at its top ([200004h]); hardware set-up (1B2Eh); CGA colours (1CACh, 1CC4h); shows the text emulation; resets the flags and window (C72h); loads the graphics CRTC (19FCh); starts the engine, clears the screen and tests for 8 planes (1A1Ah); sets the model bytes 200008h–20000Bh (1 or 3, 34h, 34h, 4 or 8); falls into 4BAh. |
| 4BAh | 406h (falls in); PGCIMG's 68000 program (its command `C6`) | – | The command loop: waits for the PC's request (bit 5 of A0005h), sets the busy bit, and from 4C4h dispatches mailbox byte 0 with a0 at byte 1: `00`, `01`, `31`, `37` (only once something is loaded), `40`, `41`, `B0`; anything else gets status 05. Then back to 4BAh. |
| 5BAh | 4C4h | mailbox bytes 1–7 | Opcode `00`: keeps bytes 2–4 at 20003Ah–20003Ch and the 3-byte address in bytes 5–7 at 20003Eh (byte 1 ignored); replies 200600h in bytes 1–3 and status [200038h]. |
| 684h | 4C4h | mailbox bytes 1–5 and data | Opcode `01`: copies n (byte 2) bytes from byte 6 on to the address in bytes 3–5 (low byte first; byte 1 ignored); sets the "loaded" flag 200039h; no status. |
| 70Ch | 5BAh | d0, a0 | Writes the low 3 bytes of d0 to the mailbox at a0, low byte first, every other address. |
| 71Eh | 5BAh | a0 | Reads 3 mailbox bytes at a0 into d0, low byte first. |
| 736h | – | a0 | For a loaded program: answers status 05 (an unknown command), as the command loop does, waiting for the request to end. |
| 7AAh | all unused vectors | – | `RTE`. |
| A7Ch | – | – | XOR set-up: waits for the engine, stops it, mode base + 3, operand 100007h := 0, function 55h, logic 66h. |
| AB8h | C4Eh (C2Ah) | – | Set-up for fills in 5-pel groups: waits, stops, 303050h := 0, mode base + 38h, function 88h, logic 0. |
| AF4h | – | – | Waits, stops, mode base + 0Bh, function BBh. |
| B22h | – | – | Waits, stops, 100015h := 11h. (The M-16 does this in line.). |
| B3Ch | – | – | Waits, stops, 100015h := 0. |
| B54h | – | d1 | Waits, stops, drawing colour 100003h := d1. |
| B6Ch | – | – | Waits, stops, and returns the drawing colour 100003h in d1. |
| BC2h | C44h (C2Ah) | – | Waits, stops, and loads the full clip window: x 0–3FCh (0–639 in the engine's form), y 0–1FFh. |
| C2Ah | 1A1Ah | d0 colour | Clears the 640 × 480 screen to colour d0: the full clip window (BC2h), the fill set-up (AB8h), a 128-group by 480-line fill, then the window from 200044h (BF0h). Doesn't wait for the fill to end. |
| C72h | 406h | – | Clears the status byte 200038h, the batch and stride flags (200020h, 200021h), 200022h and the "loaded" flag 200039h; sets the window 200044h–20004Ah to x 0–639 (3FCh in the engine's form), y 0–511 (1FFh), and the screen size 20004Ch–20004Eh to 280h × 1DFh. |
| CC2h | 1D9Ah | 200052h, [200358h] | Loads the graphics colours into the RAMDAC with the pel mask at 0. On 4 planes: entries 0–15. On 8: entries 0, 10h, … F0h first, then, as [200358h] says, none more (0), all 256 (FFh) or only those marked changed by bit 7 of their red byte (1, which it clears). Clears [200358h] and restores the pel mask from [200042h]. |
| DBEh | interrupt 251 | A0001h, A0003h | The PC wrote its CRTC: pulses bit 1 of the control register, passes the register number to the text CRTC (C0001h) and jumps through the table at F7Ah to write the changed value (see the text emulation in the hardware notes). Two bugs: register 12h jumps through the first long of code after the table, and a number above 12h pops a register it never pushed and returns through a corrupt frame. |
| E08h | DBEh (R8, R12–R17) | d0 | Writes the PC's value to the text CRTC unchanged. |
| E16h | DBEh (R0) | d0 | Horizontal total: 36h below 50h, else 6Dh. |
| E3Ch | DBEh (R1) | d0 | Horizontal displayed: 28h below 35h, else 50h. |
| E62h | DBEh (R2) | d0 | Horizontal sync: 2Dh below 40h, else 5Ah. |
| E88h | DBEh (R3) | – | Sync widths: always 34h. |
| E96h | DBEh (R4) | d0 | Vertical total: 1Fh below 30h, else 7Fh. |
| EBCh | DBEh (R5) | A0005h bit 1 | Vertical adjust: 1 if bit 1 of A0005h is 1, else 4. |
| EE4h | DBEh (R6) | d0 | Vertical displayed: the PC's value below 50h, else 64h. |
| F08h | DBEh (R7) | d0 | Vertical sync: 1Bh below 30h, else 6Fh. |
| F2Eh | DBEh (R9) | d0 | Maximum scan line: 3 below 5, else 0Fh. |
| F54h | DBEh (R10, R11) | d0 | Cursor start or end: lines below 8 doubled, blink bits kept. |
| FC2h | copied to 20035Ah: interrupt 252 | – | Presumably the frame interrupt: acknowledges at 20001h, then 256 `NOP`s that a loaded program can patch, then while the graphics are shown counts [200354h] down and, at 0, sets bit 3 of [200352h] and reloads the count from [200356h]. |
| 19A4h | interrupt 253 | – | `RTE`. |
| 19A6h | – | – | Builds a default 256-colour table at 200052h: entries 0–254 step through 6 reds × 6 blues × 8 greens (red in steps of 12, blue 12, green 8, 6 bits each), cut off at 255 entries; entry 255 is white. The M-16's counterpart is 1848h, with 4 bits a primary. |
| 19FCh | 406h | – | Loads the graphics CRTC (E0001h, E0003h) with R0–R14 from 19EEh: one byte more than the table holds, so R14 gets 42h. |
| 1A1Ah | 406h | – | Starts the engine (mode 1020h, function 0, logic 88h, write and display masks FFh, clip window, position 0, 100015h = 0), sets the mode base 200016h = 1000h, makes RAMDAC entry 0 black, clears the screen (C2Ah), then writes 0 to a pel and reads it back: 0 means 8 planes (pel mask FFh at 200042h), anything else 4 (0Fh). |
| 1B2Eh | 406h | – | Hardware set-up: acknowledges 20001h, control register 03h, 10h to 50001h, copies the interrupt 252 code to 20035Ah and `JMP 7AAh` to 200030h (interrupt 254), mode 1000h, SR 2100h, colour 0. |
| 1B90h | 4C4h | – | Opcode `B0`: replies with the model, 34h, 34h, 640, 480, the bits a pel and the six bytes at ROM 400h; status 00. |
| 1CACh | 406h | – | Copies the 16 text colours (1C7Ch) to 200586h. |
| 1CC4h | 406h, 1D04h, 1E2Eh, 1EB8h | 200586h | Loads the 16 text colours into RAMDAC entries 00h, 10h, … F0h, with the pel mask 0 meanwhile and F0h after. |
| 1D04h | 4C4h | – | Opcode `40`: status 00; unless the text emulation is shown already: SR 2100h, [2005B6h] = 4, the text colours (1CC4h), and bit 0 of the control register set: shows the text emulation. |
| 1D9Ah | 4C4h | – | Opcode `41`: status 00; unless the graphics are shown already: [2005B6h] = 3, the graphics colours (CC2h), bit 0 of the control register cleared and SR 2000h: shows the graphics. |
| 1E2Eh | 4C4h | byte 1: m | Opcode `31`: status 00; with m = 4, reloads the text colours (1CC4h); then resets the stack to [200004h] and jumps to the address in the long at 200600h. |
| 1EB8h | 4C4h | byte 1: m | Opcode `37`: the same as `31`, a copy of its code. |

**Data in the M-16E's ROM:**

- 400h–405h: six bytes that `B0` sends at the end of its reply (all 0 in
  this ROM).
- F7Ah–FC1h: DBEh's table of 18 handlers.
- 1782h–17CDh: the floating point's constants: the series for cos, sin and
  tan, and 1/(2π).
- 19EEh–19FBh: the graphics CRTC's registers R0–R13.
- 1C7Ch–1CABh: the 16 text colours, 3 bytes each.
- 1F40h–2B3Fh: an 8 × 12 font of 256 characters, with the bits mirrored.
- 2B40h–3B3Fh: an 8 × 16 font of 256 characters, 80h–FFh first, with the
  bits mirrored.
- 3B52h–41FDh: the M-16's stroke font, byte for byte.

## M-16 (ROM 2.1)

### Commands

These routines read their parameters from 1021Ah as command handlers do.
The ROM's own requests (`BC`, `50`, `05`, `71`, `B7`) are described
under [M-16 (ROM 2.1)](hardware.md#m-16-rom-21) in the hardware notes.
The opcode that selects each handler is set by the loaded program's table,
so the last column only names the AutoCAD `DSVERT.DRV` command whose
parameters fit (see [Verticom commands](hardware.md#verticom-commands)).
It is a guess. Parameters are words, high byte first, unless they are
marked as bytes in the full table.

| Routine | Parameters | What it does | DSVERT, perhaps |
| --- | --- | --- | --- |
| 75FCh | x, y | move: translation only, 16-bit only | `60` |
| 751Ch | x, y | point | `62` |
| 6C14h | x, y | line from the current point, through the full transform | `64` |
| 6CB4h | x, y | the same, with translation only | `64` |
| 5114h | x, y | filled rectangle from the current point | `68` |
| 50FEh | x, y | rectangle outline from the current point |  |
| 5380h | – | fill the clip window |  |
| 4B6Eh | x, y | a vertex of an outline polygon |  |
| 4B7Ch | x, y | a vertex of a filled polygon |  |
| 4B8Ah | – | close the contour |  |
| 4BBCh | – | draw the polygon |  |
| 6C2h | r, start, end (angles in 0.1°) | arc about the current point: sets it up only |  |
| 790h | x2, y2, x3, y3 | arc through the current point and two more: sets it up only |  |
| 688Ah | x1, y1, x2, y2, x3, y3, flags, n, colour | block copy or scroll | `83` |
| 6738h | m, t | drawing mode (1–12h): 4 replace, 7 XOR | `9C` |
| 66C0h | i, w | attribute word i: background and colour | `96`, `98` |
| 70C2h | w, s, L, pattern | line width and style | `96` |
| 3FE2h | n, w, h, bitmap | fill pattern | `98` |
| 4134h | f, w, h, bitmap | cursor shape: bitmap or crosshair, blinking or not |  |
| 7B36h | x, y, t | cursor position and rubber band |  |
| BEAh | i, –, r, g, b | one colour | `92` |
| C56h | –, then r, g, b … | colours 0, 1, 2 … |  |
| CDCh | f | colour 0: black, or grey if f ≠ 0 |  |
| C2Eh | a, b | background and drawing colours |  |
| C9Eh | a | the colour unit's 100009h |  |
| CB0h | – | swap the background and drawing colours |  |
| 53BCh | f, g, then 16.16 numbers | transform matrix |  |
| 79E6h | x1, y1, x2, y2 | window |  |
| 7A3Ah | x1, y1, x2, y2 | viewport |  |
| 7864h | m | clipping mode |  |
| 7844h | f | 16-bit or 32-bit (16.16) coordinates |  |
| 7858h | f | parameter scaling on or off |  |
| 7A80h | – | reset the coordinate system (perhaps a command) |  |
| 6848h | – | reset the drawing state (perhaps a command) |  |
| 332Ah | x | reply: x converted from pels to 0–32767 |  |
| 334Ch | x | reply: x converted from 0–32767 to pels |  |
| 3374h | x, y | reply: the pel's colour |  |
| 33B4h | – | reply: 14h |  |
| 33CAh | – | reply: whether the last point or line was clipped away |  |

The two arc commands only set an arc up. The routines that draw arcs
(5D54h and those it calls) need RAM that only the loaded program fills.
The M-16 has no text command: 17AEh draws single characters, for request
`05` and for the text of `50 0A` and `50 0E`.

### All routines

The routines the M-16 shares with the M-16E are not repeated here: they
are the [shared library](#the-shared-library), at 19ECh–2437h and 4762h.
2438h–32F3h holds fonts.

#### Start-up, host requests and the command loop (400h–68Bh)

| Address | Called from | Inputs | What it does |
| --- | --- | --- | --- |
| 400h | reset vector | mailbox bytes 0-2; 10200h bits 1, 3 | Power-on: 303014h := 20h, SP := 10200h, SCN2674 master reset, self-test EAEh, SR := 2200h, start screen 76FCh; then the ROM main loop (428h): waits for 10200h bit 1 (host interrupt), header bit 7: byte 1 = BCh starts download (10200h bit 3), 50h runs F6Eh with n = byte 2; in download mode every packet goes to 5DCh; else acknowledges (39ACh) and handles 05h (text cell, 7658h), 71h (10644h := byte 2, y flip), B7h (jmp 3400h → [1064Ah]); anything else ignored. |
| 4B8h | – (for the loaded program) | mailbox; 10200h; 10214h; 10645h | Receive one packet for the loaded command loop: header → 10218h; first packet: byte 1 → opcode 10219h, bytes 2.. → 1021Ah; continuation: appended at [10214h]; [10214h] := end; header bit 6 → 10200h bit 0 (command ready). BCh → SP reset, 3B26h, ROM download path (46Ch); 50h → SP reset, self-test (45Ch). Opcodes 50h-5Fh set 10200h bit 2 (last packet acknowledged only after execution), others acknowledged at once. Opcode 5Bh/7Fh (10645h = 0 or = opcode), or any packet while 10645h ≠ 0: no copy, command ready at once with opcode = byte 1 or [10645h], no acknowledgement. Clears 10200h bit 1. |
| 5DCh | 476h (main loop) | mailbox; 10206h (load pointer) | Download packet: 3B26h (hooks 1020Ah/1020Eh := 644h, SCN2674 9Fh, 303014h := 0); header bit 7: address = bytes 2-4 (low first, sign-extended 24-bit), data from byte 5 (n-4 bytes); else n data bytes from byte 1 at [10206h]; header bit 6 ends download mode (10200h bit 3 := 0); [10206h] := next address; clears 10200h bit 1, acknowledges (39ACh). |
| 646h | – (for the loaded program) | 10219h opcode; table 10328h; 10200h bit 2; 10645h | Dispatcher: jsr [10328h + 4 x opcode], clears 10200h bit 0, then 39A2h ("reply ready") if 10200h bit 2 (opcodes 50h-5Fh), else 39ACh (acknowledge) if 10645h = 7Fh. |
| 68Ah | all vectors except reset, 252, 254, 255 | – | `RTE`: default exception handler. |

#### Arcs, colours and command parameters (68Ch–EADh)

| Address | Called from | Inputs | What it does |
| --- | --- | --- | --- |
| 68Ch | B88h, 6DEh, 7168h | d0 = length (word; long 16.16 if 107B0h) | Converts a length to device units: maps the point (d0, d0) with 37AAh (copied unchanged when 107B1h = 1) into 1076Ch (x) and 1076Eh (y). Used for the arc radius and (7168h) the line width. Saves d0, a0, a1. |
| 6C2h | – (command) | 1021Ah: r (word, or long 16.16 if 107B0h), start angle, end angle (words, 0.1 degree); current point | Arc set-up by centre/radius/angles (probably a command): centre = current point (1956h); device radius → 1076Ch/1076Eh (68Ch); r as float → 1021Ah; start and end points as floats at 1021Eh/10222h and 10226h/1022Ah (740h) and in device coordinates (x:y words) at 1078Ah and 1078Eh (3742h). Draws nothing. |
| 740h | 714h, 72Ch (6C2h) | a0 → angle word (0.1 degree); [1021Ah] r (float); 107A2h/107A6h centre (float) | Point on a circle: (a0) := cx + r cos a, 4(a0) := cy + r sin a (floats, via DF4h). Saves a0. |
| 790h | – (command) | 1021Ah: B x, y then C x, y (words, or longs 16.16 if 107B0h); current point A | Three-point arc set-up (probably a command): A (current point) through B to C. Maps A, B, C to device (1021Eh, 10222h, 10226h); differences → 10772h-10786h; cross product ~0: A = C ≠ B → full circle on diameter AB (974h), else 10770h := 1 (straight line). Otherwise circumcentre (9C4h, floats 10238h/1023Ch) → device 1021Ah and 10748h, radius (B14h) → 106F4h, 1076Ch/1076Eh. Start/end (A, C, swapped if B8Eh finds clockwise) → 1078Ah/1078Eh, so start→end runs counter-clockwise (y up); B → 10792h; current point := C (10796h, user 1079Ah). Line case: 106F4h := half the larger of dx, dy. Draws nothing; saves all registers. |
| 974h | 8FEh (790h) | d0 = A, d2 = B (device x:y longs) | Circle on diameter AB: centre = midpoint → 1021Ah; radius = sqrt(dx^2 + dy^2) to B (float sqrt 1A7Eh) → 106F4h, 1076Ch, 1076Eh (device units). |
| 9C4h | 8B6h (790h) | 10772h-10786h (A-B, B-A, C-B as floats); A, B floats on 790h's stack | Circumcentre of A, B, C in user coordinates (floats). With a = A − B, c = C − B and D = a.x·c.y − a.y·c.x: 10238h := B.x + (c.y·‖a‖² − a.y·‖c‖²)/2D, 1023Ch := B.y + (a.x·‖c‖² − c.x·‖a‖²)/2D. |
| B14h | 8C6h (790h) | 10238h/1023Ch centre; A on 790h's stack | Radius: the distance from A to the centre (float, square root 1A7Eh), truncated. 3400 or more sets 10770h := 1 (treat as a line); otherwise 106F4h := r, and 68Ch(r) → 1076Ch/1076Eh. |
| B8Eh | 8DEh (790h) | 1021Ah centre, 1021Eh/10222h/10226h A, B, C (device words) | Arc direction test: from the half-planes (left/right, above/below the centre) of A, B, C returns in d6 a signed difference, > 0 when A→B→C runs counter-clockwise (y up), < 0 clockwise. |
| BEAh | – (command) | 1021Ah i, 1021Bh skipped, 1021Ch-1021Eh r, g, b (bytes) | Command: palette entry i := r<<8 \| g<<4 \| b (no masking), also stored at 1084Ch + 2i; waits for 100011h bit 0, word → 20000h, i → 10000Bh. |
| C2Eh | – (command) | 1021Ah a, 1021Bh b | Command: waits for the engine, stops it (303028h := 0), 100001h := a (background), 100003h := b (drawing colour). |
| C56h | – (command) | 1021Ah (ignored), then r, g, b bytes up to [10214h] | Command: loads palette entries 0, 1, 2 ... from the r, g, b triples (0RGB as BEAh), each also stored in 1084Ch + 2i. The first byte is read and discarded (index forced to 0). |
| C9Eh | – (command) | 1021Ah a | Command: 100009h := a (register of unknown use). |
| CB0h | – (command) | – | Command: waits for the engine, stops it, swaps 100001h and 100003h (background <→ drawing colour). |
| CDCh | – (command) | 1021Ah f | Command: palette entry 0 := 000h if f = 0, else 777h (grey). 1084Ch not updated. |
| D1Eh | 3374h, 7A3Ah | words 1021Ah..[10214h]; 10692h; 10646h/10648h; 10644h | Prepares coordinate parameters in place: if 10692h ≠ 0 scales each word by D92h (meant to alternate the x factor [10646h] and the y factor [10648h]; it compares the wrong byte, so every word gets the x factor); then E2Eh flips the y words if 10644h ≠ 0. Saves d0-d1/a0-a2. |
| D76h | 7A28h, 7A66h | a5 → 4 words; a6 → destination | Converts 4 signed words at (a5)+ to floats stored at (a6)+ (1D26h). Clobbers d0, d6. |
| D92h | D48h (D1Eh), 3362h (334Ch) | d0 = value, d1 = factor | d0 := round(d0 x d1 / 32768) (muls, >>14, +1, >>1; the +1 is dropped when it would flip bit 15). Normalised (0-32767) → pels. |
| DC0h | 333Ah (332Ah) | d0 = value, d1 = divisor ([10646h]) | d0 := round(d0 x 32768 / d1) as an unsigned word (d0<<16 divs d1, +1, >>1). Pels → normalised; divs overflows for d0 ≥ d1/2 and the result is then 0. |
| DF4h | 748h (740h), 5546h | d0 = angle, 0.1 degree units | Angle to sine and cosine: float(d0) x pi/1800 (3AE4C389h); returns two floats on the stack: (a7) = sin (1B82h), 4(a7) = cos (1B50h); the caller removes them. |
| E2Eh | D6Ah (D1Eh) | a0 src, a1 dst, a2 end; 10644h; 10648h | Copies coordinate word pairs; if 10644h ≠ 0 each second word becomes y' = [10648h] - 1 - y (y flip). Saves registers. |

#### Self-tests, text and the colour table (EAEh–19EBh)

| Address | Called from | Inputs | What it does |
| --- | --- | --- | --- |
| EAEh | 418h (power-on) | SR | Power-on self-test. SR ≠ 2700h (not a cold start): code 1, no tests. Else 103Ah (1), F2Ch (8), 148Ah (8), 1266h (4); then always video init 3A18h and default palette 39DEh; if all passed: ROM 10C4h (2), RAM 1126h (5), x translation 10E4h (3), stepping 1300h (7), fill 13E6h (7), bitmap 11CCh (6), then 3A4Eh. First error code (0 = pass) → 10201h. |
| F2Ch | EC8h (EAEh) | 100001h-100015h | Colour unit reset state: all eleven registers must read 0 in the low nibble, except 100011h bit 0 (busy) and 100015h bits 1-3. Error 8, [10202h] := 0. |
| F6Eh | 464h (main loop) | d1 = n (request 50h byte 2) | Request 50h n: n = 0 reply only; 14: text 1728h, reply 0; 15-127: default palette 39DEh, reply 0. n = 1-13 and 128-255 (signed compare): 3A18h (interrupts masked, video re-init), jsr table E82h[n], 10201h := d0, 3A4Eh, SR := 2200h, reply (falls into FB2h). n = 11-13 and ≥ 128 index past the table and jump through code bytes taken as pointers (n = 11 → C00240h): undefined. |
| FB2h | F72h (n = 0); table E82h (n = 0) | 10201h; 10202h | Reply with the test result: 1021Ah := code ([10201h], or d0 at FB8h); codes 5-6 add the long at 10202h low byte first (RAM address, or x then y), codes ≥ 7 add the byte at 10202h; 10214h := end; 32F4h writes the mailbox (header C0h \| length), 39A2h signals the PC. |
| FF8h | table E82h (n = 1) | – | Self-test 1, all: 103Ah, 10C4h, 1126h, 1266h, 1516h, then 3A4Eh and 10000Fh := 0, 1500h, 11CCh; returns the first error code. Does not run 10E4h. |
| 103Ah | EC0h, FF8h; table (n = 2) | – | CPU test: SR interrupt mask set to 0 and 7 and read back, CCR set to 1Fh and 0, register chain 10A6h with 0 and FFFFFFFFh (continues at 109Eh). d0 := 0 or 1. Clobbers every register but a7; briefly unmasks all interrupts. |
| 109Eh | return address pushed at 1090h (103Ah) | a6, d0 | Continuation of 103Ah after the second register chain: a6 must equal d0 (FFFFFFFFh); d0 := 0, else 1. |
| 10A6h | 1080h; jmp at 109Ch (103Ah) | d0 | Register chain: d1 := d0, d2 := d1, ... a6 := a5 (every register but a7 = d0). |
| 10C4h | EF4h, 1000h, 18A2h | ROM | ROM checksum: XOR of all bytes 0-7FFFh must be 0 (it is), else d0 := 2. |
| 10E4h | F04h, 18AAh | engine | x translation: for x = 0-639 writes y = 0 to 301000h + 2x and reads 300000h & 7FFh, expecting (x div 5) x 8 + x mod 5. Error 3. |
| 1126h | EFCh, 1008h, 1894h | RAM | RAM test: 10200h-17FFFh filled with 55555555h, then byte passes check 55h / write AAh, check AAh / write 55h; then 1144h probes the next 32 KB; then the stack page 10000h-101FFh is saved at 10200h, tested, restored (1182h). Error 5, [10202h] := failing address. Destroys all variables and any loaded program. Uses a6 as its return path. |
| 1144h | jmp (a6) from 11C0h/11CAh (1126h) | d0, d4 | Continuation of 1126h: after a passed block, probes [d4] (18000h, then 20000h) with 55h/AAh; if it answers, tests that 32 KB too and loops; else copies 10000h-101FFh to 10200h and tests the stack page. A failed block returns d0 at once. |
| 1182h | jmp (a6) (1126h) | d0 | Continuation of 1126h after the stack-page test: copies 10200h-103FFh back to 10000h-101FFh, clears 10200h, returns d0. |
| 11CCh | F1Ch, 1034h, 189Ch | engine, pel port | Bitmap test: fills all 640 x 512 pels with colour 5 (mode 1038h, op 6, 512 rows x 128 groups); then two passes over every pel through 302001h: low nibble must be 5 (then 0Ah), writes the other value via 30201Fh (step x+1). Error 6, [10202h] := y, [10204h] := x. Leaves the bitmap at 5, 10212h = 1000h. |
| 1266h | ED8h, 1010h; table (n = 5) | SCN2674 | SCN2674 test: two master resets, status bit 5 must be 1; commands 2Bh, 9Fh; 55h then AAh written to 80005h, 8000Dh, 80009h (8-bit read-back) and 80007h, 8000Fh, 8000Bh (6-bit). Error 4. |
| 1300h | F0Ch, 1500h | engine | Pel port stepping test: mode 20h (230Eh); position (322, 240); CLR (read + write = two steps) at 302001h, 30201Fh, 302033h, 302083h, 302097h, 302047h, 302029h, 30200Bh, 302079h, checking the position after each with 13C8h. Error 7, [10202h] := 0. |
| 13C8h | 6 places (1300h, 13E6h) | a1 = 300000h; d2, d3 | Position check: (300000h & 7FFh) = d2 (internal x) and (300002h & 3FFh) = d3 (y): d0 := 0, else 7. |
| 13E6h | F14h, 1508h | engine | Fill test: pels (638, 0) and (639, 0) := 0Fh; mode 30h fill in colour 0 from (0, 0), width 639 (303050h = 67Fh), 480 rows (303028h = F06h); position must then read (0, 479), pel 638 = 0 and pel 639 still 0Fh. Error 7, [10202h] := 1. |
| 148Ah | ED0h, 151Eh | 100001h-100015h | Colour unit register test: writes 5, then 0Ah to all eleven registers and reads back the low nibble (100011h bits 1-3 only, 100015h bit 0 only). Error 8, [10202h] := 1. Clears 100009h and 100011h at the end. |
| 1500h | 102Ch; table (n = 6) | – | Self-test 6: 1300h, 13E6h, 1630h; first error (7). |
| 1516h | 1018h; table (n = 7) | – | Self-test 7: SCN2674 command 2Bh, then 148Ah and 152Ch; first error (8). |
| 152Ch | 1526h (1516h) | 10000Dh, pel port | Write mask test at (100, 100): mask FFh write FFh; mask 0 CLR (writes 0); mask FFh read: low nibble must still be 0Fh. Error 8, [10202h] := 2. |
| 158Ah | table (n = 8) | – | Test pattern: SCN2674 registers from 3A08h (3AEEh), palette 0 := 000 and bitmap cleared (3B06h), display on (29h, 10000Fh := FFh), test palette E62h (15-11 blue, 10-6 green, 5-1 red, 0 black), then 15 bars (op 2, 303050h = 414h, count 120) in colours 15-1 at x = 70, 170 ... 470 on rows y = 420, 300, 180. Returns 0. |
| 1630h | 1510h (1500h) | engine | Clip test: window x 600-602 (303008h = 3C0h, 30300Ah = 3C2h), y 478-480; 16C2h for steps x-1, y+1, y-1, x+1. Error 7, [10202h] := 2 (in 16C2h). Restores the full window (0, 0, 1FFh, 3FCh). |
| 16C2h | 1676h, 1684h, 1692h, 16A0h (1630h) | a0 = pel port address, a1 = 303015h | Sets the position to (601, 479), then reads (a0) three times: after the first step 303015h bit 1 must be 0, after the second 1, after the third bit 2 must be 1. d0 := 0, else 7 with [10202h] := 2. |
| 16F2h | table (n = 9) | mailbox | Mailbox echo: signals (39A2h), SR := 2200h, waits for the next host interrupt (10200h bit 1), reads and writes back mailbox bytes 0-15, signals again; pops its return address, so no result, no 3A4Eh and no reply. |
| 1728h | F7Ch (n = 14); table (n = 10) | mailbox byte 3 = count, bytes 4.. = text | Draws text from the request: copies count bytes (0 = 256) to 1021Ah, display on (29h, 10000Fh := FFh), colours 0/7, x := 0, bottom line y := 20 (107AAh/107ACh), each character by 17AEh, x += 8. |
| 17AEh | 76D4h (text 05h), 179Ch (1728h) | d0 = character; 107AAh x; 107ACh bottom y; colours in 100001h/100003h | Draws character (d0 & 7Fh) of the 8 x 16 font (16 bytes from 2439h + 16c, bit 0 = left pel), bottom row first going up: mode [10212h] + 2, 100005h := 22h, 100013h := 0, per row 303050h := 400h \| font byte, 303028h := 42h (count 8, op 2). Does not advance x. |
| 1848h | – | – | Builds a 256-entry palette in the RAM copy 1084Ch (not the hardware): G = 0, 2 ... E fastest, B rising by 3 modulo 16 per G cycle, R += 3 (0 ... F) each time B passes F; entry 255 := FFFh. The counterpart of the M-16E's 19A6h, which builds its table with 6 bits a primary. Nothing in the ROM calls it. |
| 1894h | table (n = 4) | – | Self-test 4: RAM 1126h, then bitmap 11CCh. |
| 18A2h | table (n = 3) | – | Self-test 3: ROM checksum 10C4h, then x translation 10E4h. |
| 18B0h | – | 1084Ch | Reloads hardware palette entries 0-15 from the RAM copy 1084Ch. |
| 18DAh | 7850h, 786Eh, 7A32h, 53DEh | 107B0h, 107AEh, 102A7h, 102CEh, 102D2h; 107B4h-107C0h | Picks the fast path after a mode/window change: 107B1h := 1 if 16-bit coordinates, 107AEh = 0, 102A7h = 0 and both scales 102CEh/102D2h = 1.0 (identity mapping), else 0; copies [107B4h]/[107B8h] (fast) or [107BCh]/[107C0h] (general) to 1056Ch and 103B8h, probably the opcode-table slots for opcodes 91h and 24h (10328h + 4 x op). Nothing in ROM sets 107B4h-107C0h. |
| 1956h | 6C2h, 794h (790h) | 107B1h; 10796h/10798h, 102FEh/10300h; 1079Ah | Current point in user coordinates as floats → 107A2h (x), 107A6h (y): with the identity mapping (107B1h) from the device point (x - [102FEh], [10300h] - y), else from 1079Ah (words, or longs 16.16 at 1079Ah/1079Eh divided by 65536 with 383Ah). |

#### Replies, interrupts, clipping and coordinate transforms (32F4h–3A17h)

| Address | Called from | Inputs | What it does |
| --- | --- | --- | --- |
| 32F4h | FEAh, 3346h, 336Eh, 33ACh, 33C4h, 33E4h | 1021Ah..[10214h] | Writes a reply into the mailbox: 68001h := C0h + length (length = [10214h] - 1021Ah, not masked to 4 bits), then the bytes to 68003h, 68005h, ... Does not signal the PC (the caller uses 39A2h, or 646h's deferred acknowledgement). |
| 332Ah | – (command) | [1021Ah] x; [10646h]; [10214h] | Reply: x·32768/[10646h], rounded (DC0h; pels to 0-32767), put back at 1021Ah and sent with 32F4h; the length is that of the parameters. For x ≥ [10646h]/2 the divide overflows and the reply is 0. |
| 334Ch | – (command) | [1021Ah] x; [10646h] | Reply: x·[10646h]/32768, rounded (D92h; 0-32767 to pels). |
| 3374h | – (command) | [1021Ah] x, [1021Ch] y; 10692h, 10646h, 10648h, 10644h (D1Eh) | Reply, 1 byte: the colour of the pel at (x, y). Scales and flips the parameters (D1Eh), mode 20h with 100013h := 88h (230Eh), then reads 302001h through 21EAh. No viewport offset. Leaves 10214h = 1021Bh. |
| 33B4h | – (command) | – | Reply, 1 byte: 14h, a constant (probably an ID or version). |
| 33CAh | – (command) | [102A8h] | Reply, 1 byte: FFh if [102A8h] ≠ 0 (the last 3408h clip rejected the point or line as wholly outside), else 00h. |
| 33EAh | vector 252 | [1020Ah] | Interrupt 252: saves a0, jsr [1020Ah], restores a0, RTE. The hook must keep the other registers; it points to 644h (RTS) unless the loaded program changes it. |
| 33F8h | vector 255; 4B2h → 3400h | [1020Eh]; [1064Ah] | Interrupt 255: jmp [1020Eh]. The handler must RTE itself, and the interrupted a0 is lost. 3400h (request B7h, from 4B2h): jmp [1064Ah], into the loaded program. |
| 3408h | 3488h (own loop), 6C92h, 6CE6h | a2, a3 → endpoints (x word, y word); 102C4h x min, 102C6h y max, 102C8h x max, 102CAh y min | Cohen-Sutherland clip. Outcodes: 8 = y < min, 4 = y > max, 1 = x < min, 2 = x > max. Both codes 0 → d0 = 0. A common bit → d0 ≠ 0 (rejected; d0 holds both outcodes). Otherwise it moves an outside endpoint onto the edge (348Eh, swapping a2/a3 if needed) and repeats. The endpoints change in place. |
| 348Eh | 3482h | a2 = outside point, a3 = other point, d0.w = a2's outcode | Moves a2's point onto the edge its outcode names (priority y min, y max, x min, x max). The edge coordinate is set; the other := a2's + round(Δother·(edge - a2)/Δ) (355Ch, 357Ah); 1073Fh holds the sign. Saves d0-d7 as words (high words come back sign-extended). |
| 355Ch | 34CAh, 34DCh, 34EAh, 3522h, 3530h, 3542h | d1 and the CCR of the SUB.W just before | d1 := the magnitude of the difference, using N and V so that overflowed 16-bit differences come out right. Toggles 1073Fh bit 0 when the difference is negative. |
| 357Ah | 34F2h, 354Ah | d3, d4, d5 magnitudes, d2 base; 1073Fh | d5 := d2 ± round(d4·d3/d5) (MULU/DIVU, rounds up when 2·remainder > d5), with the sign from 1073Fh bit 0. |
| 35A0h | 3830h (in 37AAh) | d5, d6 (d7) = 16.16 values; a1 → output; 102A6h | Fixed-point scaling of a relative vector: (a1)+ := d5·[102D6h], d6·[102DAh] as rounded integers (3946h). If 102A6h = 3, also d7·[102DEh], which is broken: nothing loads d7. |
| 35D6h | 3802h (in 37AAh) | floats above the caller's return; 102CEh; 102A6h | Float scaling of a relative vector: each coordinate is meant to be multiplied by [102CEh+4i]. The test is inverted, so it never scales. |
| 3606h | 3738h (in 36B6h) | d5, d6 = 16.16 x, y; a1 → output; 102ACh window origin, 102B4h viewport origin, 102D6h/102DAh 16.16 scales | Window to device in fixed point: (a1) := (x - wx0)·kx + vx0, 2(a1) := vy0 - (y - wy0)·ky (3946h), as words. |
| 3648h | 3712h, 3766h, 379Ah | 2-3 floats above the return; 102EEh window origin, 102CEh scales, 102DEh/102E2h viewport origin; 102A6h | Window to device in float, in place: v := (v - [102EEh+4i])·[102CEh+4i] (the multiply is skipped when the scale is 1.0), then x += [102DEh] and y := [102E2h] - y (102D2h holds the negated y scale). |
| 36B6h | 4CA0h, 5360h, 6C40h, 75F4h | a0 → point (words, or 16.16 longs if 107B0h ≠ 0); a1 → output words | Point to device coordinates, three ways. Identity (107B1h ≠ 0): x + [102FEh], [10300h] - y. Matrix in use (107AFh bit 2 or 102A7h ≠ 0): to floats (388Eh/38BEh), matrix 544Eh, 3648h, back to integers (38F8h). Otherwise fixed point (3606h). Keeps all registers. |
| 3742h | 720h, 738h, 800h, 8D8h | a0 → 2-3 floats; a1 → output words | Float point to device integers: 3876h, matrix 544Eh if one is in use, 3648h, 38F8h. |
| 3776h | – | as 3742h | As 3742h, but stores the results as floats (3926h). No ROM caller. |
| 37AAh | 6A4h, 6B4h | a0 → vector (words, or longs if 107B0h); a1 → output | Transforms a relative vector or size with no origin; 68Ch passes a radius as (r, r). Identity: copies 2-3 words. Matrix: floats, 569Eh (scales by the matrix's column lengths), 35D6h, 38F8h. Otherwise fixed point, 35A0h. |
| 383Ah | 19A8h, 19BAh, 38EEh, 5412h, 5422h, 543Eh | float at 4(a7) | Divides it by 65536 in place (exponent - 16). 0 stays 0; there is no underflow check. |
| 3858h | 796Ch, 7984h | float at 4(a7) | Multiplies it by 65536 in place (exponent + 16), with no overflow check. 78E8h uses it to make the 16.16 scales 102D6h/102DAh. |
| 3876h | 3746h, 377Ah | a0 → 2-3 longs; 102A6h | Pushes the point's 2 or 3 floats (x on top), returns through a6. |
| 388Eh | 36FEh, 37EEh, 7BAh, 7C6h | a0 → 2-3 signed words; 102A6h | Pushes them as floats (1D26h), last one first so that x is on top; returns through a6. |
| 38BEh | 3706h, 37F6h, 7D6h, 7E2h | a0 → 2-3 16.16 longs; 102A6h | Pushes them as floats (1D26h, then 383Ah: /65536), x on top. |
| 38F8h | 3716h, 376Ah, 3806h | 2-3 floats on stack; caller's saved a1 (2Ch/30h up its MOVEM frame) | Pops the floats, truncates each toward 0 (1D62h) and stores words at a1. Returns through a5. |
| 3926h | 379Eh | as 38F8h | Pops the 2-3 floats and stores them unchanged (longs) at the saved a1. |
| 3946h | 35AAh, 35B6h, 35CCh, 3624h, 363Ah | d0, d1 signed 16.16 | d0 := round(d0·d1 / 2^32): the integer part of the product, rounded (MULU partial products; uses d2-d4). Returns 0 if either is 0. |
| 3992h | vector 254 | – | Host "packet ready" interrupt: reads mailbox byte 0 (68001h; presumably clears the request), sets 10200h bit 1, RTE. |
| 39A2h | 670h, FF0h, 16F2h, 171Eh | – | Signals the PC: 40000h := 0 ("reply in the mailbox"). |
| 39ACh | 494h, 5C0h, 5CEh, 63Ch, 682h | – | Acknowledges a packet: 68001h := 0 (mailbox empty), then 40000h := 0. |
| 39DEh | EE2h, F84h | – | Loads the default palette. For entries 0-15: waits for 100011h bit 0 = 0, writes the word from 39BEh to 20000h, then the index to 10000Bh. |

#### Display set-up, circle pieces, fill patterns, the cursor, area fills and polygons (3A18h–4FBFh)

| Address | Called from | Inputs | What it does |
| --- | --- | --- | --- |
| 3A18h | EDEh (power-on), F8Eh (`50 n`) | – | Video init: masks the interrupts, stops the engine (303028h := 0), blanks the display (10000Fh := 0), 3B26h, two SCN2674 master resets, loads its registers from the table at 3A08h (3AEEh), clears the host flags 10200h and 10645h, then falls into 3A4Eh. |
| 3A4Eh | FA8h, F26h, 1020h; falls in from the video init at 3A18h | – | Sets up the display and the engine. Sends SCN2674 command 2Bh (display and graphics on) and then 22h (graphics off). Screen start 1 := 0, screen start 2 upper := 0, cursor := 3FFh (off the screen). Waits for the engine to be ready and clears 303028h, 303050h and 3030A0h. Engine window := x 0-3FCh, y 0-1FFh (the whole 640 × 512). 303014h := 1020h. Colour unit: 100005h := 0, 100013h := 88h, write mask 10000Dh := FFh, 100015h := 0. 10212h := 1000h. |
| 3AEEh | 3A3Eh, 1590h | a1 = a 15-byte table (3A08h) | Loads the SCN2674 initialisation registers: command 10h (IR pointer 0) to 80003h, then 15 bytes to 80001h. |
| 3B06h | 770Ch, 1596h | – | Waits for 100011h bit 0 = 0 and sets palette entry 0 to 000h. Then clears the visible 640 × 480 to colour 0 with 22D2h (mode 30h, 128 groups wide, op 6, 480 rows). |
| 3B26h | 5DCh, 4F8h, 3A28h | – | Sends SCN2674 command 9Fh (all its interrupts off). Sets 303014h := 0 and points the vector hooks 1020Ah and 1020Eh at 644h (an RTS). |
| 3B48h | – | P1 = 1029Eh/102A0h, P2 = 102A2h/102A4h; centre 10748h/1074Ah; radius 106F4h; row table [10758h]; 10691h bits 0-3; 102C6h/102CAh | **Filled circular segment** (the region cut off by chord P1-P2). Gets the chord's dx/dy (48FCh → 1066Ah) and sets up the fill (47FAh). Fills rows y1..y2 between the chord and the circle (3E88h; bit 1 chooses the side). Optionally fills whole circle rows above y1 (3E10h, when bit 2 is set and bit 0 is clear) and below (3E5Eh, bit 3). Ends with 47D0h. Nothing in the ROM calls it, and no ROM code sets its inputs. |
| 3BFAh | – | as for 3B48h | **Filled pie slice** between the radii from the centre C to P1 and to P2. Computes P1-C and P2-C (3E04h → 10662h-10668h) and both radii's dx/dy (1066Ah, 1066Eh), then sets up the fill (47FAh). Branches on whether P1 and P2 are above or below the centre, and combines full rows above (3E10h), the wedge between the radii (3EF8h), radius-to-circle rows (3E88h) and full rows below (3E5Eh). Ends with 47D0h. Nothing in the ROM calls it, and no ROM code sets its inputs. |
| 3E04h | 3C14h, 3C1Ch | a6, a1 = sources; a2 = destination; d1 = n-1 | (a2)+ := (a6)+ - (a1)+, for d1+1 words. Here it computes P - centre. |
| 3E10h | 3BCAh, 3C6Eh, 3C7Ch | d0 = cx, d3 = cy, d7 = stop row, a2 = row table, a6, 106F4h | Fills whole circle rows from the top row cy+r (clipped to ymax) down to row d7+1 (or ymin). Each row is the span cx ± (w0+w1), where w0, w1 are that row's two table words. Calls 48CAh first. |
| 3E5Eh | 3BECh, 3DF6h | d0, d1, d3, a2, a6, 106F4h, 10691h bit 3 | If 10691h bit 3 is set, fills whole circle rows as 3E10h does, from row d1 down to the bottom row cy-r (clipped to ymin). |
| 3E88h | 3BE8h, 3CB8h, 3CDCh, 3D6Ah, 3DA0h, 3DB6h, 3DE0h, 3DF2h | d1 = first row, d7 = last row; d6 = edge x (16.16), d5 = edge dx/dy; d0, a2, a6; 10691h bit 1 | Fills rows d1 down to d7 (clipped to ymax/ymin) between a straight edge (x = d6, with d5 subtracted each row) and the circle. With bit 1 clear the span runs from the circle's left edge to the edge; with bit 1 set, from the edge to the circle's right edge. If d1 > ymax, it advances d6 with 3FB0h. |
| 3EF8h | 3D06h, 3DCCh | d1, d7 = rows; d5 = edge A x, d6 = edge B x (16.16); slopes 1066Ah (A) and 1066Eh (B); 1029Eh, 102A2h, 10748h for ties | Fills the wedge between two straight edges from row d1 down to d7 (clipped). It decides which edge is on the left; ties are settled by x1 against x2, then x1 against cx. Returns edge B's x and slope in d6/d5, and d1 = the next row. |
| 3FB0h | 3E94h, 3F32h, 3F3Ch | d2 = rows, d5 = slope (16.16), d6 = x | d6 -= d2 × d5 (a signed 16.16 times a word): moves an edge's x on by d2 rows. |
| 3FCCh | 3D74h | d4 = row | a3 := [10754h] + 4 × ([783Eh] - d4): the entry for row d4 in the circle span table that 61A0h builds (one long a row, from row 479 down). Clobbers d7. |
| 3FE2h | – (command) | 1021Ah: n, w, h, then the bitmap rows; end of parameters [10214h] | **Command: define or select the area-fill pattern.** 1068Eh := n; if n = 0 (solid fills) it returns at once. Pattern n's slot is at 10ABCh + 130 × (n-1). If w = 0, it reloads that slot's stored w, h and bits; otherwise it stores w, h and the remaining parameter bytes there. 1068Fh := w, 10690h := h. It writes the pattern as pels of 0 and 1 at x = 0, rows 480 to 480+h-1 (40F2h, mode 20h/88h). If w ≤ 160, it copies the pattern sideways (copy mode, op 6) to make ⌊320/w⌋ tiles. 10684h := the usable length of the tile row. The work is done between 4792h and 47DAh. |
| 40B6h | 408Eh, 4400h, 445Eh, 4476h, 44E6h, 44FEh; through a2 in 49F4h and 4A7Ah | d1 = y1:y2, d2 = x1:x2, d4 = command:width (high word:low word) | **Two-point engine operation.** Waits until the engine is ready, then stops it. Second point: (300000h + 2·x2) := y2. 303050h := the low word of d4. Current position: (301000h + 2·x1) := y1. 303028h := the high word of d4, which starts the operation. In copy mode the second point is the source and the current position the destination. Returns d1 and d4 with their halves swapped, and d2 = 2·x2 : 2·x1. |
| 40F2h | 404Eh, 4198h | d0 = x, d1 = base row, a1 = bitmap, (a2) = width, 1(a2) = height | Writes a 1-bit bitmap as pels of value 0 or 1. Rows go from d1+h-1 down to d1, each starting at x = d0, and are written through 30201Fh (write, then step right). The most significant bit is the leftmost pel, and each row starts on a new byte. Returns a1 past the data. |
| 4134h | – (command) | 1021Ah: f, w, h, then the bitmap rows | **Command: set the cursor.** Erases the cursor (42EAh) and sets 10680h := f: bits 0-2 are the shape (3 = bitmap, 4 = full-screen crosshair, others = no cursor), bit 4 = blink, bit 5 = on. Clamps the position (456Ch). For shape 3 with w ≠ 0: 10688h := w, 10689h := h, 10686h := 480+h-1, and the bitmap is stored as 0/1 pels at x = 576, rows 480+h-1 down to 480 (40F2h, mode 20h). Then it falls into 41A0h to show the cursor. For other shapes it sets 10683h bit 4 (no cursor shown). |
| 41A0h | 4158h, 4166h, 7BAEh | 10680h, 10683h | Shows the cursor if it is on (10680h bit 5) and on screen (10683h bit 4 clear). A blinking cursor (10680h bit 4) in its off phase (10683h bit 1) is not drawn. Otherwise the routine sets 111D8h := 14h (this happens only for a blinking cursor) and falls into 41D2h. |
| 41D2h | 41BCh, 454Ch | 10680h, 10A54h/10A55h, 1068Ah/1068Ch, 10681h-10689h | **Draws the cursor** in colours 10A54h/10A55h (attribute word 4) → 100001h/100003h. **Crosshair:** saves the pels under it (4406h), then in mode 30h draws a vertical line at x = [1068Ah] (op 2, 480 pels up from y = 479) and a horizontal line at y = [1068Ch] (op 0, 640 pels from x = 0). The pair is drawn 37 times. **Bitmap:** saves the background (43C8h), then copies the stored 0/1 bitmap from (576, 480...) to the cursor position in mode 01 with 100015h := 11h. Sets 10683h bit 0. The drawing is done between 4792h and 47DAh. |
| 42EAh | 4134h, 7B36h | 10680h, 10683h | If the cursor is on, on screen and drawn (10680h bit 5 set, 10683h bit 4 clear, bit 0 set), falls into 430Ah to erase it. |
| 430Ah | 4306h, 453Eh | 10680h, 1068Ah/1068Ch | **Erases the cursor.** Bitmap: copies the saved background back (43A2h). Crosshair: draws both lines once in colour 0 (100003h is saved and restored around it), then copies the saved column and row back (448Eh). Clears 10683h bit 0. |
| 43A2h | 4390h | 1068Ah/1068Ch, 10686h, 10681h/10682h | Restores the screen under the bitmap cursor. In copy mode it copies from (608, [10686h]) to (x, y), rows going up (43E0h). |
| 43C8h | 428Eh | a0 = 10681h, a3 = 1068Ah | Saves the screen under the bitmap cursor. In copy mode it copies from (x, y) to (608, [10686h]), then falls into 43E0h. |
| 43E0h | 42D8h, 43C6h | d1, d2 set by the caller; a0 → 10681h (clipped columns, clipped rows); 10688h/10689h | Runs a two-point operation (40B6h) with op 2 (rows going up). count = h - clipped rows; 303050h = 400h + w - clipped columns. |
| 4406h | 4212h | 1068Ah/1068Ch | Saves the pels under the crosshair, in copy mode. Column x = [1068Ah]: 24 pieces of 20 rows (op 6) go to x 320-343, rows 480-499 (4476h). Row y = [1068Ch]: 4 pieces of 160 pels (op 0) go to x 320-479, rows 500-503 (falls into 445Eh). |
| 445Eh | 7E92h, 7EACh; falls in from 4406h | d0 = n-1, d1, d2, d4, d5 | Runs 40B6h n times. After each run the destination's y goes up by 1 and the source's x by d5 (saves a row in pieces). |
| 4476h | 4434h, 7E4Ch, 7E68h | as for 445Eh | Runs 40B6h n times; each time the destination's x goes up by 1 and the source's y by d5 (saves a column in pieces). |
| 448Eh | 4386h | 1068Ah/1068Ch | Restores the crosshair's column and row from their copies off screen. It mirrors 4406h: it calls 44FEh, then falls into 44E6h. |
| 44E6h | 7F26h, 7F40h; falls in from 448Eh | as for 445Eh | Runs 40B6h n times; each time the source's y goes up by 1 and the destination's x by d5 (restores a row). |
| 44FEh | 44BCh, 7EE4h, 7EFEh | as for 445Eh | Runs 40B6h n times; each time the destination's y goes up by d5 and the source's x by 1 (restores a column). |
| 4516h | – | 10680h, 10683h | **Cursor blink tick.** Acts only if the cursor is on, blinking and on screen. If 10683h bit 1 is clear, it erases the cursor (430Ah) and sets bit 1; otherwise it redraws it (41D2h) and clears bit 1. Nothing in the ROM calls it. |
| 455Ah | 405Ch, 43A2h, 43C8h, 4406h, 448Eh, 7E20h, 7EB4h | – | Selects engine mode 05 (2346h: 100005h := 55h) with 100007h := 0 and 100013h := 44h. This is the copy mode used to save, restore and repeat the cursor and the pattern. |
| 456Ch | 4146h, 7B80h | 10680h, 1068Ah/1068Ch, 10688h/10689h, 783Ch | Clamps the cursor position (1068Ah, 1068Ch) to the screen (783Ch: x 0-639, y 0-479). Crosshair: clamps and clears 10683h bit 4. Bitmap (it covers x..x+w-1, y-h+1..y): if it is wholly off the screen, clamps and sets bit 4. Otherwise clears bit 4; 10681h := columns clipped (bit 2 means clipped on the left, and x := 0); 10682h := rows clipped (bit 3 means past row 479, and y := 479). Other shapes set bit 4. |
| 46A8h | 497Eh, 4AACh | d2 = x1, d4 = x2; a1 → window | Clips an x range against (a1) = xmin and 4(a1) = xmax. If the range is wholly outside, sets 10691h bit 4; otherwise clamps d2 and d4 and clears bit 4. |
| 46D6h | 51F4h | d1 = upper y, d3 = lower y; a1 → window | Does the same for a y range, against 2(a1) = ymax and 6(a1) = ymin. |
| 470Ah | 78CAh | a0 → xmin, ymax, xmax, ymin in pels | Loads the engine window, converting both x limits to the engine's form (4754h). Returns d0 = xmin and d1 = xmax in that form; the viewport code stores them in 102BCh and 102C0h. |
| 4754h | 4722h, 473Ch | d1 = x | d1 := (x div 5) × 8 + x mod 5, converting a pel x into the engine's form. Clobbers d0. |
| 4792h | 3FFAh, 4194h, 420Eh, 427Eh, 4320h, 438Ch, 4864h, 7BB6h, 7C34h, 7D38h, 7E0Ch | 10212h | If engine clipping is on (10212h bit 12), opens the engine window to the whole 640 × 512 bitmap (x 0-3FCh, y 0-1FFh), so the rows off screen can be reached. Keeps d0. |
| 47D0h | 3BF0h, 3DFAh, 4EB6h, 521Ah | 10691h bit 7 | If a pattern fill is in progress (10691h bit 7), falls into 47DAh. |
| 47DAh | 40B0h, 419Ch, 4270h, 42DCh, 4394h, 7C2Ch, 7C4Eh, 7E04h, 7E18h | 10212h, 102BCh-102C2h | If 10212h bit 12 is set, reloads the engine window from 102BCh-102C2h (the viewport) through 4762h. Keeps d0 and a0. |
| 47FAh | 3B4Ch, 3C38h, 4DF2h, 51A8h | 10A4Eh/10A4Fh, 1068Eh, 10A69h bit 0, 107B1h, 107B2h | **Sets up an area fill.** Waits for the engine; 100001h/100003h := the fill colours 10A4Eh/10A4Fh (attribute word 1). Returns a6 = the span routine. **No pattern** (1068Eh = 0; clears 10691h bit 7): mode 30h with 4946h if 107B1h ≠ 0, or 4976h if 107B1h = 0. If the drawing mode needs a software raster operation (10A69h bit 0), it uses mode 20h (100013h = 88h) with 4976h instead. **Pattern:** opens the engine window (4792h), sets 10691h bit 7 and clears 10658h and 1067Bh. With a software raster operation: mode 20h with 4A7Ah. Otherwise mode 01, plus 100015h := 11h if 107B2h ≠ 0, with 49F4h if 107B1h ≠ 0 or 4A7Ah if not. |
| 48CAh | 3BA6h, 3BC0h, 3CF0h, 3D2Ch, 3D46h, 3D94h, 3E3Ch, 3E9Eh, 3F46h, 4E12h, 5202h | d1 = y; 10691h bit 7; 10690h | Pattern row sync, only while a pattern fill is in progress: 10658h := y and 1067Bh := \|y\| mod pattern height. Keeps d0 and d1. |
| 48FCh | 3B76h, 3C2Ch, 3C34h, 4D22h, 4DA6h | (a2) = dx, 2(a2) = dy; a1 = destination | (a1) := dx/dy as a signed 16.16 number, or 0 if dx or dy is 0: an edge's inverse slope. Clobbers d3-d7. |
| 4946h | address loaded into a6 by 47FAh (484Ah); also compared at 51DCh | d1 = y, d2 = x1, d4 = x2 | Solid span, not clipped: position (x1, y), then op 0 with count x2-x1+1 (a horizontal run). |
| 4976h | address loaded into a6 by 47FAh (485Ch) | as for 4946h, plus the window, 10A68h, 10A69h, [10A6Ah] | Clipped span. Clips to the window (46A8h) and draws nothing in drawing mode 6. Without a software raster operation it uses the engine run (4948h). With one, for each pel it combines the colour (read from 100003h) with the pel through the raster-op routine [10A6Ah] and writes the result, stepping right. |
| 49F4h | address loaded into a6 by 47FAh (48AAh) | d1, d2, d4; 1067Bh, 10658h, 10690h, 1068Fh, 10684h | Pattern span, not clipped. If y has changed, moves to the next pattern row (1067Bh - 1, wrapping round). Then copies from the tile row (x mod w, 480 + row) onto the span: 40B6h, op 0, mode 01, at most 10684h - offset pels a copy. |
| 4A7Ah | address loaded into a6 by 47FAh (4892h, 48A2h) | as for 49F4h, plus the window, 10A68h, 10A69h, 107B2h | Clipped pattern span. Updates the pattern row as 49F4h does, clips (46A8h) and draws nothing in mode 6. Then runs 49F4h's copy loop, either with 40B6h or, when the drawing mode needs a software raster operation, with 4AFAh (using 4B32h if transparent, 4B38h if opaque). |
| 4AFAh | address loaded into a2 by 4A7Ah (4ACEh) | registers as for 40B6h; a0 = 4B32h or 4B38h; [10A6Ah] | Software pattern run. For each pel it reads the tile pel: a non-zero pel takes colour 100003h, and a zero pel goes to the routine at a0. The colour is combined with the destination pel through the raster-op routine [10A6Ah] and written back. Leaves the registers as 40B6h would. |
| 4B32h | address loaded into a0 by 4A7Ah (4ADCh, 4AE6h) | – | Continuations for 4AFAh: 4B32h (transparent: skips the pel) and 4B38h (opaque: colour := 100001h). 4B40h-4B6Ch is the rest of 4AFAh's loop. |
| 4B6Eh | – (command) | 1021Ah: x, y; 1067Ah | **Command: a vertex of an outline polygon.** Adds the vertex (4C5Ah) and clears 1067Ah bit 0. |
| 4B7Ch | – (command) | 1021Ah: x, y; 1067Ah | **Command: a vertex of a filled polygon.** Adds the vertex (4C5Ah) and sets 1067Ah bit 0. |
| 4B8Ah | – (command) | 1067Ah, 1065Ah | **Command: close the contour.** Appends its first two vertices, adds 1 to the contour count 1065Ah, sets 1067Ah bit 2 and clears bit 5, so that the next vertex starts a new contour. |
| 4BBCh | – (command) | 1067Ah | **Command: draw the polygon.** As an outline (4C0Ch) if 1067Ah bit 0 is clear, otherwise filled (falls into 4BC6h). |
| 4BC6h | 516Ch; falls in from 4BBCh | 10652h, 10672h, 1067Ah | **Fills the polygon.** If no contour was closed (bit 2 clear), it closes the first one (appends its first two vertices, 1065Ah + 1). 10660h := the start of the edge area, after the vertices. Runs 4CC2h, then empties the buffer: 1067Ah := 0, 10672h := [10652h]. |
| 4C0Ch | 4BC4h, 510Ch | [1067Ch]; 10A4Ch/10A4Dh | **Draws the polygon's outline.** 100001h/100003h := the line colours (attribute word 0). Draws lines (6D2Ah) between successive vertices of the contour at [1067Ch] and from the last back to the first, then empties the buffer (4BFAh). |
| 4C5Ah | 4B6Eh, 4B7Ch | 1021Ah; 1067Ah; 10672h, 10676h; 10796h/10798h | **Adds a polygon vertex.** Does nothing if 1067Ah bit 1 (overflow) is set. If no contour is open (bit 5 clear), starts one at [10672h] (1067Ch := its address, count 1, first vertex = the current point 10796h/10798h) and sets bit 5. If the buffer is past [10676h], sets bit 1. Otherwise converts the point (x, y) at 1021Ah (36B6h), appends it and adds 1 to the contour's count. |
| 4CC2h | 4BF6h | [1067Ch], 1065Ah contours | **Polygon scan conversion.** For each contour it computes the edges' dx/dy (48FCh) and builds a y-bucketed edge table after the vertices (4EBCh, 4F24h; 16-bit offsets from 10000h). Horizontal edges and local maxima are handled separately. If any contour has fewer than 3 vertices, it returns without drawing anything. It then sets up the fill (47FAh) and walks from the top bucket down to ymin (102CAh), drawing rows with 4FC0h and merging each bucket's edges into the x-sorted active list. Ends with 47D0h. |
| 4EBCh | 4D46h, 4D54h, 4D70h, 4D9Ah | d1 = row; a5 = free space; 10660h (head), 1065Eh (last used) | Finds or inserts the bucket for row d1 in the edge table. The table is a list sorted by decreasing y; new 8-byte records (y, last edge, edge list, next) are allocated at a5. Returns d0 = the bucket's offset and stores it in 1065Eh. |
| 4F24h | 4D84h, 4DC0h | d0 = bucket, d1 = end row, d2 = x (16.16), d3 = 0/1/2, d7 = horizontal flag, a3 → vertices, a6 → 1066Ah/1066Eh | Inserts edges into bucket d0's x-sorted list (2(bucket) keeps the last one inserted). d3 = 0 inserts one edge with slope (a6). d3 = 1 or 2 inserts both edges of a local maximum, ending at rows 2(a3) and A(a3), in x order. Uses 4F96h or 4FAAh. |
| 4F96h | address loaded into a2 by 4F24h (4F5Ch) | d0, d1, d2, d3, d7, a5 | Allocates a 14-byte edge record at a5 (x as a long, end row, slope as a long, flag, next) and links it at the head of bucket d0's list. Returns d4 = its offset. |
| 4FAAh | address loaded into a2 by 4F24h (4F54h) | as for 4F96h, plus d6 | The same, but links the record after record d6. |

#### Polygon scan conversion, rectangles, the matrix, circles and arcs (4FC0h–6737h)

| Address | Called from | Inputs | What it does |
| --- | --- | --- | --- |
| 4FC0h | 4E4Ah, 4EB2h (polygon fill 4CC2h); continuation 5092h | a0 = 10000h (edge records as 16-bit offsets), d0 = y-bucket header, d1 = scan line, d3 = lines left, a4 = work block 10662h, a5 = continuation, a6 = span routine; 102C6h, 102CAh | Polygon scan conversion, one line: walks the active edge list (record: 16.16 x, end y, 16.16 dx, horizontal flag, link) and draws a span through a6 between each pair of edges (a horizontal edge as its own span), skipping lines above [102C6h]. It then steps each x by dx, unlinks finished edges and re-sorts the list if the x order changed. Then d1 - 1 and exits through a5 (5092h = `dbra d3,4FC0h; rts`); below [102CAh] it sets 10691h bit 5 and returns. |
| 50FEh | – (command) | 1021Ah: x, y (words; longs if 107B0h ≠ 0); 1079Ah; 10A68h | Rectangle outline command: 52E8h builds the 4 corners from the current point to (x, y). Unless drawing mode 10A68h = 6 (no-op), it draws the closed polygon with 4C0Ch (lines 6D2Ah in the line colours 10A4Ch/10A4Dh). The current point moves to (x, y). |
| 5114h | – (command) | as 50FEh; 1068Eh (fill style), 102A7h | Filled rectangle command: 52E8h builds the corners. Without a matrix (102A7h = 0) it calls 51A4h; with one it fills the 4-vertex polygon (10672h += 12h, jmp 4BC6h). If 1068Eh = 0, a rectangle of zero width or height is drawn as a line in the area colours 10A4Eh/10A4Fh (6C8Ah). |
| 51A4h | 5160h (5114h), 53B2h (5380h) | polygon at [10652h]+2: corners 0 and 2 (device x, y words); 10212h; clip window | Filled axis-aligned rectangle. Area set-up 47FAh: colours 10A4Eh/10A4Fh, span routine a6. Solid unclipped fills (a6 = 4946h) go straight to the engine: up to 19 pels wide as one block (52ACh); wider ones as a partial 5-pel group, then the middle in groups (303014h = [10212h]+38h, 100005h = 88h), then a right partial (+30h, 100005h = 0). Other fills are clipped in y (46D6h) and drawn one line at a time through a6 (pattern phase from 48CAh). Ends with 47D0h; saves its registers. |
| 52ACh | 51E8h, 5238h, 527Eh | d1 = y, d2 = x, d5 = width (pels, or groups in group mode), d6 = rows | Engine block fill: waits for ready, sets the position (d2, d1) via 301000h+2x, 303050h := 400h + d5, 303028h := d6<<3 \| 2 (op 2: d6 rows going up). Keeps d2/d5/d6; uses a1. |
| 52E8h | 50FEh, 5114h | 1021Ah: x1, y1 (words, or longs if 107B0h ≠ 0); 1079Ah = last user point | Builds the rectangle polygon at [10652h]: count 4, then corners (x0,y0), (x0,y1), (x1,y1), (x1,y0), where (x0,y0) is 1079Ah. Stores (x1,y1) in 1079Ah, converts the corners in place to device coordinates (36B6h) and sets the current point 10796h/10798h to the (x1,y1) corner. |
| 5380h | – (command) | clip window 102C4h-102CAh; [10652h] | Fills the whole clip window: writes its 4 corners as a polygon at [10652h] and calls 51A4h (area colours or pattern). It takes no parameters, so it is probably a "clear viewport" command. Saves a0/a1. |
| 53BCh | – (command) | 1021Ah: byte f, byte g, then 16.16 longs up to [10214h] | Transform command. 102A6h := 2 (f = 0) or 3 (rows); 102A7h := g (≠ 0 turns the matrix on); 18DAh updates the identity flag 107B1h. If g bit 1 is set, the longs that follow are converted to floats (1D26h, then / 65536 by 383Ah) and stored column by column into the matrix 107C4h (rows at +0, +10h, +20h; 2 or 3 values a column). |
| 544Eh | 370Ch, 3760h, 3794h (point transforms 36B6h, 3742h, 3776h) | floats x, y just above the return address; 107AFh bit 2; 102A6h | Applies the affine matrix to the float point in place: 107F4h if 107AFh bit 2 is set, else 107C4h. For each row r < [102A6h] it computes m0*x + m1*y + m2, and the results replace x and y. 2-D only; with 102A6h = 3 it pushes one result more than it pops. |
| 54A8h | – | stack: floats cx, cy (popped); 107AFh bits 0-1; 10824h/10828h (sx, sy); 1082Ch (angle, 0.1 degree); 102A7h | Builds the second matrix 107F4h. If 107AFh bits 0 and 1 are both clear, it clears bit 2 (matrix off) and returns. Otherwise it sets bit 2 and stores a scale by (sx, sy) about (cx, cy); with bit 1, a rotation by [1082Ch]/10 degrees (DF4h) combined with that scale. If 102A7h ≠ 0 it then premultiplies the result by the user matrix 107C4h. Nothing in ROM sets 107AFh bits 0-1 or 10824h-1082Ch. |
| 569Eh | 37FCh (37AAh, the size transform used by the circle code 6A4h/6B4h) | floats on the stack (lengths); matrix as 544Eh; 102A6h | Scales each length in place by the length of its matrix column: arg_j * sqrt(m0j^2 + m1j^2) (1A7Eh), for j < [102A6h]. Same 3-row problem as 544Eh. |
| 56FCh | – | floats A, B, C, D at 4h-10h(a7); 10824h, 10828h | Computes C + (C-A)*[10824h] into 10h(a7) and D + (D-B)*[10828h] into 14h(a7), i.e. a point extrapolated from two points by the scale factors. Its exit returns through one of its arguments; nothing in the ROM calls it. |
| 5768h | – | d0 = float | Rounds the float in d0 to the nearest integer, halves away from zero (adds ±0.5 with 1E18h, converts with 1D62h) → d0; clobbers d7. |
| 57C4h | 5852h | long n on the stack (above the return address) | Integer square root rounded to nearest (non-restoring, 16 steps); the result replaces n. Ignores bits 31-30 of n. Saves d0-d3. |
| 582Eh | 5A14h, 5A2Ch, 5A46h, 5A5Eh | a0, a1 → points (x, y words) | Distance between the two points, sqrt(dx^2 + dy^2) rounded (57C4h), stored as a word in 10746h. Saves d0-d2. |
| 5864h | 71C8h (line width set-up 70C2h), 61C4h (61A0h) | 106F4h = radius, 106EAh = buffer | Midpoint circle, one octant: from (0, r) it steps x until x > y and stores one bit per step (1 = y also stepped) in longs from [106EAh], bit 0 first. Results: 106F2h step count, 1075Ch number of y steps - 1, 1074Ch address of the last long, 10740h its last bit, 106E9h a diagonal flag (FFh if the octant ended with x - y = 2). Used for the round line pen and for circles. |
| 58DEh | – | 10748h centre, 1075Eh point | Direction code from the centre to the point 1075Eh, stored in 10741h: bit 0 = \|dx\| ≥ \|dy\|, bit 1 = the point's y > the centre's, bit 2 = the point's x < the centre's. Nothing in ROM sets 1075Eh or reads 10741h. |
| 5920h | – | 10745h (the centre's outcode, as 3408h), 10748h, 106F4h, clip window | Circle-against-window test, result in 10742h. 0: the centre is inside and no window edge is within the radius (5984h). Otherwise 59EEh adds the corner bits, and the mask at 5798h for the outcode gives 1 (partly visible) or FFh (entirely outside). Nothing in ROM sets 10745h. |
| 5984h | 5930h | 10748h centre, 106F4h radius, clip window | Edge bits in 10743h: clears the corner bits (AND 55h), then sets bit 2 / 6 / 0 / 4 when the centre is nearer than the radius to the line y = ymin / y = ymax / x = xmax / x = xmin. |
| 59EEh | 595Ah | same | Corner bits: sets bit 1 / 3 / 5 / 7 of 10743h when the corner (xmax,ymin) / (xmin,ymin) / (xmin,ymax) / (xmax,ymax) is nearer than the radius (582Eh, scratch point 10750h). |
| 5A72h | 61C8h (61A0h) | 10748h, 106F4h, the bitmap from 5864h, [10754h] | Builds the circle's span table at [10754h]: one entry per screen line from y = 479 (ROM word 783Eh) down to y = 0 (ROM word 7842h). Each entry is (x offset from the centre, run length - 1) of the outline on that line, or 7FFFh,7FFFh where the circle doesn't reach. If the circle reaches beyond line 479 it skips in with 5C6Ch, then runs the octant walkers through the table at 57A4h. |
| 5B46h | table 57A4h (+0); own loop | bitmap walk state (a0, d0, d1, d2), d3 = offset, d5 = run, d6 = lines left, a1 = output | Octant 0 walker, from the circle's last line (several x steps a line): goes forwards through the bitmap, adds x steps to the run and stores (offset, length - 1) at each y step. Then it sets up a backward walk (5C96h) and continues into 5B9Ch. |
| 5B9Ch | table 57A4h (+4); own loop | as 5B46h | Octant 1 walker (one pel a line; offset + 1 on each set bit), bitmap backwards; then 5CBAh and continues into 5BCCh. |
| 5BCCh | table 57A4h (+8); own loop | as 5B46h | Octant 2 walker (one pel a line; offset - 1 on each set bit), forwards; then 5C96h and continues into 5C16h. |
| 5C16h | table 57A4h (+12); own loop | as 5B46h | Octant 3 walker (runs, back to offset 0), backwards; then fills the rest of the table with 7FFFh,7FFFh and returns. |
| 5C6Ch | 5B30h | (a2) = octant 0-3, d4 = lines to skip | Starts the table in the middle of the circle: sets up the bitmap walk (5C96h for odd octants, 5CBAh for even ones), runs the skip walker for octant (a2) from the table at 57B4h, then d5 := 0. |
| 5C96h | 5B98h, 5C12h, 5C72h | 1074Ch, 10740h, 106F2h | Set-up for a backward walk: a0 = last long, d1 = last bit - 1 (or bit 31 of the long before), d0 = that long, d2 = step count. |
| 5CBAh | 5A80h, 5BC8h, 5C7Ah | 106EAh, 106F2h | Set-up for a forward walk: a0 = [106EAh], d0 = first long, d1 = 0, d2 = step count. |
| 5CCCh | table 57B4h (+0); own loop | d4 = lines to skip | Skips d4 lines of octant 0 without output (forwards): offset d3 + 1 for each step, d4 - 1 for each set bit. |
| 5CEEh | table 57B4h (+4); own loop | same | Skip in octant 1 (backwards): d4 - 1 for each step, d3 + 1 for each set bit. |
| 5D10h | table 57B4h (+8); own loop | same | Skip in octant 2 (forwards): d4 - 1 for each step, d3 - 1 for each set bit. |
| 5D32h | table 57B4h (+12); own loop | same | Skip in octant 3 (backwards): d3 - 1 for each step, d4 - 1 for each set bit. |
| 5D54h | – | [111FCh] = arc record; 10748h; 106E8h (pen width); 10695h (line style); 10A69h; 10745h; d2/d7 from 61CEh | Draws one arc piece of the circle prepared by 61A0h. Record: word 0 negative = nothing; byte 1 bit 0 = right half (else left); words 2-8 = start (x, y) and end (x, y), 7FFFh = open. It sets up the pel mode (230Eh; 100013h = 88h for styled thin lines) or the wide pen (735Eh), and returns if the centre is outside the window on that side (10745h bits 0/1). The run routine (a6) depends on the half and on the piece's side of the centre line: 61D8h/6200h solid thin; 6228h, 62C0h, 635Ch, 63F8h styled or raster-op; 6490h, 64D4h, 651Ch, 6560h wide pen. A piece that crosses the centre line is drawn in two parts (111F9h/111FAh mark the join). Each part is walked by 5F84h. |
| 5F84h | 5E64h, 5F3Eh, 5F7Eh | a0 = arc record, a6, 10748h, [10754h] | Walks the span table from the piece's start line (word 4) for \|y1 - y0\| + 1 lines. Set-up: a1 = that line's entry, d3 = y, d4/d5 = its offset/length, a3 = 301000h. Then 5FD4h for the left half or 6066h for the right half. |
| 5FD4h | 5FC8h | as 5F84h; d0 = line count, d1 = centre | Left half: trims the first and last runs to the start/end x (unless 7FFFh), clips each run (60F0h) and calls a6 (d3 = y, d4 = x, d5 = count) for each line, y increasing. |
| 6066h | 5FCEh | same | Right half: the same with 614Ch, y decreasing. |
| 60F0h | 600Eh, 6058h | d1 = centre x, d4 = offset, d5 = length - 1 | Run on the left side, from x = centre - offset going left; clipped to [102C4h, 102C8h]. Returns d4 = the rightmost x, d5 = pel count (0 if outside). |
| 614Ch | 609Ch, 60E2h | same | Run on the right side, from x = centre + offset going right; clipped. Returns d4 = the leftmost x, d5 = count. |
| 61A0h | – | [10676h] (buffer), 106F4h radius, 10748h centre | Circle set-up: span table 10754h := [10676h] + 400h; bitmap 106EAh := just after its 480 entries. Then builds the octant bitmap (5864h) and the span table (5A72h). |
| 61CEh | – | 10698h | d2 := line-style pattern [10698h], d7 := 0 (pattern bit number). The set-up for 5D54h, whose styled run routines test bit d7 of d2. |
| 61D8h | a6 target (set at 5DE6h); own wait loop | d3 = y, d4 = x, d5 = count | Solid thin run, left half: sets the position (d4, d3), 303050h := C00h + d5, and one write to the pel port 302001h draws the run. The extra 800h presumably makes the run go left (6200h, the right-half routine, uses 400h). |
| 6200h | a6 target (set at 5EC0h); own wait loop | same | Solid thin run, right half: as 61D8h with 303050h := 400h + d5. |
| 6228h | a6 target (set at 5E28h, 5E54h) | d2 = pattern, d7 = bit number, d3/d4/d5; 10696h pattern length; 107B2h; 10A69h; 111F9h | Styled thin run going left from (d4, d3), left half above the centre line, through 30200Bh (x - 1 step). Pattern bit 1 writes the colour in 100003h. Pattern bit 0 writes 100001h, or with 107B2h set (transparent) only steps. In raster-op mode (10A69h bit 0) it uses 65E6h instead. If 111F9h is set it clears it and skips the first pel. |
| 62C0h | a6 target (set by 5D54h) | as 6228h | Styled thin run going right from d4 − d5 + 1 (30201Fh; raster op 660Eh): left half, below the centre line. |
| 635Ch | a6 target (set by 5D54h) | as 6228h | Styled thin run going left from d4 + d5 − 1 (30200Bh; raster op 65E6h): right half, above the centre line. |
| 63F8h | a6 target (set by 5D54h) | as 6228h | Styled thin run going right from d4: right half, below the centre line. |
| 6490h | a6 target (set by 5D54h) | as 6228h; 111FAh; [10738h] | Wide-pen run, left half above the centre line: starts with 65A8h if 111FAh ≠ 0; at each pel stamps the pen outline (7348h) and steps x − 1. At the end of the run it moves to the next line straight (302029h, 302079h) or diagonally (302033h, 302047h, 302083h, 302097h), as the next span-table entry has the same offset or not. |
| 64D4h | a6 target (set by 5D54h) | as 6228h | As 6490h: left half below the centre line, stepping x + 1. |
| 651Ch | a6 target (set by 5D54h) | as 6228h | As 6490h: right half below the centre line, stepping x + 1. |
| 6560h | a6 target (set by 5D54h) | as 6228h | As 6490h: right half above the centre line, stepping x − 1. |
| 65A8h | 649Ah, 64E2h, 6526h, 656Eh (the wide-pen runs) | d4 = x, d3 = y, 111FAh | Starts a wide-pen arc piece: 11204h/11206h := (x, y). If 111FAh = 1 it first draws the whole pen there (7468h, probably the disc). Then it moves the engine position up half the pen width (7438h through 302029h) and sets 111FAh := 0. Saves all registers. |
| 65E6h | 6272h, 62A6h, 63AAh, 63DEh | d0 = source colour; [10A6Ah] = logic routine; 10A68h | Software raster op on the current pel: reads it (302001h), d1 := [10A6Ah](d0, d1), writes it back stepping x - 1 (30200Bh). In drawing mode 6 (no-op) it does nothing, and the position doesn't step either. |
| 660Eh | 630Eh, 6342h, 6442h, 6476h | same | As 65E6h, stepping x + 1 (30201Fh). |
| 6636h | – | 10766h bits 0-4; 10748h | Plots up to five pels around 10748h, one for each set bit 0-4 of 10766h: centre, (x+1, y), (x, y-1), (x-1, y), (x, y+1), each with 66B0h. Leaves 10748h at (x, y+1). Nothing in ROM sets 10766h. |
| 66B0h | 6646h, 665Ah, 6674h, 668Eh, 66A8h | a1 → point (10748h) | Plots the pel at (a1) with 7546h: only inside the clip window, in the drawing colour or through the raster op. Saves d0/a1. |
| 66C0h | – (command) | 1021Ah: byte i, word w | Attribute command. 107B2h := bit 7 of i (transparent background, used by the run routines). w (background << 8 \| colour) goes to word i & 7Fh of 10A5Ah (i & 7Fh = 7Fh: all 7 words). It also goes to the same word of 10A4Ch, the pairs actually used (10A4Ch/Dh lines, 10A4Eh/Fh areas), inverted in mode 0Dh, unless drawing mode 10A68h is 1 or 10h, where 6738h forces them to 0 or FFFFh. With bit 7 set the words land 200h too low, in the colour table's copy at 1084Ch. |

#### Drawing modes, block copies, lines, points, text, the window and viewport, the rubber band (6738h–7FFFh)

| Address | Called from | Inputs | What it does |
| --- | --- | --- | --- |
| 6738h | – (command) | 1021Ah m (byte, 1-12h), 1021Bh t (byte); 10A5Ah-10A67h; table 10A70h | **Set drawing (logic) mode.** Returns at once unless 1 ≤ m ≤ 12h. 10A68h := m, 10A6Eh := t (the "transparent" source colour of modes 11h/12h), 10A6Ah := [10A70h + 4(m-1)] (per-pel logic function). Rebuilds attribute words 10A4Ch-10A59h from 10A5Ah: all 0000h for m=1, inverted for 0Dh, all FFFFh for 10h, copied otherwise. 10A69h bit 0 (read-modify-write needed) := 1 unless m is 1, 4, 6, 0Dh or 10h. Then 720Ah. 67D4h is code too: `clr.b d1; rts` = logic function "0"; 67D6h alone (`rts`) = "D". |
| 67D8h | table 10A70h (filled by the loaded program) | d0 = S, d1 = D | Logic functions, result in d1 (low 4 bits count): 67D8h S AND NOT D; 67DAh S AND D; 67DEh S (copy: the default function, see 6848h). |
| 67E2h | table 10A70h | d0 = S, d1 = D | 67E2h NOT S AND D (clobbers d0); 67E8h D (`rts`); 67EAh S XOR D. |
| 67EEh | table 10A70h | d0 = S, d1 = D | 67EEh S OR NOT D; 67F0h S OR D. |
| 67F4h | table 10A70h | d0 = S, d1 = D | More logic functions, result in d1: 67F4h NOT(S OR D); 67F6h NOT D; 67FAh NOT(S XOR D); 6800h NOT S; 6806h NOT S OR D; 680Ch NOT(S AND D); 6812h 0Fh (all ones); 6818h transparent stencil: [100003h] if (S AND 0Fh) ≠ [10A6Eh], else D; 682Ch opaque stencil: [100003h] if S ≠ [10A6Eh], else [100001h]. |
| 6848h | – | – | Resets the drawing state: 10A69h := 0, drawing mode 10A68h := 4, logic function 10A6Ah := 67DEh (copy), all 7 attribute words of 10A5Ah and 10A4Ch := 0007h (colour 7 on 0). Keeps the registers. Perhaps a command. |
| 688Ah | – (command) | a0 → the parameters, which must be at 1021Ah: x1, y1, x2, y2, x3, y3 (words), then flags, n, colour (bytes); scratch at 1022Eh and 10236h | **Command: block copy or scroll.** Copies the rectangle x1,y1–x2,y2 so that corner 1 lands at x3,y3, n + 1 times over. Flags: bit 0 copies column by column instead of row by row; bit 1 says n is there; bit 2 fills the strip the copy uncovers (696Ch) with the colour. If the drawing mode's bit is set in the mask [10AB8h] the engine copies (6AC4h, set up by 6B76h for mode 1, 6B88h for 4, 6BFEh/6C06h for 11h/12h, otherwise 6BECh); if not, the software copy 69E2h uses the logic function. Waits for the engine to finish. |
| 696Ch | 68B6h (in 688Ah) | a0 → x1,y1,x2,y2,x3,y3; a6 → result | Rectangle (x1,y1,x2,y2) that the copy uncovers, stored at a6 for 2268h: if x3 = x1, a vertical move by y1-y3 (strip at the bottom or top, the move's height); else a horizontal move by x1-x3 (strip at the right or left, full height). Keeps d5. |
| 69E2h | 68F4h | a0 logic function, a1 → scratch, a6 strip, d2/d3 width/height, d4 repeat, d5 fill colour, d7 flags | Software copy driver. Rows: stepping port 30201Fh (right) or 30200Bh (left, bit 8), next row ±1 (-1 if bit 9). Columns (flag bit 0): 302079h (down) or 302029h (up, bit 9), next column ±1. For each repetition reloads the source (1021Ah) and destination (10222h) corners, runs 6A52h, then fills the strip with colour d5 (2268h) if flag bit 2. |
| 6A52h | 6A38h | a0 logic function, a1 → src x,y, dest x,y; a2 → coordinate to advance; a3 stepping port; d2 run length; d3 runs; d6 ±1; [10652h] buffer | One software copy: engine mode 20h with 100013h = 88h (230Eh). Per run: positions at the source and reads d2 pels through the stepping port into the buffer at [10652h]; positions at the destination and for each pel writes f(buffer pel, pel read at 302001h) through the stepping port; then advances source and destination by d6. |
| 6AC4h | 6954h | a0 set-up routine, a1 scratch, d2/d3, d4, d5, d7 | Engine copy driver. 303050h word: run length + 400h for row runs (C00h if leftward, bit 8), or + 800h for column runs going up (bit 9), + 0 down. 303028h word: runs << 3 \| op: rows 6 (next row down) or 2 (up, bit 9); columns 0 (next column right) or 4 (left, bit 8). Per repetition reloads the corners from 1021Ah/10222h, 6B3Ah, then optional strip fill (2268h). |
| 6B3Ah | 6B20h | a0 set-up routine, a1 → src x,y, dest x,y; d2, d3 | Calls the set-up routine (d0 = [10A6Eh]), sets the second point (y to 300000h+2x) to the source and the current position (301000h+2x) to the destination, 303050h := d2, 303028h := d3 (starts the copy, doesn't wait). |
| 6B76h | pointer at 693Ah (688Ah, mode 1) | – | Copy set-up for mode 1: 2346h with d7 = 0000h: engine mode 05, 100007h := 0, 100013h := 0 (result 0). |
| 6B88h | pointer at 6948h (688Ah, mode 4) | d2 = 303050h word | Copy set-up for mode 4 (copy): full-width runs (640 pels) switch to 5-pel groups: run := 128, 303014h := [10212h] OR 0Bh, 100005h := 33h. Otherwise 2346h: mode 05, 100007h := 0Fh, 100013h := 0. (6BD6h: two dead bytes after the rts.). |
| 6BECh | pointer at 6950h (688Ah) | – | Copy set-up for any other mode the mask [10AB8h] marks as engine-capable: 2346h, mode 05, 100007h := 0Fh, 100013h := 44h. |
| 6BFEh | pointer at 6924h (688Ah, mode 11h); entry 6C06h: pointer at 692Ch (mode 12h) | [10A6Eh] | 6BFEh: 100015h := 11h, then falls into 6C06h: 2388h with d7 = [10A6Eh]: engine mode 01, 100005h := 11h, 100007h := t. 2388h also clears 100015h, so the 11h written by 6BFEh is lost. |
| 6C14h | – (command) | 1021Ah x, y (words, or 16.16 longs if 107B0h); 10796h; 10A68h; 10A4Ch | **Line to (x,y)** (confirmed). 10A69h bit 1 := 0; raw point → 1079Ah; transformed in place (36B6h). Unless mode 6, waits for the engine, 100001h/100003h := attribute word 0, clips and draws from the current point (6C8Ah). Current point 10796h := the transformed end point. |
| 6C8Ah | 6C7Ch, 6D34h, 6D42h, 519Ch | a2, a3 → end points; 102C4h-102CAh; [106E4h] | Clips the segment (3408h, in place) and if any of it is left draws it with the line primitive [106E4h]; 102A8h := clip result (0 = drawn). Restores both end points and a2/a3. |
| 6CB4h | – (command) | 1021Ah x, y (words); 102FEh, 10300h; 10796h | **Line, not a point**: from the current point to (x + [102FEh], [10300h] - y), i.e. translation only (no scaling, no 32-bit form, no mode-6 check). 10A69h bit 1 := 0, raw x,y → 1079Ah, clip (3408h; 102A8h := result), colours from attribute word 0, draws with [106E4h]; current point := the new point. Companion of 75FCh. |
| 6D2Ah | 4C42h, 4C52h (polygon outline 4C0Ch) | a2, a3 → edge start, end | One polygon edge. Direct modes: 6C8Ah. Read-modify-write modes: 10A69h bit 1 := 1 (6E96h then leaves out both end points), 6C8Ah, then plots the edge's start point once (7546h), so shared vertices are not XORed twice. Keeps d0. |
| 6D54h | pointer: 720Ah (722Ah); also loaded at 5196h | a2, a3 | Line primitive: solid 1-pel line by the engine: 6FCCh, then 303028h := d3. |
| 6D62h | pointer: 720Ah (7236h) | a2, a3; 10695h-10698h; 107B2h; 100001h/100003h | Line primitive: styled 1-pel line by the engine (direct modes). If 107B2h (transparent background) goes to 6E96h. Else 6FCCh, then one engine command per pel (303028h = 2<<3 \| op, the last 1<<3 \| op), switching 100003h between the drawing colour (pattern bit 1) and 100001h (bit 0). Pattern [10698h], length [10696h], phase tied to the screen: x mod L for x-major lines, (479 - y) mod L (479 from 783Eh) for y-major, counting down for leftward x-major lines. Restores 100003h. No wait for 303015h between the per-pel commands. |
| 6E16h | pointer: 720Ah (724Eh); 6E96h: pointer 7242h and 6D68h | a2, a3; 106E8h, 10693h/10694h; 10695h; 10A68h; 10A69h; 10A6Ah | **6E16h** line primitive, thick line: 702Ah; pen width 10694h (x-major) or 10693h (y-major) put in 106E8h for 740Eh (filled disc at the start, then position at its top); then Bresenham steps (6E74h loop, ports from 7078h), stamping the pen outline (7348h) after each step. **6E74h** Bresenham loop shared with 6E96h. **6E96h** line primitive, software 1-pel line (read-modify-write modes, or styled with transparent background): position at the start, per-pel routine on 302001h: solid XOR (mode 7) 6F78h `eor.b d6,(a5)`; solid NOT D (0Bh) 6F7Ch `not.b (a5)`; horizontal/vertical lines in those two modes go to the engine instead (77B8h, operand FFh for NOT D); other modes 6F80h; styled 6F92h (horizontal/vertical styled XOR/NOT then 780Ah). Mode 20h, 100013h = 88h. With 10A69h bit 1 set both end points are left out. (6E72h: dead NOP.). |
| 6F80h | pointer at 6F06h (6E96h) | d6 colour, a4 logic function, a5 = 302001h | Per-pel plot: pel := f(d6, pel); keeps the Bresenham terms in the high halves of d0/d1. |
| 6F92h | pointers at 6F0Eh, 6F4Ch (6E96h) | d4 pattern, d5 count, d6 colour, a4 function, 107B2h, 100001h | Per-pel plot for styled lines: next pattern bit (LSB first): 1 → f(colour, pel); 0 → nothing if 107B2h (transparent), else f([100001h], pel). Reloads [10698h]/[10696h] every L pels. (6FA8h: two dead bytes.). |
| 6FCCh | 6D54h, 6D6Ch | a2, a3 | Loads the engine for a line (confirmed): 702Ah, waits, 303014h := [10212h]+10h, 100005h := 0, 100013h := 0, 303050h := 0, current position := start (a2), 303140h/303280h/303800h := d0/d1/d2. Returns d3 = the start command (not written). |
| 702Ah | 6E16h, 6E96h, 6FCCh, 7BECh | a2, a3 → points | Bresenham set-up (confirmed). Swaps a2/a3 so a2 is the lower point (larger y): lines are drawn upward. Returns d0 = minor delta (+400h if y-major), d1 = major - minor, d2 = major/2, d3 = (major+1) << 3 \| 1 (x increasing) or 3 (decreasing), d6/d5 = major/minor step (±1); 10762h := 400h if y-major, else 0. |
| 7078h | 6E66h, 6E9Ch | d0 bit 10, d3 bit 1 | Octant choice (confirmed): clears d0 bit 10 and picks the stepping ports for a software line: a0 = straight step (30201Fh right / 30200Bh left if x-major; 302029h up if y-major), a1 = diagonal (302047h up-right / 302033h up-left). |
| 70C2h | – (command) | 1021Ah width w (word, or long if 107B0h), then style s, length L (bytes), pattern (long) | **Line style and width** (confirmed). 10695h := s (0-12, larger → 0). s = 0: solid, pattern FFFFFFFFh, length 20h. s = 1-12: entry s of the RAM table 1069Ch (6 bytes each); if L ≠ 0 it is redefined first (length L, the pattern bit-reversed: sent MSB first, used LSB first). 10696h/10698h := length/pattern. Width: 68Ch converts w to device x/y sizes 1076Ch/1076Eh, each limited to 7Fh and made odd → 10693h (also 106E8h) and 10694h; if 10694h ≠ 1, builds the round pen: radius 106E8h/2 → 5864h (circle octant into [10652h]) → 7258h (codes at 106F6h); 10736h := code count, 10738h := [10676h]+20h. Clears 1067Ah bit 4; 720Ah. |
| 720Ah | 67CCh, 7202h | 106E8h; 10A69h bit 0; 10695h | Selects the line primitive [106E4h]: width ≠ 1 → 6E16h (thick); else read-modify-write mode → 6E96h; else solid → 6D54h, styled → 6D62h. |
| 7258h | 71D8h | [106EAh] octant bits, 106F2h count, 106E9h; output [106EEh] | Turns 5864h's octant (one bit a step, 1 = diagonal) into 2-bit step codes for a quarter circle, 16 a long: the octant in order (01 straight, 11 diagonal), one extra diagonal unless 106E9h ≠ 0, then the octant mirrored (10 straight, 11 diagonal); 10764h := number of codes. Keeps registers. |
| 7348h | pointer at 6E62h (6E16h); jsr from 64A6h, 64B6h, 64EEh, 64FEh, 6532h, 6542h, 657Ah, 658Ah (the wide-pen runs) | [10738h] port list, [1073Ch] count-1 | Stamps the pen outline: writes d0 through each stepping-port address in the list, walking once round the circle from its top and back, so one pel is set at each outline point (mode 20h with 100013h = 0: the drawing colour is written, d0 is ignored). |
| 735Eh | 5D9Ah, 7412h | 1067Ah bit 4; 106F6h codes; 10736h; [10676h] | Unless 1067Ah bit 4 is set, expands the quarter-circle codes into the whole outline as a list of stepping-port addresses at [10676h]+20h: four quadrants, clockwise from the top (right/down, down/left, left/up, up/right); a diagonal code gives two straight steps. 1073Ch := entries - 1. |
| 740Eh | 6E50h | a2 start point; 106E8h | Thick-line start: 735Eh; mode 20h with 100013h = 0 (230Eh); filled disc at a2 (7468h); position at the disc's top (7438h with 302029h). Keeps all registers. |
| 7438h | 742Ch, 7498h, 74B6h, 65D4h | a2 → point; a1 stepping port; 106E8h | Current position := (a2), 303050h := 0, then reads port a1 [106E8h]/2 times: moves r pels that way. |
| 7468h | 7420h, 65C8h | a2 centre; 106E8h diameter w; 106F6h codes; 10736h | Filled disc (round end of a thick line): for the right half then the left, starts at the top (7438h) and walks the quarter-circle codes, writing one pel a step through the right/left, down and diagonal ports with 303050h := the current chord (w, less 2 for each line it goes down); so each write apparently fills that many pels downward (inference). Writes the stray d4 as data (ignored in this mode). |
| 751Ch | – (command) | 1021Ah x, y (words or 16.16); 10A4Ch | **Point**: waits for the engine, 100001h/100003h := attribute word 0, current point := transformed (x,y) (75CCh), then plots it (falls into 7546h). No mode-6 check. |
| 7546h | 66B4h, 6D4Ah (and 751Ch) | a1 → x:y; 102C4h-102CAh; 10A69h; [10A6Ah] | Plots one pel if it lies in the clip window (else returns the outcode in d0): mode 20h, 100013h = 0, position := (a1); direct modes write any byte (the colour register is used); read-modify-write modes set 100013h := 88h and write f([100003h], pel). |
| 75CCh | 7540h | 1021Ah; 107B0h | Current point := the parameter point: raw (1 long, or 2 if 107B0h) → 1079Ah, transformed into 10796h (36B6h). |
| 75FCh | – (command) | 1021Ah x, y (words); 102FEh, 10300h | **Move** (confirmed): 1079Ah := raw x,y; current point 10796h := (x + [102FEh], [10300h] - y). Translation only, 16-bit only. |
| 7624h | – | a1 → x:y; 102C4h-102CAh | Outcode of (a1) against the clip window: d0 bit 3 y < ymin, bit 2 y > ymax, bit 0 x < xmin, bit 1 x > xmax. A copy of 7546h's first part; nothing uses it. |
| 7658h | 484h (request 05h) | mailbox bytes 2-4 (via 76DCh) | **Host request 05h** (confirmed): offset = (b2 << 8 \| b3)/2, ignored unless 0-7CFh; 107AAh := 8 x (offset mod 80), 107ACh := 16 x (offset div 80) + 55 (the cell's bottom line); waits, 100001h := 0, 100003h := 7; draws character b4 with 17AEh. |
| 76DCh | 7658h | 68005h, 68007h, 68009h | Copies mailbox bytes 2, 3, 4 to 1021Ah-1021Ch. |
| 76FCh | 422h (power-on; "7704h" is its own wait loop) | – | Start-up screen (confirmed): 3B06h (palette entry 0 := 000, screen cleared to 0 by 22D2h); 100001h := 0, 100003h := 7; text position (0, 479); walks the message at 7776h-77B5h with the glyph call replaced by three NOPs (7754h-7758h), only stepping x by 8, so nothing is drawn; SCN2674 command 29h, 10000Fh := FFh. 7776h-77B7h is data: " Please insure that VERT.COM is included in your CONFIG.SYS file", "$", 00h. |
| 77B8h | 6ED4h, 6EFAh | a2, a3; d3 (from 702Ah); d6 operand | Horizontal or vertical XOR line by the engine: mode 05 (2346h), 100007h := d6 (drawing colour, or FFh for NOT D), 100013h := 66h; second point and current position := start; 303050h := 400h if vertical (same x), else 0; 303028h := d3. |
| 780Ah | 6F6Ch (7838h is its loop) | d3 count, d4/d5 pattern, d6 colour, a0 step port, a5 = 302001h, 10A68h | Styled XOR (mode 7: `eor d6`) or NOT D (other modes, used for 0Bh) for horizontal/vertical lines: for each pattern bit 1 changes the pel at the current position, then steps through a0. Plots before stepping although 6E96h already did the first pel: off by one. |
| 7844h | – (command) | 1021Ah: f (byte) | **Command: coordinate size.** 107B0h := f (0: 16-bit words; otherwise 16.16 longs). Only when f ≠ 0 does it call 18DAh to re-select the transform routines. |
| 7858h | – (command) | 1021Ah: f (byte) | **Command: parameter scaling on or off.** 10692h := f. While it is set, D1Eh scales the parameters by [10646h] and [10648h]. |
| 7864h | 7A7Ah (7A3Ah), 7B30h (7A80h); also a command | 1021Ah m; 102B4h-102BAh viewport | **Viewport clipping mode** (confirmed): 107AEh := m; 18DAh. m = 0: 10212h bit 12 set (787Eh), engine and software windows = full screen (783Ch). m = 3: bit 12 cleared (78A0h), engine window = viewport, software window = full screen. Other m: bit 12 set, both = viewport. Engine window loaded by 470Ah and kept (x in engine form) at 102BCh-102C2h; software window 102C4h-102CAh. Bit 12 is probably the engine's clip enable (4792h/47DAh open and restore the window only when it is set). |
| 78E8h | 7A2Eh, 7A6Ch; also 7B24h (7A80h) | 102DEh/102EEh viewport/window as floats; 102A6h (2 or 3 axes); 102ACh, 102B4h; 107B0h | Window-to-viewport transform: per axis scale := (v2 - v1)/(w2 - w1) as IEEE singles at 102CEh (x) and 102D2h (y, sign flipped: y up); 102D6h/102DAh := the same as 16.16 (3858h x 65536, 1D62h to integer); 102CCh := 1 if they differ; offsets 102FEh := vx1 - wx1, 10300h := vy1 + wy1 (the fast path x + [102FEh], [10300h] - y). Current point 10796h and 107AAh := (vx1, vy1); 1079Ah := (wx1, wy1) (as 16.16 if 107B0h). |
| 79E6h | – (command) | 1021Ah to [10214h]: x1, y1, x2, y2 (words, or 16.16 longs rounded to nearest); 107B0h | **Window** (confirmed): copies to 102ACh-102B2h, floats at 102EEh (D76h), 78E8h, 18DAh. World coordinates: not scaled or flipped; the count isn't checked. |
| 7A3Ah | – (command) | 1021Ah to [10214h]: 4 words; 10692h, 10644h; 107AEh | **Command: the viewport.** D1Eh (optional scaling, y flip), copies the words to 102B4h–102BAh and as floats to 102DEh, 78E8h, then reapplies the clipping mode [107AEh] (7864h). |
| 7A80h | – | – | Resets the coordinate system: 102A7h, 107AFh, 10692h, 107B0h := 0, 107B1h := 1; software window (0, 479, 639, 0); viewport (0, 479, 639, 0) and window (0, 0, 639, 479) with their floats; 78E8h; clipping mode 0 (7864h). So by default 1 unit is 1 pel, y up from the bottom left. Perhaps a command. |
| 7B36h | – (command) | 1021Ah: x, y (words), t (byte) | **Command: the graphics cursor's position and rubber band.** Erases the cursor (42EAh) and the old band (type [10326h]: 1 → 7C34h, 2 or 3 → 7E0Ch). The new position goes to 1068Ah (E2Eh: y flip) and is clamped (456Ch). 10326h := t: 0 sets the anchor 10322h to the position; 1 draws a dashed line from the anchor (7BB6h); 2 a dashed box and 3 or more a solid box (7D04h). Redraws the cursor (41A0h). |
| 7BB6h | 7B96h (in 7B36h) | 1068Ah cursor, 10322h anchor; 10A54h/10A55h | Rubber-band line: opens the engine's clip window (4792h), colours := attribute word 4, Bresenham set-up (702Ah), set-up saved at 10302h-10319h; draws a dashed line (2 pels foreground, 2 background) while saving the pels under it to off-screen memory (7C56h with 7CBAh); 47DAh restores the clip window. |
| 7C34h | 7B4Ah (in 7B36h) | 10302h-10319h | Erases the rubber-band line: 4792h, reloads the saved set-up, 7C56h with 7CECh (puts the saved pels back), 47DAh. |
| 7C56h | 7C28h, 7C4Ah | a2 → start (restored at the end), a5/a6 → its minor/major coordinate, d2 error, d5 minor:major steps, d6 minor:major deltas, a3 per-pel routine | Walks the line with Bresenham on explicit coordinates and calls (a3) for each of its major+1 pels, with a0 = 301000h, a1 = 302001h and a save-area pel at x = d4 (320-575) and y = a4 (506 upward), in the bitmap's hidden lines. Mode 20h, 100013h = 88h. |
| 7CBAh | pointer at 7C24h (7BB6h) | a2 point, d3 dash phase, d4/a4 save pel | Per pel: reads the pel at (a2), writes [100003h] (phase 0-1) or [100001h] (phase 2-3) there, phase := (phase + 1) mod 4, stores the old pel at (d4, a4). |
| 7CECh | pointer at 7C46h (7C34h) | a2, d4/a4 | Per pel: reads the saved pel at (d4, a4) and writes it back at (a2). |
| 7D04h | 7B9Eh (in 7B36h) | 10322h anchor, 1068Ah cursor, 10326h type; 10A54h/10A55h | Rubber-band box: rectangle → 1031Ah (xmin, ymax, xmax, ymin); 4792h; saves the edge lines (7E20h); colours := attribute word 4, mode 02 (2402h); draws the left, top, right and bottom edges in pattern chunks of up to 8 pels (7F8Ah/7F48h) with pattern 33h (type 2: dashed) or FFh (other types: solid), then the corner pel (xmax, ymax) (mode 20h); 47DAh. |
| 7E0Ch | 7B5Eh (in 7B36h) | 1031Ah | Erases the box: 4792h, 7EB4h, 47DAh. |
| 7E20h | 7D3Eh | a0 = 1031Ah rectangle | Saves what the box will cover, with engine copies (455Ah: mode 05, 100013h = 44h, 100007h = 0; 40B6h): the whole screen columns xmin and xmax (24 pieces of 20 lines) to x 344-367 and 368-391, y 480-499, and the whole rows ymin and ymax (4 pieces of 160 pels) to x 320-479, y 504-507 and 508-511: the bitmap's hidden lines. |
| 7EB4h | 7E12h | a0 = 1031Ah | The reverse copies: puts columns xmin, xmax and rows ymin, ymax back from that off-screen area. |
| 7F48h | 7DBEh, 7DE0h (7F86h is its loop) | d0 x, d1 y, d2 length, d5 303050h word, a1 = 301000h | Horizontal pattern run in chunks of up to 8 pels: wait, position (x, y), 303050h := d5 (400h \| pattern), 303028h := n << 3 \| 0; x += n. |
| 7F8Ah | 7DAEh, 7DD0h | as 7F48h | Vertical run, the same with 303050h := pattern (no 400h) and op 2, y += n (downward). Sets the position once before the first wait (harmless here). |

**Data in the M-16's ROM:**

- E62h–E81h: the test pattern's colours. E82h–EADh: the table of the 11
  self-tests for `50 n`.
- 1B04h–1B4Fh: the floating point's constants: the series for cos (5
  terms), sin (5) and tan (4 and 4), and 1/(2π).
- 2439h–2C38h: an 8 × 16 font of 128 characters, 16 bytes each, with the
  bits mirrored. 2C39h–2C47h looks like one more character, out of
  17AEh's reach.
- 2C48h–32F3h: a stroke font. 97 offsets at 2CA0h, relative to 2C50h,
  point at the strokes from 2D62h, probably for characters 20h–80h.
  Nothing in the ROM reads it.
- 39BEh–39DDh: the default colours, 16 words of 0RGB.
- 3A08h–3A16h: the SCN2674's initialisation registers.
- 5798h–57C3h: the circle clipping's outcode masks, then the jump tables of
  the span walkers (57A4h) and the skip walkers (57B4h).
- 7776h–77B7h: the message " Please insure that VERT.COM is included in
  your CONFIG.SYS file", ending in `$`, which the ROM no longer shows.
- 783Ch–7843h: the screen rectangle: 0, 479, 639, 0.
- 7FCEh: C0h, which makes the ROM's bytes XOR to 0 for its self-test; then
  zeros.

## Bugs and loose ends

**In the shared library** (so in both ROMs):

- Overflow always gives +inf. The overflow exit (in 1596h/20CEh) uses
  `ROR`, where `ROXR` would bring in the sign.
- Multiply (1382h/1EBAh) gives NaN for a finite number times an infinity
  that was pushed first. It tests d1 where it means d3.
- floor as a float (128Eh/1DC6h) is wrong for abs(x) < 1: it gives −1.0
  below 0.5 (0 included) and 0 from 0.5 to 1, whatever the sign. Its
  `ADDQ` to an address register sets no flags.
- The M-16E's copy keeps its status at 1666h–1669h, and its rectangle and
  clear routines write to 7ACh–7ADh: all in ROM.

**In the M-16's ROM:**

- D1Eh scales y parameters with the x factor: its `CMP.B` compares the
  wrong byte.
- DC0h, and so reply 332Ah, gives 0 for x ≥ [10646h]/2: its `DIVS`
  overflows.
- `50 n` with n = 11–13 or 80h–FFh jumps through code bytes: F6Eh's
  compare is signed, and the table holds 11 entries.
- The RAM test (at power-on, and for `50 01` and `50 04`) leaves 55h in
  every variable, so 10644h turns the y flip on. `50 01` and `50 04` also
  wipe any loaded program.
- Relative sizes, such as circle radii, are never scaled while a matrix is
  in use: 35D6h has `BNE` for `BEQ`.
- The fixed-point multiply 3946h is sometimes 1 too small: `ASR` for `LSR`.
- Three coordinates (102A6h = 3) can't work: 544Eh and 569Eh push one
  result more than they pop, and 35A0h scales a d7 that nothing loads.
- The attribute command 66C0h stores 200h too low, in the colour table's
  copy, when bit 7 of i (transparent background) is set.
- A bitmap cursor clipped at the bottom copies the wrong number of rows
  (456Ch), and 4134h clips a new cursor with the old size.
- 41D2h draws the crosshair 37 times over.
- Styled XOR or NOT lines that are horizontal or vertical treat their first
  pel twice and miss the last (780Ah).
- Mode 11h copies by the engine come out opaque: 6BFEh sets 100015h, then
  calls 2388h, which clears it.
- 7B36h draws a box for a rubber band of type 4 or more but never erases
  it.
- A polygon is not drawn at all if any contour has fewer than 3 vertices
  (4CC2h). An outline shows only the last contour (4C0Ch).
- Recalling a fill pattern slot that holds width 0 divides by zero (3FE2h).
- With 32-bit coordinates, 790h keeps only the x of the new current point,
  and 6C2h turns a radius of 0 into a large negative number.
- Interrupt 255 (33F8h) loses a0 before its handler runs.
- 56FCh returns through one of its arguments. Nothing calls it.

**In the M-16E's ROM:**

- The CRTC handler DBEh jumps through code for register 12h, and for a
  register above 12h returns through a corrupt frame.
- 19FCh loads one register more than its table holds, so R14 gets 42h.
