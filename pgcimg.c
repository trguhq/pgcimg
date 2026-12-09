/*
 * PGCIMG - show BMP, PNG and JPEG pictures on an IBM Professional Graphics
 * Controller (PGC) or a Matrox PG board, from MS-DOS.
 *
 * Copyright (c) 2026 trguhq.  MIT License: see LICENSE.
 *
 * Boards:
 *   - IBM PGC and PGC-compatible boards (Matrox PG-640, PG-640A, PG-1280,
 *     SM-640; VMI Image Manager 1024), through the PGC communication area
 *     at C6000h or C6400h;
 *   - Matrox PG Series 1 boards running the LIB Shell (PG-641, PG-1024,
 *     PG-1281, PG2-1281), at C600h or the segment in the PG1281
 *     environment variable.
 *
 * Credits (see README.md):
 *   - PGCBMP by John Elliott (2004) first showed BMP files on the PGC with
 *     IMAGEW; the IMAGEW run-length packing here follows it.
 *   - The board detection, waits and command forms follow the Matrox/PGC
 *     driver of testglobe (trguhq), and what pgc-gremlin (trguhq) found
 *     about the IBM PGC's hardware and firmware.
 *   - The inflate Huffman decoding uses the method of Mark Adler's puff.c,
 *     and the JPEG IDCT the Arai-Agui-Nakajima algorithm as arranged in the
 *     Independent JPEG Group's jidctfst.c.
 *
 * Written for 16-bit DOS compilers (Turbo C/Borland C, Microsoft C,
 * OpenWatcom) in the compact memory model: near code, far data, so the
 * picture buffers can use all free conventional memory.  It runs on an
 * 8088 with no FPU: there is no floating point anywhere.
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <signal.h>
#include <conio.h>
#include <dos.h>
#include <io.h>

typedef unsigned char u8;
typedef unsigned short u16;     /* 16 bits with every DOS compiler */
typedef unsigned long u32;

/* Major.minor.patch: the patch number goes up with every pushed code
 * change, and after 99 the minor number goes up instead (0.1.99 is
 * followed by 0.2.0). */
#define VERSION "0.1.22"

#define MAXSCR 2048             /* the largest screen side handled */
#define MAXW 16000U             /* widest picture: an RGB row fits 64 KB */
#define MAXH 65000U
/* BIOS timer ticks (18.2 per second) in n seconds. */
#define SECONDS(n) ((unsigned)((n) * 182L / 10))

/* ------------------------------------------------------------------ */
/* Hardware access.  Both kinds of board are reached through a 1 KB    */
/* window of memory at the board's segment.                            */
/*                                                                     */
/* Every access is preceded by a few reads of port 61h (system control */
/* port B; reading it changes nothing): ISA I/O cycles that keep       */
/* accesses microseconds apart: 2 reads to start with, or the number   */
/* in the environment variable PGCWAIT (1 to 1000), raised if accesses */
/* keep failing (see slower).  The IBM PGC needs that: each host       */
/* access holds its 8088 off the bus (HOLD), and after one ends the    */
/* board takes a few hundred nanoseconds to give the bus back to its   */
/* 8088 before it can be held again.  Its host FPLA judges an access   */
/* by the 8088's HOLDA alone, so an access arriving in that window can */
/* be ended at once, without reaching the board's RAM: the write is    */
/* lost, or the read returns rubbish.  An XT never makes two accesses  */
/* that close together; a 386 does (pgc-gremlin's transcription of the */
/* processor card logic, sections 2.2-2.5).                            */
/* ------------------------------------------------------------------ */
static unsigned gap_reads = 2;  /* port reads before each board access */
static unsigned gap_first = 2;  /* the number it started at */
static int gap_fixed;           /* set by PGCWAIT: it stays as it is */
#define GAP_MAX 16              /* the most it is raised to */
static u8 last61;               /* the value last read from port 61h */

#ifndef PEEKB                   /* (a host test harness may supply these) */
static u8 far *win;
#ifdef __TURBOC__
#define PORT61()    inportb(0x61)
#else
#define PORT61()    inp(0x61)
#pragma intrinsic(inp)          /* (an IN instruction, not a call) */
#endif

static void gap_wait(void)
{
    unsigned i;
    for (i = 0; i < gap_reads; ++i)
        last61 = (u8)PORT61();
}

#define GAP()       gap_wait()
#define SETWIN(seg) (win = (u8 far *)((u32)(seg) << 16))
#define PEEKB(o)    (GAP(), ((volatile u8 far *)win)[o])
#define POKEB(o, v) (GAP(), ((volatile u8 far *)win)[o] = (u8)(v))
/* Word accesses are only for the LIB Shell's 16-bit host interface: on
 * an 8-bit board the PC would split them into two back-to-back cycles. */
#define RAW_PEEKB(o)    (((volatile u8 far *)win)[o])     /* (no spacing) */
#define RAW_POKEB(o, v) (((volatile u8 far *)win)[o] = (u8)(v))
#define RAW_POKEW(o, v) (*(volatile u16 far *)(win + (o)) = (u16)(v))
#define PEEKW(o)    (GAP(), *(volatile u16 far *)(win + (o)))
#define POKEW(o, v) (GAP(), *(volatile u16 far *)(win + (o)) = (u16)(v))
/* The BIOS tick count at 0040:006Ch, and its low byte. */
#define BIOSTICKS() (*(volatile u32 far *)0x0040006CL)
#define BIOSTICK()  (*(volatile u8 far *)0x0040006CL)
/* The Verticom boards' two CGA ports, and the BIOS's copy of the CGA
 * mode register (0040:0065h). */
#ifdef __TURBOC__
#define PORT_IN(p)     inportb(p)
#define PORT_OUT(p, v) outportb((p), (v))
#else
#define PORT_IN(p)     inp(p)
#define PORT_OUT(p, v) outp((p), (v))
#pragma intrinsic(outp)
#endif
#define BIOS_CRTMODE() (*(volatile u8 far *)0x00400065L)
#endif
#ifndef RAW_PEEKB
#define RAW_PEEKB(o)    PEEKB(o)
#define RAW_POKEB(o, v) POKEB(o, v)
#define RAW_POKEW(o, v) POKEW(o, v)
#endif
/* The spacing, written out where speed matters (gap_wait is a call). */
#define GAPS() do { unsigned g_; for (g_ = gap_reads; g_ != 0; --g_) \
                        last61 = (u8)PORT61(); } while (0)

/* Pause for at least 64 microseconds whatever the CPU speed: each read
 * of port 61h (system control port B; reading it changes nothing) is an
 * ISA bus cycle of a microsecond or more (3.6 on one 386).  Every wait
 * below pauses like this between polls.  The IBM PGC's communication area is its own 8088's
 * memory: each host access holds that 8088 off its bus until the access
 * ends, so a fast PC polling back to back would starve the very command
 * it is waiting for.  The LIB Shell's processor is interrupted by host
 * accesses too. */
static void io_pause(void)
{
    int i;
    for (i = 0; i < 64; ++i)
        (void)PORT61();
}

/* Messages go to the standard output.  When that is a file (pgcimg -d
 * picture > log.txt) they go to the screen as well, through the standard
 * error, so that nothing is hidden; and the file is brought up to date
 * on the disk after each line (closing a duplicate of its handle does
 * that from DOS 2 on), so a log survives a PC that has to be restarted. */
static int tee;                 /* the standard output is a file */
static char msg[400];           /* (every message is shorter) */

static void say_msg(void)
{
    fputs(msg, stdout);
    fflush(stdout);
    if (tee) {
        fputs(msg, stderr);
        if (strpbrk(msg, "\r\n") != NULL)
            close(dup(fileno(stdout)));
    }
}

static void say(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsprintf(msg, fmt, ap);
    va_end(ap);
    say_msg();
}

/* -d: report each step as it happens, so a problem with real hardware
 * can be traced.  Messages appear before the board's picture replaces
 * the text screen. */
static int opt_debug;

static void note(const char *fmt, ...)
{
    va_list ap;
    if (!opt_debug)
        return;
    va_start(ap, fmt);
    vsprintf(msg, fmt, ap);
    va_end(ap);
    say_msg();
}

static int stop;                /* stop decoding: done, error or abort */
static volatile int quit;       /* the user pressed Esc or Ctrl-C */

static void check_keys(void)
{
    int c;
    while (kbhit()) {
        c = getch();
        if (c == 27 || c == 3)
            quit = 1;
        else if (c == 0 || c == 0xE0)
            (void)getch();
    }
    if (quit)
        stop = 1;
}

/* Timeouts count changes of the BIOS tick, so they work at any CPU speed
 * and a midnight wrap is just one more tick. */
static u8 tick_last;
static unsigned tick_count;
static int looking;             /* looking for a board: Esc gives up */
static unsigned probing;        /* segment being probed, for the notice */

static void wait_start(void)
{
    tick_last = BIOSTICK();
    tick_count = 0;
}

/* Pause, then report whether 'ticks' timer ticks have passed (or, while
 * looking for a board, whether Esc was pressed). */
static int wait_over(unsigned ticks)
{
    u8 t;
    io_pause();
    t = BIOSTICK();
    if (t != tick_last) {
        tick_last = t;
        ++tick_count;
        if (looking) {
            /* Say so when looking for the board takes a while, so that
             * a slow or absent board does not look like a hang. */
            if (tick_count == SECONDS(2) && probing) {
                say("pgcimg: waiting for the board at %04X:0000 "
                    "(Esc gives up)...\n", probing);
                probing = 0;
            }
            check_keys();
        }
    }
    return tick_count >= ticks || (looking && quit);
}

/* What was found. */
#define NONE     0
#define PGC      1              /* IBM PGC or a PGC-compatible board */
#define LIBSHELL 2              /* Matrox board running the LIB Shell */
#define VERTICOM 3              /* Verticom M-series board */
static int board = NONE;
static const char *board_name = "";
static unsigned board_seg;
static unsigned scr_w = 640, scr_h = 480;
static unsigned scr_colours = 256;      /* colours shown at once: 16 or 256 */
static int dac8;                /* 8 bits per primary in the LUT, else 4 */
static int dead;                /* the board stopped answering */
static unsigned board_err;      /* last error code the board reported */
static unsigned first_err;      /* the first one */
static unsigned long err_count; /* how many */
static unsigned rows_sent;      /* screen rows sent so far */
static u32 t_waited;            /* BIOS ticks spent waiting for room */
static const char *err;         /* what went wrong, if anything */

/* ------------------------------------------------------------------ */
/* IBM PGC and PGC-compatible boards (IBM Technical Reference; Matrox  */
/* PG-640A User's Manual).                                             */
/*                                                                     */
/* The communication area holds three 256-byte ring buffers: commands */
/* to the board, read-back from it and error codes, each with a write */
/* and read pointer.  A ring is empty when its pointers are equal and */
/* full when the write pointer is one behind the read pointer.  The   */
/* host owns the command write pointer and the other two read         */
/* pointers.  Commands are sent in hex mode: an opcode byte, then     */
/* bytes and Ints (16 bits, low byte first).                          */
/* ------------------------------------------------------------------ */
#define P_CMD     0x000         /* command ring */
#define P_REPLY   0x100         /* read-back ring */
#define P_ERR     0x200         /* error ring */
#define P_CMD_W   0x300
#define P_CMD_R   0x301
#define P_REPLY_W 0x302
#define P_REPLY_R 0x303
#define P_ERR_W   0x304
#define P_ERR_R   0x305
#define P_COLD    0x306         /* cold restart flag */
#define P_WARM    0x307         /* warm restart flag */
#define P_ERREN   0x308         /* error reporting enable */
#define P_DISP    0x30C         /* IBM PGC: the display shown (1: emulator, */
#define P_DISP_OK 0x30D         /* 0: picture), and the firmware's own note */
#define P_TYPE    0x3F8         /* board type (below) */
#define P_VMI     0x3FA         /* VMI Image Manager 1024: its type byte */

/* The host keeps its own copy of each pointer it owns, and checks each
 * one the board owns before believing it. */
static unsigned pgc_w;          /* command write pointer */
static unsigned pgc_sent;       /* ... as last given to the board */
static unsigned pgc_r;          /* the board's command read pointer */
static unsigned rep_r, err_r;   /* reply and error ring read pointers */
static unsigned rep_due;        /* replies asked for and not read yet */
#define ANY 255                 /* (rep_due: any number, while starting) */
static unsigned pgc_room;       /* command bytes known to be free */
static unsigned pgc_limit;      /* ticks to wait for room or a reply */
static int pgc_matrox;          /* takes Matrox's LUTX */
static int pgc_vmi;             /* VMI Image Manager 1024: 2 (1024 x 800)
                                 * or 6 (640 x 480); takes LUTX too */
static int pgc_ibm;             /* an IBM PGC (see P_DISP) */
static u8 pgc_erren;            /* error enable flag found at startup */
static int pgc_showing;         /* DISPLA 0 sent: the board's picture is on */
static int pgc_reset;           /* restarted after losing contact */
static u8 pgc_display;          /* display shown at startup (DISPLA) */

/* Board accesses that check themselves, against accesses cut short (see
 * GAP above): a byte written is read back, and written again if it did
 * not stick; a byte read is read again until three reads agree.  The
 * repeats are counted, and reported by -d and -v. */
static unsigned long bus_retries;      /* writes that did not read back */
static unsigned long bad_reads;        /* pointers read that cannot be */
static unsigned long read_changes;     /* reads that differed (the board
                                        * also moves its own pointers) */
static unsigned bad_n;          /* -d: the first failed writes */
static u16 bad_at[8];
static u8 bad_want[8], bad_got[8];
static unsigned long writes;    /* command bytes written */
static unsigned long gap_since; /* writes when the spacing last changed */
static unsigned long gap_after = 256;   /* writes before it goes back */
static int gap_back;            /* it went back to the start value */

/* Accesses keep failing: more spacing, by a quarter, up to GAP_MAX port
 * reads, 16 to 60 us (not when PGCWAIT chose it); see also steadier.  Failures now and then are normal
 * on a fast PC, at any spacing (on one 386 with an IBM PGC, about 1
 * write in 12 even at 64 port reads), and are simply repeated: more
 * spacing would only slow every access down, and that 386 is fastest at
 * 2.  So only one access failing twelve times in a row, which
 * shows that accesses are plainly too close, raises it, and then every
 * four more failures of the same access. */
static void slower(unsigned o)
{
    if (gap_fixed || gap_reads >= GAP_MAX)
        return;
    if (gap_back && gap_after < 0x100000L)
        gap_after *= 2;         /* going back was wrong: wait longer */
    gap_back = 0;
    gap_since = writes;
    gap_reads += gap_reads / 4 + 1;
    if (gap_reads > GAP_MAX)
        gap_reads = GAP_MAX;
    note("  [accesses at %03Xh keep failing: spacing raised to %u]\n",
         o, gap_reads);
}

/* A byte from the board: the same value three reads in a row, since a
 * failed read can return the same rubbish twice.  'got' says whether it
 * did; if not, the value is only the last read. */
static int got;

static u8 pgc_get(unsigned o)
{
    u8 a = PEEKB(o), b;
    int i, same = 1;
    for (i = 0; i < 16 && same < 3; ++i) {
        b = PEEKB(o);
        if (b == a)
            ++same;
        else {
            ++read_changes;
            a = b;
            same = 1;
        }
    }
    got = same >= 3;
    return a;
}

/* A read that is cut short gets no answer from the board, and returns
 * what is left on the PC's data bus: FFh, or the value of the port 61h
 * read just before it.  A byte read with one of those values may not
 * come from the board at all. */
#define doubtful(v) ((u8)(v) == 0xFF || (u8)(v) == last61)

/* A byte to the board: written until it reads back twice.  If the
 * byte's value is doubtful, a failed read could have looked like a good
 * one, so it is checked once more after a pause: at once (wait_check)
 * or, for command bytes, just before they are handed to the board. */
static u8 ring[256];            /* the command bytes written */
static u8 recheck[32];          /* command bytes to check again (bits) */
static unsigned rechecks;       /* how many bits are set */
static int recheck_pause;       /* one of them is doubtful: pause first */

/* Light checking: a board on which 2048 writes in a row have stuck at
 * the first try is unlikely to lose one, so a single read-back is
 * enough, with one port read of spacing (not none: a failed read must
 * return the port value, not the byte just written).  The first failed
 * write, or impossible pointer, brings back full checking and its
 * spacing, until the next 2048. */
#define LIGHT_AFTER 2048
static int light;               /* checking lightly now */
static unsigned clean;          /* writes in a row that stuck at once */
static unsigned gap_full;       /* the spacing for full checking */
static unsigned long light_writes, unread_writes;

/* Trusted: after a further 16384 lightly checked writes with no failure,
 * picture bytes (the pixels inside IMAGEW packets, which the board
 * counts but does not interpret) are not read back at all.  A lost one
 * could only leave one wrong pixel, or one run of the wrong colour.
 * Every other byte is still checked, and the first failure ends it. */
#define TRUST_AFTER 16384
static int trusted;
static unsigned light_clean;    /* light writes in a row since then */

static void checking(int on)
{
    trusted = 0;
    light_clean = 0;
    if (on == light)
        return;
    light = on;
    clean = 0;
    if (!gap_fixed) {
        if (on) {
            gap_full = gap_reads;
            gap_reads = 1;
        } else
            gap_reads = gap_full;
    }
    note(on ? "  [%u writes in a row stuck: checking lightly]\n"
            : "  [an access failed: full checking again]\n", LIGHT_AFTER);
}

/* After a rise and gap_after writes with no other, the spacing goes back
 * to where it started: a busy moment of the board that caused the rise
 * has passed, and the rest of the picture is not slowed.  If accesses
 * then fail again at once, the PC really needs the spacing, and it waits
 * twice as long before trying again.  (While checking lightly, it is the
 * spacing for full checking that goes back.) */
static void steadier(void)
{
    unsigned *g = light ? &gap_full : &gap_reads;
    if (gap_fixed || writes - gap_since < gap_after)
        return;
    if (gap_back) {             /* the start value held: all is well */
        gap_back = 0;
        gap_after = 256;
    }
    if (*g > gap_first) {
        *g = gap_first;
        gap_since = writes;
        gap_back = 1;
        note("  [spacing back to %u]\n", *g);
    }
}

static int after_failure;       /* the fast path's write just failed */

static int pgc_put_byte(unsigned o, unsigned v, int wait_check)
{
    u8 b;
    int i, k, failed = after_failure;
    after_failure = 0;
    ++writes;
    if (light)
        ++light_writes;
    for (i = 0; i < 64; ++i) {
        POKEB(o, v);
        b = PEEKB(o);
        if (b == (u8)v && (light || PEEKB(o) == (u8)v)) {
            if (i == 0 && !failed && !light && ++clean >= LIGHT_AFTER)
                checking(1);
            /* A byte that needed retrying, like a doubtful one, is
             * checked once more later: the failed reads may have
             * happened to return it. */
            if (!doubtful(v) && i == 0 && !failed)
                return 0;
            if (!wait_check)
                return doubtful(v) ? 2 : 1;
            io_pause();
            b = pgc_get(o);
            if (b == (u8)v)
                return 0;
        }
        if (light)
            checking(0);
        clean = 0;
        ++bus_retries;
        if (bad_n < 8) {
            bad_at[bad_n] = (u16)o;
            bad_want[bad_n] = (u8)v;
            bad_got[bad_n++] = b;
        }
        if (i >= 11 && (i - 11) % 4 == 0)
            slower(o);
        /* The board may be busy: leave it longer each time. */
        for (k = i < 5 ? 0 : i - 4 < 16 ? i - 4 : 16; k != 0; --k)
            io_pause();
    }
    return 0;
}

static void pgc_set(unsigned o, unsigned v)
{
    (void)pgc_put_byte(o, v, 1);
}

/* A pointer the board owns (or a reply or error byte it wrote), read
 * with pgc_get until that agrees with itself.  A doubtful value is only believed when it reads the same
 * eight times, a pause apart (failures can come in bursts), or once it
 * reads as something that is not doubtful.  'got' is 0 if no value could
 * be believed: the caller then takes it that nothing has changed. */
static u8 pgc_ptr(unsigned o)
{
    u8 v = pgc_get(o), b;
    int i, same = got;
    for (i = 0; i < 32 && (!same || (doubtful(v) && same < 8)); ++i) {
        io_pause();
        b = pgc_get(o);
        if (!got)
            same = 0;
        else if (same && b == v)
            ++same;
        else {
            v = b;
            same = 1;
        }
    }
    got = same && (!doubtful(v) || same >= 8);
    return v;
}

/* A pointer the board is not moving now: read until it reads the same,
 * a pause apart, twice (eight times for a doubtful value). */
static u8 pgc_steady(unsigned o)
{
    u8 v = pgc_ptr(o), b;
    int i, same = 1;
    for (i = 0; i < 32 && same < (doubtful(v) ? 8 : 2); ++i) {
        io_pause();
        b = pgc_ptr(o);
        if (b == v)
            ++same;
        else {
            v = b;
            same = 1;
        }
    }
    return v;
}

/* The board's command read pointer.  It only moves forward, and never
 * past the write pointer it was given, so a value outside that range is
 * a read that failed: believing it would let new commands overwrite
 * ones the board has not run yet.  If no good value comes, the board is
 * taken to have made no progress, which is always safe. */
static unsigned doubt_n;        /* polls in a row: doubtful, at the end */

static unsigned pgc_cmd_r(void)
{
    unsigned r;
    int i;
    for (i = 0; i < 32; ++i) {
        r = pgc_ptr(P_CMD_R);
        if (!got)
            return pgc_r;
        /* A doubtful value is taken as no progress yet: a board with
         * more to run soon moves on from it.  At the end of what was
         * sent, it is believed once eight polls in a row agree. */
        if (doubtful(r)) {
            if (r != pgc_sent) {
                doubt_n = 0;
                return pgc_r;
            }
            if (++doubt_n < 8)
                return pgc_r;
        }
        doubt_n = 0;
        if (((r - pgc_r) & 255) <= ((pgc_sent - pgc_r) & 255)) {
            pgc_r = r;
            return r;
        }
        ++bad_reads;
        checking(0);
        if (i >= 11 && (i - 11) % 4 == 0)
            slower(P_CMD_R);
    }
    return pgc_r;
}

/* Hex mode error codes (PG-640A User's Manual, table 3.9). */
static const char *const err_names[12] = {
    "", "parameter out of range", "wrong data type", "out of memory",
    "arithmetic overflow", "wrong data type", "opcode not recognized",
    "recursion in command list", "command lists nested too deep",
    "string or command list too long", "area fill error", "missing parameter"
};

static const char *err_name(unsigned e)
{
    return err_names[e < 12 ? e : 0];
}

/* One of our read pointers (at o; the board's write pointer is at o - 1)
 * must never pass the board's write pointer w: to the board that is a
 * full ring, and it stops until the PC reads.  A ring with more than 16
 * bytes waiting is not expected, so 1 to 16 ahead of w can only come
 * from misreads; once a second read after a pause agrees, step back. */
static int in_step(unsigned *r, unsigned w, unsigned o)
{
    unsigned d = (*r - w) & 255;
    if (d == 0 || d > 16)
        return 1;
    if (pgc_steady(o - 1) != w)
        return 0;
    ++bad_reads;
    checking(0);
    note("  [the PC was ahead in the ring at %03Xh: back in step]\n", o);
    *r = w;
    pgc_set(o, w);
    return 0;
}

/* Read the error ring.  A board whose error ring is full stops taking
 * commands, so every wait drains it.  In hex mode the board reports
 * codes 1 to 11 only: anything else means the write pointer was misread,
 * and the rest waits for the next time. */
static void pgc_errors(void)
{
    unsigned n, e, w = pgc_ptr(P_ERR_W);
    if (!got || !in_step(&err_r, w, P_ERR_R))
        return;
    for (n = 0; n < 256 && err_r != w; ++n) {
        e = pgc_ptr(P_ERR + err_r);
        if (!got || e == 0 || e > 11) {
            ++bad_reads;
            return;
        }
        board_err = e;
        if (err_count++ == 0)
            first_err = e;
        if (err_count <= 4)
            note("  [the board reports error %u (%s) after %u rows]\n",
                 e, err_name(e), rows_sent);
        err_r = (err_r + 1) & 255;
        pgc_set(P_ERR_R, err_r);
    }
}

/* Tell the board about the bytes queued so far, once those with a
 * doubtful value have been checked again. */
static void pgc_send(void)
{
    unsigned i;
    if (dead)
        return;
    if (recheck_pause) {        /* past any burst of failures */
        io_pause();
        recheck_pause = 0;
    }
    for (i = pgc_sent; rechecks && i != pgc_w; i = (i + 1) & 255) {
        if (recheck[i >> 3] & (1 << (i & 7))) {
            --rechecks;
            recheck[i >> 3] &= ~(1 << (i & 7));
            if (pgc_get(P_CMD + i) != ring[i] || !got) {
                ++bus_retries;
                pgc_set(P_CMD + i, ring[i]);
            }
        }
    }
    pgc_set(P_CMD_W, pgc_w);
    pgc_sent = pgc_w;
}

/* Queue one command byte.  The read pointer is only polled when the
 * ring looked full, and then until a useful amount is free, to keep host
 * accesses (each of which stops the board's processor) few. */
static void pgc_put(unsigned b)
{
    int k;
    if (dead)
        return;
    if (pgc_room == 0) {
        u32 t = BIOSTICKS();
        pgc_send();
        wait_start();
        while ((pgc_room = (pgc_cmd_r() - pgc_w - 1) & 255) < 16) {
            pgc_errors();
            if (wait_over(pgc_limit)) {
                dead = 1;
                return;
            }
        }
        t_waited += BIOSTICKS() - t;
    }
    ring[pgc_w] = (u8)b;
    /* The usual case while checking lightly, done here for speed: one
     * write, one read-back.  Anything else goes the long way. */
    if (light && !doubtful(b)) {
        POKEB(P_CMD + pgc_w, b);
        if (PEEKB(P_CMD + pgc_w) == (u8)b) {
            ++writes;
            ++light_writes;
            goto done;
        }
        ++bus_retries;
        checking(0);
        after_failure = 1;
    }
    k = pgc_put_byte(P_CMD + pgc_w, b, 0);
    if (k) {                    /* 2: doubtful, so pause before */
        if (k == 2)
            recheck_pause = 1;
        recheck[pgc_w >> 3] |= 1 << (pgc_w & 7);
        ++rechecks;
    }
done:
    pgc_w = (pgc_w + 1) & 255;
    --pgc_room;
    if ((pgc_w & 63) == 0)      /* let the board start on long commands */
        pgc_send();
}

/* Read n read-back bytes, waiting up to 'ticks'. */
/* A board write pointer that claims more replies than were asked for
 * is a misread, and is taken as no reply yet. */
static int pgc_read(u8 *buf, unsigned n, unsigned ticks)
{
    unsigned w, last = 256, same = 0;
    if (dead)
        return 0;
    if (rep_due != ANY)
        rep_due += n;
    pgc_send();
    wait_start();
    while (n) {
        w = pgc_ptr(P_REPLY_W);
        if (!got)
            w = rep_r;          /* (nothing believable: no reply yet) */
        if (rep_due != ANY && ((w - rep_r) & 255) > rep_due) {
            if (in_step(&rep_r, w, P_REPLY_R))
                ++bad_reads;
            /* The same value again and again is no misread: our read
             * pointer is wrong.  The newest replies are the ones asked
             * for. */
            same = w == last ? same + 1 : 0;
            last = w;
            if (same >= 8) {
                note("  [reply pointers out of step: taking the newest]\n");
                rep_r = (w - rep_due) & 255;
                pgc_set(P_REPLY_R, rep_r);
                same = 0;
            }
            w = rep_r;
        }
        if (w != rep_r)         /* (read with care, like a pointer) */
            *buf = pgc_ptr(P_REPLY + rep_r);
        if (w != rep_r && got) {
            ++buf;
            rep_r = (rep_r + 1) & 255;
            pgc_set(P_REPLY_R, rep_r);
            if (rep_due != ANY && rep_due)
                --rep_due;
            --n;
        } else {
            pgc_errors();
            if (wait_over(ticks))
                return 0;
        }
    }
    return 1;
}

/* FLAGRD: the board answers only after running every earlier command. */
static int pgc_flagrd(unsigned flag, u8 *buf, unsigned n, unsigned ticks)
{
    pgc_put(0x51);
    pgc_put(flag);
    return pgc_read(buf, n, ticks);
}

/* Wait up to 'ticks' for the board to clear a restart flag. */
static int pgc_flag_clears(unsigned offset, unsigned ticks)
{
    wait_start();
    while (pgc_get(offset) != 0)
        if (wait_over(ticks))
            return 0;
    return 1;
}

/* -d: show n bytes of the window from offset o. */
static void note_bytes(const char *what, unsigned o, unsigned n)
{
    if (!opt_debug)
        return;
    note("  %s:", what);
    while (n--)
        note(" %02X", PEEKB(o++));
    note("\n");
}

/* Discard read-back and errors left by an earlier program.  A board
 * whose reply ring is full waits, mid-command, for the host to read. */
static void pgc_discard(void)
{
    rep_r = pgc_steady(P_REPLY_W);
    pgc_set(P_REPLY_R, rep_r);
    rep_due = 0;
    err_r = pgc_steady(P_ERR_W);
    pgc_set(P_ERR_R, err_r);
}

/* "CX " selects hex mode from either mode.  Then COLOR 5Ah and FLAGRD 4
 * must read back 5Ah: only then is the board running these commands, and
 * not still answering older ones (whose replies are skipped). */
static int pgc_hello(unsigned ticks)
{
    u8 b;
    unsigned n, w, r;
    dead = 0;
    /* Start where the board is.  Once it has run what it was given, its
     * command read and write pointers agree, which also shows that they
     * were read right. */
    wait_start();
    do {
        w = pgc_steady(P_CMD_W);
        r = pgc_steady(P_CMD_R);
    } while (w != r && !wait_over(SECONDS(1)));
    if (w != r)
        note("  command pointers %02X and %02X do not agree\n", w, r);
    pgc_w = pgc_sent = w;
    pgc_r = r;
    pgc_room = 0;
    memset(recheck, 0, sizeof recheck);
    rechecks = 0;
    recheck_pause = 0;
    rep_due = ANY;              /* (older replies may still come) */
    pgc_put('C');
    pgc_put('X');
    pgc_put(' ');
    pgc_put(0x06);              /* COLOR 5Ah */
    pgc_put(0x5A);
    pgc_put(0x51);              /* FLAGRD 4: the colour */
    pgc_put(4);
    for (n = 0; n < 1024; ++n) {
        if (!pgc_read(&b, 1, ticks))
            break;
        if (b != 0x5A)
            continue;
        /* Old replies could hold 5Ah by chance: the very next reply
         * must then be the answer to COLOR A5h. */
        pgc_put(0x06);
        pgc_put(0xA5);
        pgc_put(0x51);
        pgc_put(4);
        if (pgc_read(&b, 1, ticks) && b == 0xA5) {
            note("  answered in hex mode after %u ticks\n", tick_count);
            rep_due = 0;        /* every reply is in */
            return 1;
        }
        note("  out of step: read %02X instead of A5\n", b);
        return 0;
    }
    note("  no answer after %u ticks\n", tick_count);
    return 0;
}

/* Set a restart flag and wait for the board to clear it; put the old
 * value back if it does not. */
static int pgc_restart(unsigned flag, unsigned ticks)
{
    u8 old = pgc_get(flag);
    int done;
    pgc_set(flag, 1);           /* (the board clears it at a vertical */
    done = pgc_flag_clears(flag, ticks);        /* interrupt, not at once) */
    note(done ? "  %s restart done after %u ticks\n"
              : "  no %s restart after %u ticks\n",
         flag == P_COLD ? "cold" : "warm", tick_count);
    if (!done)
        pgc_set(flag, old);
    return done;
}

/* Where writes to the communication area did not stick, if anywhere. */
static unsigned pgc_nowrite;

/* Look for a PGC at one segment.  If none answers, the error enable flag
 * gets its old value back.  The ring pointers are left alone: a board
 * that was merely slow owns some of them, and putting its write pointer
 * back would make it read old bytes as commands. */
static int pgc_try(unsigned seg)
{
    u8 erren, r0, r1;
    int restarted;
    unsigned gap = gap_reads;

    SETWIN(seg);
    board_seg = probing = seg;
    gap = gap_reads = gap_first;    /* (not what an empty segment left) */
    note("PGC at %04X:0000\n", seg);
    /* How much spacing this PC needs is not known yet, so these first
     * reads have the most: the error enable flag read here is put back
     * at the end. */
    if (gap_reads < GAP_MAX)
        gap_reads = GAP_MAX;
    note_bytes("300-30F", P_CMD_W, 16);
    note_bytes("3F8-3FF", P_TYPE, 8);
    erren = pgc_get(P_ERREN);
    gap_reads = gap;
    /* Shared memory must keep what is written to the error enable flag,
     * which the board itself only reads.  (A PC that needs more spacing
     * gets it here, as these writes fail and are repeated.) */
    pgc_set(P_ERREN, 0);
    r0 = pgc_get(P_ERREN);
    pgc_set(P_ERREN, 1);
    r1 = pgc_get(P_ERREN);
    if (r0 != 0 || r1 != 1) {
        note("  wrote 00 and 01 at 308h, read back %02X and %02X\n", r0, r1);
        if (pgc_get(P_TYPE) != 0xFF || erren != 0xFF)
            pgc_nowrite = seg;  /* something there, but not shared RAM */
        goto give_up;
    }
    pgc_limit = SECONDS(2);
    pgc_discard();
    /* A cold restart (power-up, or another program) runs the self-tests
     * first; the board clears the flag when it is ready. */
    if (pgc_get(P_COLD) == 1) {
        note("  cold restart flag set: waiting for the board\n");
        if (!pgc_flag_clears(P_COLD, SECONDS(15))) {
            note("  the flag stayed set\n");
            goto give_up;
        }
    }
    /* If it does not answer: a warm restart stops any command list or
     * DMA left running and resets the ring pointers; on a PG-640A it also
     * ends Self-test B, which otherwise keeps exercising the rings and
     * ignores commands.  The board clears the flag when done.  Give a
     * board that did so longer to answer. */
    /* A board left in order answers at once.  Restarting it anyway would
     * be risky: the firmware acts on a restart flag at a vertical
     * interrupt, and if a failed read made the flag look cleared too
     * soon, the restart could land in the middle of the commands that
     * follow. */
    if (pgc_hello(SECONDS(2)))
        goto found;
    if (quit)
        goto give_up;
    restarted = pgc_restart(P_WARM, SECONDS(2));
    pgc_discard();
    if (pgc_hello(restarted ? SECONDS(10) : SECONDS(2)))
        goto found;
    if (quit)
        goto give_up;
    /* Still no answer: a cold restart starts the board afresh, as at
     * power-up (self-tests, then the emulator display).  The IBM PGC's
     * vertical interrupt checks this flag, so it works even while the
     * board is stuck in the middle of a command. */
    if (pgc_restart(P_COLD, SECONDS(10))) {
        pgc_discard();
        if (pgc_hello(SECONDS(10)))
            goto found;
    }
give_up:
    pgc_set(P_ERREN, erren);
    dead = 0;
    probing = 0;
    return 0;
found:
    pgc_erren = erren;
    pgc_limit = SECONDS(10);
    probing = 0;
    return 1;
}

/* -d: how long a port read, and a read and a write of the board, take
 * on this PC.  Each is counted for two BIOS ticks (109,890 us), the
 * loop's own time is taken off, and so is the spacing before each
 * board access.  The write rewrites the error enable flag's value. */
static u32 count_for(int what)
{
    u32 n = 0;
    u8 t = BIOSTICK();
    while (BIOSTICK() == t)
        ;
    t = (u8)(BIOSTICK() + 2);
    while (BIOSTICK() != t) {
        if (what == 1)
            last61 = (u8)PORT61();
        else if (what == 2) {
            GAPS();
            (void)RAW_PEEKB(P_TYPE);
        } else if (what == 3) {
            GAPS();
            RAW_POKEB(P_ERREN, 1);
        }
        ++n;
    }
    return n;
}

static void bus_timing(void)
{
    u32 tenths[4], loop;
    int i;
    for (i = 0; i < 4; ++i)     /* tenths of a microsecond each */
        tenths[i] = 1098900L / (count_for(i) | 1);
    loop = tenths[0];
    tenths[1] = tenths[1] > loop ? tenths[1] - loop : 0;
    for (i = 2; i < 4; ++i)
        tenths[i] = tenths[i] > loop + gap_reads * tenths[1] ?
                    tenths[i] - loop - gap_reads * tenths[1] : 0;
    note("  bus timing: a port read %lu.%lu us, a board read %lu.%lu us, "
         "a board write %lu.%lu us\n", tenths[1] / 10, tenths[1] % 10,
         tenths[2] / 10, tenths[2] % 10, tenths[3] / 10, tenths[3] % 10);
}

static int pgc_open(void)
{
    static const char *const names[5] = {
        "Matrox PG-1280 (PGC)", "Matrox PG-640 (PGC)",
        "Matrox PG-640A (PGC)", "Matrox (PGC)", "Matrox SM-640 (PGC)"
    };
    u8 b[8], b2[8];
    unsigned type, x1, x2, y1, y2, vmi;
    int ibm_tests;

    if (!pgc_try(0xC600) && (quit || !pgc_try(0xC640)))
        return 0;
    board = PGC;
    /* The board type byte: the IBM PGC's ROM writes 3; the PG-640A
     * manual lists Matrox's 0 (PG-1280 family), 1 (PG-640), 2 (PG-640A)
     * and 4 (SM-640).  Only Matrox firmware answers FLAGRD 30; a board
     * without that flag answers only the FLAGRD 4 after it. */
    type = pgc_steady(P_TYPE);
    ibm_tests = pgc_steady(0x3FB) == 0xA5 && pgc_steady(0x3FC) == 0x5A &&
                pgc_steady(0x3FD) == 0x55 && pgc_steady(0x3FE) == 0xAA;
    if (ibm_tests)
        type = 3;               /* IBM's self-test results are there */
    if (type != 3) {
        pgc_put(0x51);
        pgc_put(30);
        if (pgc_flagrd(4, b, 2, SECONDS(2)))
            pgc_matrox = 1;
        else
            pgc_discard();
    }
    /* The VMI Image Manager 1024 has a type byte of its own at 3FAh: 2
     * for its 1024 x 800 mode, 6 for 640 x 480 (VMI's driver for AutoCAD
     * Release 10 reads it).  Only a board that is neither IBM's nor
     * Matrox's is asked, whatever its byte at 3F8h says (a VMI board may
     * copy IBM's 3); the IBM PGC has 0 at 3FAh. */
    if (!ibm_tests && !pgc_matrox) {
        vmi = pgc_steady(P_VMI);
        if (vmi == 2 || vmi == 6)
            pgc_vmi = vmi;
    }
    pgc_ibm = type == 3 && !pgc_matrox && !pgc_vmi;
    board_name = pgc_matrox ? names[type < 5 ? type : 3]
               : pgc_vmi ? "VMI Image Manager 1024"
               : type == 3 ? "IBM PGC" : "PGC-compatible";
    dac8 = pgc_matrox || pgc_vmi;       /* LUTX sets 8-bit LUT entries */
    board_err = first_err = 0;
    err_count = 0;
    note("  board type %u: %s\n", type, board_name);
    if (pgc_vmi) {
        /* (VMI's driver sets 330h to 1 and sends its commands another
         * way; PGCIMG uses the command ring and leaves 330h alone.) */
        note("  VMI type %u at 3FAh\n", pgc_vmi);
        note_bytes("330-331", 0x330, 2);
    }

    /* FLAGRD 5: the display shown now, to restore it at the end.  Then
     * RESETF sets the viewport to the whole screen. */
    if (!pgc_flagrd(5, &pgc_display, 1, pgc_limit)) {
        note("  no answer to FLAGRD 5\n");
        dead = 1;
        return 0;
    }
    note("  display %u\n", pgc_display);
    if (pgc_display > 1)        /* (only 0 and 1 exist) */
        pgc_display = 1;
    pgc_put(0x04);
    /* The IBM PGC's screen is 640 x 480.  The VMI board's comes from its
     * type byte, as in VMI's driver.  Other boards are asked: FLAGRD 21
     * reads the viewport as x1 x2 y1 y2, twice, since a wrong screen size
     * would put the whole picture outside the screen.  Anything odd keeps
     * 640 x 480. */
    if (pgc_vmi) {
        scr_w = pgc_vmi == 2 ? 1024 : 640;
        scr_h = pgc_vmi == 2 ? 800 : 480;
    } else if (type != 3) {
        if (!pgc_flagrd(21, b, 8, pgc_limit) ||
            !pgc_flagrd(21, b2, 8, pgc_limit)) {
            note("  no answer to FLAGRD 21\n");
            dead = 1;
            return 0;
        }
        x1 = b[0] | (b[1] << 8);
        x2 = b[2] | (b[3] << 8);
        y1 = b[4] | (b[5] << 8);
        y2 = b[6] | (b[7] << 8);
        note("  viewport %u-%u x %u-%u\n", x1, x2, y1, y2);
        if (memcmp(b, b2, 8) == 0 && x1 == 0 && y1 == 0 && x2 >= 639 &&
            x2 < MAXSCR && y2 >= 479 && y2 < MAXSCR) {
            scr_w = x2 + 1;
            scr_h = y2 + 1;
        }
    }
    pgc_put(0xED);              /* LUTSAV: keep the LUT for the end */
    pgc_send();
    if (opt_debug)
        bus_timing();
    return !dead;
}

/* 256 palette entries, 8 bits a primary.  LUTX (E6h) keeps all 8 bits
 * on a Matrox board or a VMI Image Manager 1024 (VMI's driver loads its
 * LUT with it); the IBM PGC's LUT (EEh) takes 4 bits a primary. */
static void pgc_lut(const u8 *pal)
{
    unsigned i;
    for (i = 0; i < 256; ++i, pal += 3) {
        if (pgc_matrox || pgc_vmi) {
            pgc_put(0xE6);
            pgc_put(i);
            pgc_put(pal[0]);
            pgc_put(pal[1]);
            pgc_put(pal[2]);
        } else {
            pgc_put(0xEE);
            pgc_put(i);
            pgc_put(pal[0] >> 4);
            pgc_put(pal[1] >> 4);
            pgc_put(pal[2] >> 4);
        }
    }
    pgc_send();
}

/* IMAGEW line x1 x2 data: one row, lines counted up from the bottom.
 * Hex mode packs the pixels in packets: a byte n < 80h then one colour
 * for n+1 pixels, or a byte 80h+n then n+1 colours. */
static u8 rowcmd[7 + MAXSCR + MAXSCR / 128 + 1];        /* one IMAGEW */

/* Queue rowcmd[0] to rowcmd[n-1].  The usual case (room in the ring, no
 * pointer to hand over, a value that cannot pass for a failed read, and
 * a write that sticks at once) is done here, for speed; anything else
 * goes through pgc_put. */
static void pgc_put_cmd(unsigned n)
{
    unsigned k, b, ok, o, m, j, quick = 0, quick_light = 0, unread = 0, pix = 0;
    int is_pix = 0, trust = trusted;    /* (if it starts mid-row: the next) */
    u8 r;
    for (k = 0; k < n; ++k) {
        b = rowcmd[k];
        /* After the 7-byte header come packets: a byte below 80h and one
         * picture byte, or 80h+n and n+1 picture bytes. */
        if (trust && k >= 7) {
            is_pix = pix != 0;
            if (pix)
                --pix;
            else
                pix = b < 0x80 ? 1 : b - 0x7F;
        }
        if (is_pix && trusted) {
            /* This picture byte and the rest of its packet in one go,
             * as far as there is room and up to the next byte whose
             * write hands over the write pointer.  No spacing either:
             * nothing is read back here, and the next checked access
             * has its own.  (Nor a copy in ring[]: these bytes are
             * never checked again.) */
            m = pix + 1;
            if (m > pgc_room)
                m = pgc_room;
            if (m > 63 - (pgc_w & 63))
                m = 63 - (pgc_w & 63);
            if (m != 0) {
                o = P_CMD + pgc_w;
                for (j = 0; j < m; ++j)
                    RAW_POKEB(o + j, rowcmd[k + j]);
                pgc_w += m;     /* (stays within its 64-byte quarter) */
                pgc_room -= m;
                unread += m;
                pix -= m - 1;
                k += m - 1;
                continue;
            }
        }
        if (pgc_room != 0 && (pgc_w & 63) != 63 && !doubtful(b)) {
            o = P_CMD + pgc_w;
            ring[pgc_w] = (u8)b;
            GAPS();
            RAW_POKEB(o, b);
            GAPS();
            ok = (r = RAW_PEEKB(o)) == (u8)b;
            if (ok && !light) {
                GAPS();
                ok = RAW_PEEKB(o) == (u8)b;
            }
            if (ok) {
                pgc_w = (pgc_w + 1) & 255;
                --pgc_room;
                ++quick;
                if (light) {
                    ++quick_light;
                    if (!trusted && ++light_clean >= TRUST_AFTER) {
                        trusted = 1;
                        note("  [%u more writes stuck: picture bytes not "
                             "read back]\n", TRUST_AFTER);
                    }
                } else if (++clean >= LIGHT_AFTER)
                    checking(1);
                continue;
            }
            ++bus_retries;
            if (bad_n < 8) {
                bad_at[bad_n] = (u16)o;
                bad_want[bad_n] = (u8)b;
                bad_got[bad_n++] = r;
            }
            clean = 0;
            checking(0);
            after_failure = 1;
        }
        pgc_put(b);
    }
    writes += quick + unread;
    light_writes += quick_light;
    unread_writes += unread;
    steadier();
}

static void pgc_row(unsigned y, unsigned x, const u8 *p, unsigned n)
{
    unsigned i = 0, j, run, k = 7, v = scr_h - 1 - y;
    rowcmd[0] = 0xD9;
    rowcmd[1] = (u8)v;
    rowcmd[2] = (u8)(v >> 8);
    rowcmd[3] = (u8)x;
    rowcmd[4] = (u8)(x >> 8);
    v = x + n - 1;
    rowcmd[5] = (u8)v;
    rowcmd[6] = (u8)(v >> 8);
    while (i < n) {
        for (run = 1; i + run < n && run < 128 && p[i + run] == p[i]; ++run)
            ;
        if (run >= 3) {         /* a run of one colour */
            rowcmd[k++] = (u8)(run - 1);
            rowcmd[k++] = p[i];
            i += run;
            continue;
        }
        /* different colours, up to where a run of three starts */
        j = i;
        do
            ++j;
        while (j < n && j - i < 128 &&
               !(j + 2 < n && p[j] == p[j + 1] && p[j] == p[j + 2]));
        rowcmd[k++] = (u8)(0x80 + (j - i - 1));
        while (i < j)
            rowcmd[k++] = p[i++];
    }
    pgc_put_cmd(k);
    pgc_send();
}

/* Wait up to 'ticks' for an IBM PGC's display flags to read d. */
static int pgc_shows(unsigned d, unsigned ticks)
{
    wait_start();
    for (;;) {
        if (pgc_ptr(P_DISP) == d && got && pgc_ptr(P_DISP_OK) == d && got)
            return 1;
        if (wait_over(ticks))
            return 0;
    }
}

/* Wait up to 2 seconds for the board to take every command sent. */
static int pgc_drained(void)
{
    wait_start();
    while (!dead && pgc_cmd_r() != pgc_sent) {
        pgc_errors();
        if (wait_over(SECONDS(2)))
            return 0;
    }
    return !dead;
}

/* Restore the board's LUT and display.  A board that does not take
 * these commands, or (an IBM PGC, whose display flags tell) does not go
 * back to the display it showed at the start, is restarted, so that the
 * PC's text is not left hidden behind the picture. */
static void pgc_close(void)
{
    u8 b;
    int i;
    if (!dead) {
        /* Wait for the picture to be drawn, collecting any errors. */
        note("Waiting for the board to finish drawing\n");
        if (!pgc_flagrd(4, &b, 1, pgc_limit))
            dead = 1;
        note(dead ? "  no answer: nothing more is sent\n"
                  : "  done; restoring its LUT and display\n");
        pgc_put(0xEC);          /* LUTINT 255: the LUT saved by LUTSAV */
        pgc_put(255);
        for (i = 0; i < 2 && !dead; ++i) {
            pgc_put(0xD0);      /* DISPLA: the display shown at startup */
            pgc_put(pgc_display);
            pgc_send();
            if (!pgc_drained()) {
                note("  the board does not take its last commands\n");
                dead = 1;
            } else if (!pgc_ibm || pgc_shows(pgc_display, SECONDS(1)))
                break;
            else {
                note("  the display did not switch back%s\n",
                     i ? "" : ": asking again");
                if (i)
                    dead = 1;
            }
        }
        if (!dead) {
            pgc_put('C');       /* back to ASCII commands */
            pgc_put('A');
            pgc_put(' ');
            pgc_send();
            (void)pgc_drained();
            /* The firmware finishes a display switch over the next
             * frames (LUT, then display mode): leave it time to do so. */
            wait_start();
            while (!wait_over(3))
                ;
        }
    }
    if (dead && pgc_showing) {
        /* Contact was lost with the board's picture on show, so the PC's
         * text cannot be seen.  A cold restart makes the board start
         * afresh, as at power-up, back on the emulator display. */
        pgc_set(P_COLD, 1);
        pgc_reset = pgc_flag_clears(P_COLD, SECONDS(10));
    }
    pgc_set(P_ERREN, pgc_erren);
}

/* ------------------------------------------------------------------ */
/* Matrox PG Series 1 boards running the LIB Shell (LIB Shell Command  */
/* Reference; Matrox's C binding source).  The LIB Shell runs on the   */
/* board's TMS34010 graphics processor (GSP).  The window starts like  */
/* the PGC's communication area; the GSP's host interface follows.     */
/* Commands and replies are 16-bit words through 4096-word FIFOs.      */
/* ------------------------------------------------------------------ */
#define L_ADRL   0x318          /* GSP address, low and high word */
#define L_ADRH   0x31A
#define L_DATA   0x31C          /* GSP memory at that address */
#define L_CTRL   0x31E          /* host control: bit 15 halts the GSP */
#define L_FIFO   0x320          /* write: command FIFO; read: replies */
#define L_CLEAR  0x3A4          /* status clear (byte) */
#define L_ERROR  0x3B0          /* error register (byte) */
#define L_WCOUNT 0x00180000L    /* GSP addresses: command FIFO count, */
#define L_RCOUNT 0x00180010L    /* reply FIFO count, */
#define L_STATUS 0x00180020L    /* status: bit 9 = an error is waiting */
#define L_WORDS  4096

static unsigned ls_room;        /* command FIFO words known to be free */
static u16 ls_saved[768];       /* the LUT found at startup */
static u16 ls_old_lut, ls_old_mask;
static int ls_have_lut, ls_have_mask;

static void ls_addr(u32 a)
{
    POKEW(L_ADRL, (u16)a);
    POKEW(L_ADRH, (u16)(a >> 16));
}

/* A GSP word through the host interface; Matrox reads it three times
 * so that the value is settled. */
static u16 ls_gsp(u32 a)
{
    ls_addr(a);
    (void)PEEKW(L_DATA);
    (void)PEEKW(L_DATA);
    return PEEKW(L_DATA);
}

/* Read and acknowledge a waiting error.  The shell stops working while
 * it holds an unread error, so every wait services it. */
static void ls_errors(void)
{
    if (ls_gsp(L_STATUS) & 0x200) {
        board_err = PEEKB(L_ERROR);
        POKEB(L_CLEAR, 0xBF);
    }
}

/* Room for n more words in the command FIFO, waiting for it if need be.
 * The FIFO count is only read when the words known to be free run out,
 * since each read of the GSP's memory interrupts the GSP. */
static int ls_reserve(unsigned n)
{
    unsigned used;
    if (dead)
        return 0;
    if (ls_room >= n)
        return 1;
    wait_start();
    for (;;) {
        used = ls_gsp(L_WCOUNT);
        if (used <= L_WORDS - n) {
            ls_room = L_WORDS - used;
            return 1;
        }
        ls_errors();
        if (wait_over(SECONDS(10))) {
            dead = 1;
            return 0;
        }
    }
}

/* Command words go into the FIFO back to back, with no spacing, as
 * Matrox's own library sends them (IOPUTBUF.ASM: REP MOVSW): the FIFO
 * is the LIB Shell board's own hardware, not the IBM PGC's shared
 * memory. */
static void ls_word(unsigned w)
{
    if (ls_reserve(1)) {
        RAW_POKEW(L_FIFO, w);
        --ls_room;
    }
}

static int ls_read(u16 *buf, unsigned n)
{
    if (dead)
        return 0;
    while (n) {
        wait_start();
        while (ls_gsp(L_RCOUNT) == 0) {
            ls_errors();
            if (wait_over(SECONDS(10))) {
                dead = 1;
                return 0;
            }
        }
        *buf++ = PEEKW(L_FIFO);
        --n;
    }
    return 1;
}

/* LSINQ: a count word, then that many words.  Returns 0 when the shell
 * does not know the index (no words). */
static int ls_inq(unsigned code, u16 *val)
{
    u16 n, w;
    ls_word(0x0130);
    ls_word(code);
    if (!ls_read(&n, 1))
        return 0;
    if (n > 16) {               /* not a sensible reply */
        dead = 1;
        return 0;
    }
    if (n == 0)
        return 0;
    while (n--) {
        if (!ls_read(&w, 1))
            return 0;
        *val = w;
    }
    return 1;
}

/* Halt the GSP and check that two of its registers (CONVSP, CONVDP)
 * keep test patterns, as Matrox's lsinit does.  On a board without
 * them, such as an IBM PGC, 318h-31Fh is plain shared memory: the test
 * fails and the bytes are put back. */
static int ls_probe(void)
{
    u16 a = PEEKW(L_ADRL), b = PEEKW(L_ADRH), d = PEEKW(L_DATA);
    u16 c = PEEKW(L_CTRL), s1, s2, r1, r2;

    POKEW(L_CTRL, c | 0x8000);
    ls_addr(0xC0000130L);
    s1 = PEEKW(L_DATA);
    POKEW(L_DATA, 0x5A5A);
    ls_addr(0xC0000140L);
    s2 = PEEKW(L_DATA);
    POKEW(L_DATA, 0xA5A5);
    ls_addr(0xC0000130L);
    r1 = PEEKW(L_DATA);
    ls_addr(0xC0000140L);
    r2 = PEEKW(L_DATA);
    ls_addr(0xC0000130L);
    POKEW(L_DATA, s1);
    ls_addr(0xC0000140L);
    POKEW(L_DATA, s2);
    POKEW(L_CTRL, c);
    if (r1 == 0x5A5A && r2 == 0xA5A5)
        return 1;
    POKEW(L_ADRL, a);
    POKEW(L_ADRH, b);
    POKEW(L_DATA, d);
    POKEW(L_CTRL, c);
    return 0;
}

/* The board's segment: C600h, or the first one in PG1281 (for example
 * "set PG1281=0xCE00"), as in Matrox's binding.  0 if PG1281 is bad. */
static unsigned ls_segment(void)
{
    static const u16 ok[10] = { 0xC600, 0xCA00, 0xCE00, 0xD200, 0xD400,
                                0xD600, 0xDE00, 0xE200, 0xE400, 0xF600 };
    const char *s = getenv("PG1281");
    char *end;
    u32 v;
    int i;
    if (s == NULL)
        return 0xC600;
    while (*s == ' ' || *s == ',' || *s == ';' || *s == '+')
        ++s;
    v = strtoul(s, &end, 16);
    for (i = 0; i < 10; ++i)
        if (end != s && (v == ok[i] || v == ok[i] + 0x40U))
            return (unsigned)v;
    return 0;
}

static int ls_open(void)
{
    u16 sys[10];
    unsigned seg = ls_segment(), n;

    if (seg == 0) {
        note("PG1281 does not name a board segment\n");
        return 0;
    }
    SETWIN(seg);
    board_seg = seg;
    note("LIB Shell board at %04X:0000: ", seg);
    /* An IBM PGC leaves its self-test results (5A 55 AA) and its board
     * type 3 here; then its memory at 318h-31Fh is not touched. */
    if (PEEKB(0x3F8) == 3 && PEEKB(0x3FC) == 0x5A && PEEKB(0x3FD) == 0x55 &&
        PEEKB(0x3FE) == 0xAA) {
        note("no (an IBM PGC is there)\n");
        return 0;
    }
    if (!ls_probe()) {
        note("no\n");
        return 0;
    }
    note("yes\n");
    board = LIBSHELL;
    board_name = "Matrox PG Series 1 (LIB Shell)";
    dead = 0;
    ls_room = 0;
    /* Discard replies and errors left by an earlier program. */
    for (n = 0; n < 32768U; ++n) {
        ls_errors();
        if (ls_gsp(L_RCOUNT) == 0)
            break;
        (void)PEEKW(L_FIFO);
    }
    board_err = 0;
    /* LSINQSYS: visible width and height, colours shown at once, then
     * the number of LUTs (high byte) and the DAC's bits (low byte). */
    ls_word(0x012F);
    if (!ls_read(sys, 10)) {
        if (!quit)
            err = "the LIB Shell board does not answer: is the LIB Shell loaded?";
        return 0;
    }
    if (sys[2] < 256 || sys[0] < 640 || sys[0] > MAXSCR ||
        sys[1] < 480 || sys[1] > MAXSCR) {
        err = "the LIB Shell board is not in a 256-colour mode";
        dead = 1;               /* (sends nothing more) */
        return 0;
    }
    scr_w = sys[0];
    scr_h = sys[1];
    dac8 = (sys[3] & 0xFF) >= 8;
    note("  %ux%u, %u colours, %u-bit DAC\n", sys[0], sys[1], sys[2], sys[3] & 0xFF);
    /* Keep the LUT label (78), plane mask (88) and the LUT itself. */
    ls_have_lut = ls_inq(78, &ls_old_lut);
    ls_have_mask = ls_inq(88, &ls_old_mask) && ls_old_mask < 256;
    ls_word(0x0034);            /* LSLUTRD 0 0 256 */
    ls_word(0);
    ls_word(0);
    ls_word(256);
    if (!ls_read(ls_saved, 768))
        return 0;
    return !dead;
}

static void ls_lut(const u8 *pal)
{
    unsigned i;
    ls_word(0x0033);            /* LSLUTMD 0 0 256 r g b ... */
    ls_word(0);
    ls_word(0);
    ls_word(256);
    for (i = 0; i < 768; ++i)
        ls_word(pal[i]);
}

/* Select that LUT and plain drawing on the screen, then clear it. */
static void ls_start(unsigned bg)
{
    static const u16 cmd[] = {
        0x0032, 0, 0,           /* LSLUTSL: LUT 0 shown */
        0x0125, 0, 0xFF,        /* LSLUTPM: all planes shown */
        0x0129, 0xFFFF,         /* LSSBM -1: draw on the screen */
        0x0137, 0xFFFF,         /* LSSCLPL -1: no clipping planes */
        0x0048, 0, 0,           /* SCSORG 0 0: screen origin */
        0x001B, 0,              /* KRHWSBOP 0: replace */
        0x001C, 0xFF,           /* KRHWSMSK: all planes written */
        0x0018, 0               /* KRHWSTDEF 0: no transparency */
    };
    unsigned i;
    for (i = 0; i < sizeof cmd / sizeof cmd[0]; ++i)
        ls_word(cmd[i]);
    ls_word(0x0023);            /* KRHWCCLR: clear to the background */
    ls_word(bg);
}

/* LSWRRST left top right bottom: rows top to bottom, two pixels a word,
 * the first in the low byte. */
/* LSWRRST for one row: room for the whole command first, then its words
 * in one tight loop (a row is at most 1029 words of the 4096). */
static void ls_row(unsigned y, unsigned x, const u8 *p, unsigned n)
{
    unsigned i, words = 5 + (n + 1) / 2;
    if (!ls_reserve(words))
        return;
    RAW_POKEW(L_FIFO, 0x001F);
    RAW_POKEW(L_FIFO, x);
    RAW_POKEW(L_FIFO, y);
    RAW_POKEW(L_FIFO, x + n - 1);
    RAW_POKEW(L_FIFO, y);
    for (i = 0; i + 1 < n; i += 2)
        RAW_POKEW(L_FIFO, p[i] | (p[i + 1] << 8));
    if (i < n)
        RAW_POKEW(L_FIFO, p[i]);
    ls_room -= words;
}

static void ls_close(void)
{
    unsigned i;
    if (!dead) {
        ls_word(0x0033);        /* the LUT found at startup */
        ls_word(0);
        ls_word(0);
        ls_word(256);
        for (i = 0; i < 768; ++i)
            ls_word(ls_saved[i]);
        if (ls_have_lut) {
            ls_word(0x0032);
            ls_word(ls_old_lut);
            ls_word(0);
        }
        if (ls_have_mask) {
            ls_word(0x0125);
            ls_word(0);
            ls_word(ls_old_mask);
        }
        ls_word(0x0124);        /* LSEMULEN 1: back to adapter emulation */
        ls_word(1);
        wait_start();
        while (!dead && ls_gsp(L_WCOUNT) != 0 && !wait_over(SECONDS(2)))
            ;
    }
}

/* ------------------------------------------------------------------ */
/* Verticom M-series boards: the M-16 (with ROM 2.1), M-16E and        */
/* M-256E.  The PC reaches the board's 68000 through a mailbox at      */
/* BC000h and two bits of the CGA ports that the board emulates, as    */
/* AutoCAD's driver does: the PC writes a command in the mailbox, sets */
/* bit 6 of 3D8h, waits for bit 4 of 3DAh to be 1, clears bit 6 and    */
/* waits for bit 4 to be 0 again; then the reply is in the mailbox.    */
/* The boards' ROMs draw nothing themselves, so PGCIMG loads a program */
/* of its own (m68k/vert.s), which takes the colours and the rows.     */
/* See hardware.md, under Verticom M-series firmware.                  */
/* ------------------------------------------------------------------ */
#define VT_SEG   0xBC00         /* the mailbox */
#define VT_MODE  0x3D8          /* bit 6: a command is ready */
#define VT_STAT  0x3DA          /* bit 4: the board has it (busy) */
#define VT_M16   1              /* M-16, ROM 2.1: 16 colours, 4-bit LUT */
#define VT_M16E  2              /* M-16E: 16 colours, 6-bit LUT */
#define VT_M256E 3              /* M-256E: 256 colours, 6-bit LUT */

/* PGCIMG's program, vt_prog_m16e and vt_prog_m16: the bytes, made from
 * m68k/vert.s by m68k/build.sh, are compiled in from this header. */
#include "vert68k.h"

static int vt_model;
static u8 vt_cga;               /* the CGA mode register, from the BIOS */
static unsigned vt_box;         /* mailbox bytes the board can use */
static unsigned vt_hdr;         /* 1 on the M-16: byte 0 is a header */
static int vt_text;             /* the text emulation was shown at first */
static int vt_other;            /* something answered, but not as a ROM */
static u8 vt_buf[264];          /* a command for PGCIMG's program */

/* Wait until bit 4 of 3DAh is 'want' (0 or 10h). */
static int vt_wait(unsigned want, unsigned ticks)
{
    unsigned n;
    wait_start();
    for (n = 1;; ++n) {
        if (((unsigned)PORT_IN(VT_STAT) & 0x10) == want)
            return 1;
        if (n % 32 == 0 && wait_over(ticks))
            return 0;
    }
}

/* Hand the board what is in its mailbox and wait until it has
 * finished with it. */
static int vt_go(unsigned ticks)
{
    int ok;
    PORT_OUT(VT_MODE, vt_cga | 0x40);
    ok = vt_wait(0x10, ticks);
    PORT_OUT(VT_MODE, vt_cga);
    return ok && vt_wait(0, ticks);
}

/* A command for the ROM: n bytes, then its reply (16 bytes) in r. */
static int vt_rom(const u8 *b, unsigned n, u8 *r, unsigned ticks)
{
    unsigned i;
    int ok;
    for (i = 0; i < n; ++i)
        RAW_POKEB(i, b[i]);
    ok = vt_go(ticks);
    for (i = 0; i < 16; ++i)
        r[i] = RAW_PEEKB(i);
    return ok;
}

/* A command for PGCIMG's program: vt_buf[0] to [n-1].  It answers A5h,
 * within 'ticks'. */
static int vt_sendt(unsigned n, unsigned ticks)
{
    unsigned i;
    if (dead)
        return 0;
    if (vt_hdr)
        RAW_POKEB(0, 0x80);
    for (i = 0; i < n; ++i)
        RAW_POKEB(vt_hdr + i, vt_buf[i]);
    if (!vt_go(ticks) || RAW_PEEKB(0) != 0xA5) {
        note("  no answer to command %02X\n", vt_buf[0]);
        dead = 1;
        return 0;
    }
    return 1;
}

static int vt_send(unsigned n)
{
    return vt_sendt(n, SECONDS(2));
}

/* x and y, 2 bytes each, low first, into vt_buf from byte b. */
static void vt_xy(unsigned b, unsigned x, unsigned y)
{
    vt_buf[b] = (u8)x;
    vt_buf[b + 1] = (u8)(x >> 8);
    vt_buf[b + 2] = (u8)y;
    vt_buf[b + 3] = (u8)(y >> 8);
}

/* How much of the mailbox the PC sees: 16 to 256 bytes that keep what
 * is written, without repeating. */
static unsigned vt_measure(void)
{
    unsigned s, k;
    for (s = 256; s > 16; s /= 2) {
        for (k = 0; k < s; ++k)
            RAW_POKEB(k, k ^ 0x5A);
        for (k = 0; k < s && RAW_PEEKB(k) == (k ^ 0x5A); ++k)
            ;
        if (k == s)
            break;
    }
    return s;
}

/* Load PGCIMG's program and start it. */
static int vt_load(void)
{
    static const u8 where[8] = { 0 }, start[2] = { 0x31, 0x03 };
    static const u8 jump[9] = { 0xC8, 0xBC, 0x4A, 0x06, 0x01, 0, 0, 0, 0 };
    static const u8 go[2] = { 0x81, 0xB7 };
    const u8 *prog;
    u8 b[264], r[16];
    u32 at;
    unsigned len, o, n, i, room;

    if (vt_model == VT_M16) {
        /* Download packets of at most 15 bytes after a header byte
         * (bit 7: the first, with BCh and the address; bit 6: the
         * last); then the start address to 1064Ah, then request B7. */
        prog = vt_prog_m16;
        len = sizeof vt_prog_m16;
        at = 0x11000L;
        for (o = 0; o < len; o += n) {
            i = o == 0 ? 5 : 1;
            n = len - o < 16 - i ? len - o : 16 - i;
            b[0] = (u8)((o == 0 ? 0x80 : 0) | (o + n == len ? 0x40 : 0) | (i - 1 + n));
            b[1] = 0xBC;
            b[2] = (u8)at;
            b[3] = (u8)(at >> 8);
            b[4] = (u8)(at >> 16);
            memcpy(b + i, prog + o, n);
            if (!vt_rom(b, i + n, r, SECONDS(2)) || r[0] != 0)
                return 0;
        }
        memcpy(b, jump, 9);
        memcpy(b + 5, prog, 4);         /* the program's first long */
        if (!vt_rom(b, 9, r, SECONDS(2)) || r[0] != 0 ||
            !vt_rom(go, 2, r, SECONDS(2)) || r[0] != 0)
            return 0;
        return 1;
    }
    /* M-16E and M-256E: opcode 00 tells where to load (200600h); 01
     * loads; 31 starts the program, at the address in its first long. */
    prog = vt_prog_m16e;
    len = sizeof vt_prog_m16e;
    if (!vt_rom(where, 8, r, SECONDS(2)) || r[1] != 0x00 || r[2] != 0x06 || r[3] != 0x20) {
        note("  the ROM does not load at 200600h (opcode 00 answered %02X %02X %02X %02X)\n",
             r[0], r[1], r[2], r[3]);
        return 0;
    }
    room = (vt_box < 192 ? vt_box : 192) - 6;
    at = 0x200600L;
    for (o = 0; o < len; o += n) {
        n = len - o < room ? len - o : room;
        b[0] = 0x01;
        b[1] = 0;
        b[2] = (u8)n;
        b[3] = (u8)(at + o);
        b[4] = (u8)((at + o) >> 8);
        b[5] = (u8)((at + o) >> 16);
        memcpy(b + 6, prog + o, n);
        if (!vt_rom(b, 6 + n, r, SECONDS(2)))
            return 0;
    }
    return vt_rom(start, 2, r, SECONDS(2)) && r[0] == 0;
}

/* Command C0 with n bytes: 1 when PGCIMG's program saw them all;
 * info gets the display shown and the bits a pel. */
static int vt_echo(unsigned n, u8 *info)
{
    unsigned i;
    u8 s = 0, t = 0;
    vt_buf[0] = 0xC0;
    vt_buf[1] = (u8)n;
    for (i = 0; i < n; ++i) {
        vt_buf[2 + i] = (u8)(i * 37 + 11);
        s += vt_buf[2 + i];
        t += s;
    }
    if (!vt_send(n + 2))
        return 0;
    info[0] = RAW_PEEKB(3);
    info[1] = RAW_PEEKB(4);
    return RAW_PEEKB(1) == s && RAW_PEEKB(2) == t;
}

/* pgcimg -d: test the drawing engine through PGCIMG's program, and
 * report what it finds (hardware.md, under "Testing the drawing
 * engine").  The replies to C7, C9, CA and CB: X (the engine's form of
 * x) and Y, as the engine reads its position back. */
static unsigned vt_X, vt_Y;

static int vt_at(void)
{
    vt_X = RAW_PEEKB(1) | (unsigned)RAW_PEEKB(2) << 8;
    vt_Y = (RAW_PEEKB(3) | (unsigned)RAW_PEEKB(4) << 8) & 0x3FF;
    return 1;
}

static int vt_pos(unsigned x, unsigned y)
{
    vt_buf[0] = 0xC7;
    vt_xy(1, x, y);
    return vt_send(5) && vt_at();
}

static int vt_steps(unsigned k, unsigned n)
{
    vt_buf[0] = 0xC9;
    vt_buf[1] = (u8)k;
    vt_buf[2] = (u8)n;
    return vt_send(3) && vt_at();
}

static void vt_put(unsigned x, unsigned y, unsigned c)
{
    vt_buf[0] = 0xC3;
    vt_buf[1] = 1;
    vt_xy(2, x, y);
    vt_buf[6] = (u8)c;
    vt_send(7);
}

static unsigned vt_get(unsigned x, unsigned y)
{
    vt_buf[0] = 0xC8;
    vt_buf[1] = 1;
    vt_xy(2, x, y);
    return vt_send(6) ? RAW_PEEKB(1) & (scr_colours - 1) : 99;
}

/* The pels at a few places, after a fill or a clear. */
static void vt_spots(void)
{
    static const unsigned short at[8][2] = {
        { 0, 0 }, { 639, 0 }, { 320, 64 }, { 320, 100 }, { 100, 128 },
        { 5, 300 }, { 600, 479 }, { 320, 240 }
    };
    unsigned i;
    note(" pels");
    for (i = 0; i < 8; ++i)
        note(" %u", vt_get(at[i][0], at[i][1]));
    note("\n");
}

static void vt_fill(unsigned mode, unsigned width, unsigned go, unsigned f, unsigned c,
                    unsigned waits)
{
    unsigned n;
    if (!vt_pos(0, 0))
        return;
    vt_buf[0] = 0xCB;
    vt_buf[1] = (u8)mode;
    vt_buf[2] = (u8)(mode >> 8);
    vt_buf[3] = (u8)width;
    vt_buf[4] = (u8)(width >> 8);
    vt_buf[5] = (u8)go;
    vt_buf[6] = (u8)(go >> 8);
    vt_buf[7] = (u8)f;
    vt_buf[8] = 0;
    vt_buf[9] = (u8)c;
    vt_buf[10] = (u8)waits;
    if (!vt_sendt(11, SECONDS(5)) || !vt_at())
        return;
    n = RAW_PEEKB(6) | (unsigned)RAW_PEEKB(7) << 8;
    note("    fill: mode %04X width %04X command %04X colour %u, %u waits:"
         " busy for %u reads, ends at (%u,%u);", mode, width, go, c, waits, n, vt_X, vt_Y);
    vt_spots();
}

static void vt_probe(void)
{
    static const unsigned short ys[] = {
        0, 1, 2, 4, 8, 16, 32, 63, 64, 65, 127, 128, 129, 191, 192, 255,
        256, 319, 320, 383, 384, 447, 448, 479, 480, 511
    };
    static const unsigned short xs[] = {
        1, 4, 5, 6, 9, 10, 127, 128, 255, 256, 320, 511, 512, 600, 639
    };
    static const unsigned short ybase[2] = { 0, 351 }, xbase[2] = { 0, 600 };
    unsigned i, b, k, v, w;

    note("  testing the drawing engine:\n");
    note("    position set at (0,y), read back as X,Y:");
    for (i = 0; i < sizeof ys / sizeof ys[0]; ++i) {
        if (!vt_pos(0, ys[i]))
            return;
        note("%s %u:%u,%u", i % 8 ? "" : "\n     ", ys[i], vt_X, vt_Y);
    }
    note("\n    position set at (x,10), read back as X,Y (X should be x/5*8 + x%%5):");
    for (i = 0; i < sizeof xs / sizeof xs[0]; ++i) {
        if (!vt_pos(xs[i], 10))
            return;
        note("%s %u:%u,%u", i % 8 ? "" : "\n     ", xs[i], vt_X, vt_Y);
    }
    note("\n    pels at (200,64k+7), k = 0-7, written 1-8, read back:");
    for (k = 0; k < 8; ++k)
        vt_put(200, 64 * k + 7, k + 1);
    for (k = 0; k < 8; ++k)
        note(" %u", vt_get(200, 64 * k + 7));
    note("\n");
    for (i = 0; i < 2; ++i) {
        note("    y bits b from (300,%u): pels 1 there and 2 at y xor 2^b read back as"
             " (should be 12):", ybase[i]);
        for (b = 0; b < 9 && !dead; ++b) {
            vt_put(300, ybase[i], 1);
            vt_put(300, ybase[i] ^ 1 << b, 2);
            v = vt_get(300, ybase[i]);
            w = vt_get(300, ybase[i] ^ 1 << b);
            note(" %u:%u%u", b, v, w);
        }
        note("\n");
    }
    for (i = 0; i < 2; ++i) {
        note("    x bits b from (%u,20), the same:", xbase[i]);
        for (b = 0; b < 10 && !dead; ++b) {
            if ((xbase[i] ^ 1 << b) > 639)
                continue;
            vt_put(xbase[i], 20, 1);
            vt_put(xbase[i] ^ 1 << b, 20, 2);
            v = vt_get(xbase[i], 20);
            w = vt_get(xbase[i] ^ 1 << b, 20);
            note(" %u:%u%u", b, v, w);
        }
        note("\n");
    }
    note("    steps (should end at 0,64; 0,0; 0,63; 160,0):");
    if (vt_pos(0, 0) && vt_steps(60, 64))       /* y + 1 */
        note(" %u,%u;", vt_X, vt_Y);
    if (vt_pos(0, 64) && vt_steps(20, 64))      /* y - 1 */
        note(" %u,%u;", vt_X, vt_Y);
    if (vt_pos(0, 64) && vt_steps(20, 1))
        note(" %u,%u;", vt_X, vt_Y);
    if (vt_pos(0, 0) && vt_steps(15, 100))      /* x + 1 */
        note(" %u,%u", vt_X, vt_Y);
    note("\n    pels at (0,0) (639,0) (320,64) (320,100) (100,128) (5,300) (600,479)"
         " (320,240), after:\n");
    vt_fill(0x1038, 0x480, 480 * 8 + 6, 0x88, 5, 0);    /* as the ROM clears */
    vt_fill(0x1038, 0x480, 480 * 8 + 6, 0x88, 6, 10);   /* the same, given time */
    vt_fill(0x1030, 0x680, 480 * 8 + 6, 0x00, 9, 10);   /* widths in pels */
    vt_fill(0x0038, 0x480, 480 * 8 + 6, 0x88, 10, 10);  /* no clipping */
    vt_buf[0] = 0xCC;                                    /* every pel */
    vt_buf[1] = 3;
    if (vt_sendt(2, SECONDS(10))) {
        note("    every pel written with colour 3:");
        vt_spots();
    }
}

static int vt_open(void)
{
    static const u8 status[3] = { 0x82, 0x50, 0x00 }, inquiry[1] = { 0xB0 };
    u8 b[16], saved[16], info[2];
    unsigned i;
    int ok;

    vt_cga = BIOS_CRTMODE();
    SETWIN(VT_SEG);
    note("Verticom M-series board (mailbox %04X:0000, ports %03Xh and %03Xh): ",
         VT_SEG, VT_MODE, VT_STAT);
    if (!vt_wait(0, 3)) {
        note("no (bit 4 of %03Xh stays 1)\n", VT_STAT);
        return 0;
    }
    /* On a real CGA this is its memory: put it back if no board is
     * found.  The M-16's ROM answers its status request (header 82h,
     * request 50h 00h) with header C1h, C2h or C5h and its power-on
     * test result; the M-16E's ROM answers 05h (an opcode it does not
     * know) and then its inquiry, B0h. */
    for (i = 0; i < 16; ++i)
        saved[i] = RAW_PEEKB(i);
    ok = vt_rom(status, 3, b, 3);
    if (ok && (b[0] == 0xC1 || b[0] == 0xC2 || b[0] == 0xC5) && b[1] <= 8) {
        vt_model = VT_M16;
        note("yes: an M-16 (its power-on test result is %u)\n", b[1]);
    } else if (ok && b[0] == 0x05) {
        ok = vt_rom(inquiry, 1, b, 3);
        if (ok && b[0] == 0 && b[4] == 0x80 && b[5] == 0x02 && b[6] == 0xE0 &&
            b[7] == 0x01 && (b[8] == 4 || b[8] == 8)) {
            vt_model = b[8] == 8 ? VT_M256E : VT_M16E;
            note("yes: model %u, %u bits a pel\n", b[1], b[8]);
        }
    }
    if (!vt_model) {
        if (ok && b[0] != status[0])
            vt_other = 1;       /* (it changed the mailbox) */
        note(vt_other ? "no: something answered, but not as a Verticom ROM "
             "(mailbox %02X %02X %02X %02X)\n" : "no\n", b[0], b[1], b[2], b[3]);
        for (i = 0; i < 16; ++i)
            RAW_POKEB(i, saved[i]);
        return 0;
    }
    board = VERTICOM;
    board_seg = VT_SEG;
    board_name = vt_model == VT_M16 ? "Verticom M-16"
                 : vt_model == VT_M16E ? "Verticom M-16E" : "Verticom M-256E";
    dead = 0;
    scr_w = 640;
    scr_h = 480;
    scr_colours = vt_model == VT_M256E ? 256 : 16;
    dac8 = vt_model == VT_M256E;        /* (256 greys; the LUT has 6 bits) */
    vt_hdr = vt_model == VT_M16;
    vt_box = vt_measure();
    note("  the PC sees %u bytes of mailbox; loading PGCIMG's program\n", vt_box);
    if (!vt_load()) {
        err = "the Verticom board did not take PGCIMG's program";
        dead = 1;
        return 0;
    }
    /* Check that the program runs and sees the whole mailbox. */
    for (;;) {
        i = vt_box - vt_hdr - 2;
        if (vt_echo(i < 255 ? i : 255, info))
            break;
        if (dead || vt_box == 16) {
            err = "PGCIMG's program on the Verticom board does not answer";
            dead = 1;
            return 0;
        }
        vt_box /= 2;
    }
    vt_text = info[0] == 4;
    note("  running; it uses %u bytes of mailbox; it showed %s\n", vt_box,
         vt_text ? "its text emulation" : "its graphics");
    if (opt_debug)
        vt_probe();
    return 1;
}

/* The LUT: pal holds 8 bits a primary, as many entries as colours. */
static void vt_lut(const u8 *pal)
{
    unsigned i, n, per = (vt_box - vt_hdr - 3) / 3;
    if (per > 85)
        per = 85;
    for (i = 0; i < scr_colours && !dead; i += n) {
        n = scr_colours - i < per ? scr_colours - i : per;
        vt_buf[0] = 0xC1;
        vt_buf[1] = (u8)i;
        vt_buf[2] = (u8)n;
        memcpy(vt_buf + 3, pal + 3 * i, 3 * n);
        vt_send(3 + 3 * n);
    }
}

static void vt_start(unsigned bg)
{
    vt_buf[0] = 0xC2;           /* clear to bg */
    vt_buf[1] = (u8)bg;
    if (vt_sendt(2, SECONDS(10)) && RAW_PEEKB(1))
        note("  the engine's fill did not clear the screen: PGCIMG's program "
             "wrote every pel instead\n");
    vt_buf[0] = 0xC5;           /* show the graphics */
    vt_send(1);
}

static void vt_row(unsigned y, unsigned x, const u8 *p, unsigned n)
{
    unsigned k, h, room;
    for (h = 6; n && !dead; h = 2) {
        room = vt_box - vt_hdr - h;
        k = n < room ? n : room;
        if (k > 255)
            k = 255;
        if (h == 6) {           /* C3 n x y: from (x, y) */
            vt_buf[0] = 0xC3;
            vt_buf[2] = (u8)x;
            vt_buf[3] = (u8)(x >> 8);
            vt_buf[4] = (u8)y;
            vt_buf[5] = (u8)(y >> 8);
        } else                  /* C4 n: on from there */
            vt_buf[0] = 0xC4;
        vt_buf[1] = (u8)k;
        memcpy(vt_buf + h, p, k);
        vt_send(h + k);
        p += k;
        n -= k;
    }
}

/* Hand the board back to its ROM, showing the text emulation again if
 * that was shown at the start. */
static void vt_close(void)
{
    static const u8 text[1] = { 0x40 };
    u8 r[16];
    if (dead)
        return;
    vt_buf[0] = 0xC6;
    if (!vt_send(1))
        return;
    if (vt_text && vt_model != VT_M16 && (!vt_rom(text, 1, r, SECONDS(2)) || r[0] != 0))
        note("  the board did not go back to its text emulation\n");
}

/* ------------------------------------------------------------------ */
/* Any board.                                                          */
/* ------------------------------------------------------------------ */
static int board_open(void)
{
    int found;
    /* The LIB Shell test goes first: it touches only 318h-31Fh, which
     * a PGC does not use, while the PGC test sends commands.  The
     * Verticom test goes before the PGC's, which would otherwise take
     * the RAM those boards have at C6000h for a PGC that does not
     * answer. */
    looking = 1;
    found = ls_open() || (board == NONE && !quit && vt_open()) ||
            (board == NONE && !quit && pgc_open());
    looking = 0;
    return found;
}

/* Load the LUT, clear the screen to colour bg and show it. */
static void board_start(const u8 *pal, unsigned bg)
{
    if (board == PGC) {
        pgc_lut(pal);
        pgc_put(0x0F);          /* CLEARS */
        pgc_put(bg);
        pgc_put(0xD0);          /* DISPLA 0: show the PGC's picture */
        pgc_put(0);
        pgc_send();
        pgc_showing = 1;
    } else if (board == VERTICOM) {
        vt_lut(pal);
        vt_start(bg);
    } else {
        ls_lut(pal);
        ls_start(bg);
    }
}

/* n pixels at x, y (y counts down from the top of the screen). */
static u32 t_board;             /* BIOS ticks spent sending rows */

static void board_row(unsigned y, unsigned x, const u8 *p, unsigned n)
{
    u32 t = BIOSTICKS();
    if (board == PGC)
        pgc_row(y, x, p, n);
    else if (board == VERTICOM)
        vt_row(y, x, p, n);
    else
        ls_row(y, x, p, n);
    t_board += BIOSTICKS() - t;
}

static void board_close(void)
{
    if (board == PGC)
        pgc_close();
    else if (board == LIBSHELL)
        ls_close();
    else if (board == VERTICOM)
        vt_close();
}

/* ------------------------------------------------------------------ */
/* From picture rows to screen rows: scaling, colour mapping and       */
/* dithering.                                                          */
/* ------------------------------------------------------------------ */
#define FMT_INDEX 0             /* rows of palette indices */
#define FMT_GRAY  1             /* rows of grey levels */
#define FMT_RGB   2             /* rows of R, G, B bytes */

static int fmt;                 /* what the decoder delivers */
static unsigned img_w, img_h;
static const char *img_type = "";
static u8 pal[768];             /* the LUT: the picture's palette, */
                                /* a grey ramp or a colour cube */
static unsigned pal_n;          /* entries in the picture's palette */
static u8 img_pal[768];         /* the picture's palette, when its */
static int from_pal;            /* indices are dithered (16 colours) */
static int opt_crop, opt_gray, opt_nodither, opt_verbose;
static int shown;               /* the board is showing the picture */
static u32 t_shown, t_sent;     /* BIOS ticks: picture started, all sent */

static int mode;                /* how rows are mapped (below) */
#define MAP_INDEX 0             /* copy the palette indices */
#define MAP_GRAY  1             /* dither to a grey ramp */
#define MAP_CUBE  2             /* dither to a 6x6x6 colour cube */
#define MAP_CUBE16 3            /* dither to 2 x 4 x 2 (16 colours) */

/* Scaling: a picture larger than the screen is shrunk to fit (unless
 * -c), keeping its shape, by picking pixels ('nearest neighbour').  The
 * scaled picture is s_num / s_den times the original; out_w x out_h of
 * it, starting skip_x, skip_y in, is shown at out_x, out_y. */
static u32 s_num = 1, s_den = 1;
static unsigned out_x, out_y, out_w, out_h, skip_x, skip_y;
static u16 xmap[MAXSCR];        /* source byte offset of each column */
static u8 line[MAXSCR];         /* the screen row being built */

/* Ordered dithering: quantize each 0-255 value to a level, plus one
 * when its remainder (0-63) beats the 8x8 Bayer threshold d of the
 * pixel's screen position.  lf[v] holds level * 64 + remainder, so that
 * (lf[v] + 63 - d) >> 6 is the result: one add and one shift. */
static u16 lf[256];
static u16 lf2[256];            /* the same for 2 levels (MAP_CUBE16) */
static const u8 bayer[64] = {
     0, 32,  8, 40,  2, 34, 10, 42,  48, 16, 56, 24, 50, 18, 58, 26,
    12, 44,  4, 36, 14, 46,  6, 38,  60, 28, 52, 20, 62, 30, 54, 22,
     3, 35, 11, 43,  1, 33,  9, 41,  51, 19, 59, 27, 49, 17, 57, 25,
    15, 47,  7, 39, 13, 45,  5, 37,  63, 31, 55, 23, 61, 29, 53, 21
};
static const u8 nodither[8] = { 31, 31, 31, 31, 31, 31, 31, 31 };

/* 'levels' evenly spaced levels in t: 2, 4, 6, 16 or 256 (255 /
 * (levels-1) is then a whole number). */
static void make_levels(u16 *t, unsigned levels)
{
    unsigned v, step = 255 / (levels - 1);
    for (v = 0; v < 256; ++v)
        t[v] = (u16)(v / step * 64 + (v % step) * 64 / step);
}

static unsigned luma(const u8 *p)
{
    return (p[0] * 77U + p[1] * 150U + p[2] * 29U) >> 8;
}

static int fail(const char *what)
{
    if (err == NULL)
        err = what;
    stop = 1;
    return 0;
}

/* Called by each decoder once img_w, img_h, fmt (and pal for indexed
 * pictures) are known: find the board, set the LUT and the scaling. */
static int begin(void)
{
    unsigned i, v, bg = 0, best = 999, levels, bytes;
    u32 sw, sh;

    if (!board_open())
        return fail(quit ? "Esc pressed while looking for the board"
                    : board != NONE ? "the board does not answer"
                    : pgc_nowrite ? "writes to the PGC's memory do not stick"
                    : "no board found");
    /* A board with 16 colours shows a palette of up to 16 as it is;
     * a larger one is dithered like a picture in RGB. */
    from_pal = fmt == FMT_INDEX && scr_colours < 256 && pal_n > scr_colours;
    if (from_pal)
        memcpy(img_pal, pal, sizeof pal);
    if (fmt == FMT_INDEX && !from_pal) {
        mode = MAP_INDEX;
        for (i = 0; i < 256; ++i) {
            u8 *p = pal + 3 * i;
            if (opt_gray)
                p[0] = p[1] = p[2] = (u8)luma(p);
            v = (unsigned)p[0] + p[1] + p[2];
            if (v < best && i < scr_colours) {  /* the darkest colour */
                best = v;                       /* is the background */
                bg = i;
            }
        }
    } else if (fmt == FMT_GRAY || opt_gray) {
        /* 256 greys with an 8-bit LUT; the IBM PGC and the boards with
         * 16 colours have 16 */
        mode = MAP_GRAY;
        levels = dac8 && scr_colours == 256 ? 256 : 16;
        make_levels(lf, levels);
        for (i = 0; i < 768; ++i)
            pal[i] = i / 3 < levels ? (u8)(i / 3 * (255 / (levels - 1))) : 0;
    } else if (scr_colours < 256) {
        /* 2 levels of red and blue, 4 of green (the eye's keenest) */
        mode = MAP_CUBE16;
        make_levels(lf2, 2);
        make_levels(lf, 4);
        memset(pal, 0, sizeof pal);
        for (i = 0; i < 16; ++i) {
            pal[3 * i] = (u8)(i / 8 * 255);
            pal[3 * i + 1] = (u8)(i / 2 % 4 * 85);
            pal[3 * i + 2] = (u8)(i % 2 * 255);
        }
    } else {
        /* 6 levels a primary: 0, 51, ... 255, exact even with 4 bits */
        mode = MAP_CUBE;
        make_levels(lf, 6);
        for (i = 0; i < 216; ++i) {
            pal[3 * i] = (u8)(i / 36 * 51);
            pal[3 * i + 1] = (u8)(i / 6 % 6 * 51);
            pal[3 * i + 2] = (u8)(i % 6 * 51);
        }
        memset(pal + 3 * 216, 0, 3 * 40);
    }

    if (!opt_crop && (img_w > scr_w || img_h > scr_h)) {
        if ((u32)img_w * scr_h > (u32)img_h * scr_w) {
            s_num = scr_w;
            s_den = img_w;
        } else {
            s_num = scr_h;
            s_den = img_h;
        }
    }
    sw = (u32)img_w * s_num / s_den;
    sh = (u32)img_h * s_num / s_den;
    if (sw == 0)
        sw = 1;
    if (sh == 0)
        sh = 1;
    out_w = sw < scr_w ? (unsigned)sw : scr_w;
    out_h = sh < scr_h ? (unsigned)sh : scr_h;
    skip_x = (unsigned)((sw - out_w) / 2);
    skip_y = (unsigned)((sh - out_h) / 2);
    out_x = (scr_w - out_w) / 2;
    out_y = (scr_h - out_h) / 2;
    bytes = fmt == FMT_RGB ? 3 : 1;     /* (an index for from_pal) */
    for (i = 0; i < out_w; ++i)
        xmap[i] = (u16)((u32)(i + skip_x) * s_den / s_num * bytes);

    note("Picture %ux%u shown %ux%u at %u,%u; loading the LUT and clearing\n",
         img_w, img_h, out_w, out_h, out_x, out_y);
    if (board == PGC)
        note("Switching the PGC to its picture (DISPLA 0): this text is no\n"
             "longer visible on a PGC that is also the PC's display\n");
    if (board == VERTICOM && vt_text)
        note("Switching the board to its graphics: this text is no longer\n"
             "visible if the board is also the PC's display\n");
    board_start(pal, bg);
    if (dead)
        return fail("the board does not answer");
    shown = 1;
    t_shown = BIOSTICKS();
    return 1;
}

/* The first scaled row that picture row y becomes. */
static u32 scaled(u32 y)
{
    return (y * s_num + s_den - 1) / s_den;
}

/* Whether picture row y appears on the screen (decoders skip work on
 * rows that do not). */
static int row_needed(unsigned y)
{
    u32 d = scaled(y), e = scaled((u32)y + 1);
    return d < e && e > skip_y && d < (u32)skip_y + out_h;
}

/* Map one picture row to screen row sy, into line[]. */
static void map_row(const u8 *src, unsigned sy)
{
    const u8 *t = opt_nodither ? nodither : bayer + ((sy & 7) << 3);
    const u8 *p;
    unsigned x, e, v, r, g, b;
    u8 add[8];                  /* 63 - threshold, by x & 7 */

    for (x = 0; x < 8; ++x)
        add[x] = (u8)(63 - t[(out_x + x) & 7]);
    if (mode == MAP_INDEX) {
        for (x = 0; x < out_w; ++x)
            line[x] = src[xmap[x]];
    } else if (mode == MAP_GRAY) {
        for (x = 0; x < out_w; ++x) {
            p = src + xmap[x];
            v = from_pal ? luma(img_pal + 3 * *p) : fmt == FMT_RGB ? luma(p) : *p;
            line[x] = (u8)((lf[v] + add[x & 7]) >> 6);
        }
    } else if (mode == MAP_CUBE16) {
        for (x = 0; x < out_w; ++x) {
            p = src + xmap[x];
            if (from_pal)
                p = img_pal + 3 * *p;
            e = add[x & 7];
            r = (lf2[p[0]] + e) >> 6;
            g = (lf[p[1]] + e) >> 6;
            b = (lf2[p[2]] + e) >> 6;
            line[x] = (u8)((r * 4 + g) * 2 + b);        /* r*8 + g*2 + b */
        }
    } else {
        for (x = 0; x < out_w; ++x) {
            p = src + xmap[x];
            e = add[x & 7];
            r = (lf[p[0]] + e) >> 6;
            g = (lf[p[1]] + e) >> 6;
            b = (lf[p[2]] + e) >> 6;
            line[x] = (u8)((r * 6 + g) * 6 + b);    /* r*36 + g*6 + b */
        }
    }
}

/* Picture row y (in the decoder's format) goes to the screen rows it
 * covers, if any. */
static void put_row(unsigned y, const u8 *src)
{
    u32 d = scaled(y), e = scaled((u32)y + 1);
    if (d < skip_y)
        d = skip_y;
    if (e > (u32)skip_y + out_h)
        e = (u32)skip_y + out_h;
    for (; d < e && !dead; ++d) {
        unsigned sy = out_y + (unsigned)(d - skip_y);
        map_row(src, sy);
        board_row(sy, out_x, line, out_w);
        if (++rows_sent % 32 == 0 || rows_sent == out_h)
            note("\r  %u of %u rows sent", rows_sent, out_h);
    }
    if (dead)
        fail("the board stopped answering");
}

/* ------------------------------------------------------------------ */
/* File input.                                                         */
/* ------------------------------------------------------------------ */
static FILE *fp;
static int at_eof;

static unsigned get8(void)
{
    int c = getc(fp);
    if (c == EOF) {
        at_eof = 1;
        return 0;
    }
    return (unsigned)c;
}

static unsigned get16le(void)
{
    unsigned a = get8();
    return a | (get8() << 8);
}

static unsigned get16be(void)
{
    unsigned a = get8();
    return (a << 8) | get8();
}

static u32 get32le(void)
{
    u32 a = get16le();
    return a | ((u32)get16le() << 16);
}

static u32 get32be(void)
{
    u32 a = get16be();
    return (a << 16) | get16be();
}

static void skip(u32 n)
{
    if (n)
        fseek(fp, (long)n, SEEK_CUR);
}

/* A row buffer of n bytes from the far heap; NULL if n is too big. */
static u8 *alloc(u32 n)
{
    u8 *p = n < 65000L ? (u8 *)malloc((unsigned)n) : NULL;
    if (p == NULL)
        fail("not enough memory");
    return p;
}

static u8 *rowbuf;              /* one decoded picture row */

/* ------------------------------------------------------------------ */
/* BMP: Windows and OS/2 bitmaps, 1, 4, 8, 16, 24 and 32 bits a pixel, */
/* uncompressed (or bit fields for 16 and 32 bits).                    */
/* ------------------------------------------------------------------ */
static u32 bmask[3];
static unsigned bshift[3], bbits[3];

/* Field c of a 16- or 32-bit pixel, scaled to 0-255. */
static unsigned bfield(u32 pix, int c)
{
    unsigned b = bbits[c];
    u32 v = (pix & bmask[c]) >> bshift[c];
    if (b == 0)
        return 0;
    if (b >= 8)
        return (unsigned)(v >> (b - 8));
    v <<= 8 - b;
    return (unsigned)(v | (v >> b));
}

static void load_bmp(void)
{
    u32 off, hsize, comp = 0, ncol = 0, w, h, stride, used, pix;
    unsigned bpp, i, x, y, n, mask, shift, c;
    int top_down = 0, os2;
    u8 *d;

    skip(10);                   /* "BM", file size, reserved */
    off = get32le();
    hsize = get32le();
    os2 = hsize == 12;
    if (os2) {                  /* OS/2 1.x header */
        w = get16le();
        h = get16le();
        get16le();
        bpp = get16le();
    } else if (hsize >= 40) {
        w = get32le();
        h = get32le();
        get16le();
        bpp = get16le();
        comp = get32le();
        skip(12);
        ncol = get32le();
        skip(4);
        if (h & 0x80000000UL) { /* negative: rows stored top to bottom */
            h = (~h + 1) & 0xFFFFFFFFUL;
            top_down = 1;
        }
    } else {
        fail("unsupported BMP header");
        return;
    }
    img_type = "BMP";
    img_w = (unsigned)w;
    img_h = (unsigned)h;
    if (at_eof || w == 0 || h == 0 || w > MAXW || h > MAXH) {
        fail(at_eof ? "file too short" : "unsupported picture size");
        return;
    }
    if (!(bpp == 1 || bpp == 4 || bpp == 8 || bpp == 16 || bpp == 24 ||
          bpp == 32) || !(comp == 0 || (comp == 3 && (bpp == 16 || bpp == 32)))) {
        fail("unsupported BMP format (compressed?)");
        return;
    }
    /* Bit fields: from the file, or the defaults (5-5-5 or 8-8-8). */
    if (comp == 3)
        for (c = 0; c < 3; ++c)
            bmask[c] = get32le();
    else if (bpp == 16) {
        bmask[0] = 0x7C00;
        bmask[1] = 0x03E0;
        bmask[2] = 0x001F;
    } else {
        bmask[0] = 0xFF0000L;
        bmask[1] = 0xFF00;
        bmask[2] = 0xFF;
    }
    for (c = 0; c < 3; ++c) {
        bshift[c] = bbits[c] = 0;
        if (bmask[c])
            while (!(bmask[c] >> bshift[c] & 1))
                ++bshift[c];
        while (bshift[c] + bbits[c] < 32 && (bmask[c] >> (bshift[c] + bbits[c]) & 1))
            ++bbits[c];
    }
    /* The palette follows the header: B, G, R (and a pad byte). */
    if (bpp <= 8) {
        fseek(fp, 14 + (long)hsize, SEEK_SET);
        n = ncol && ncol < (1U << bpp) ? (unsigned)ncol : 1U << bpp;
        pal_n = n;
        memset(pal, 0, sizeof pal);
        for (i = 0; i < n; ++i) {
            pal[3 * i + 2] = (u8)get8();
            pal[3 * i + 1] = (u8)get8();
            pal[3 * i] = (u8)get8();
            if (!os2)
                get8();
        }
    }
    fmt = bpp <= 8 ? FMT_INDEX : FMT_RGB;
    rowbuf = alloc(fmt == FMT_RGB ? 3 * w : w);
    if (rowbuf == NULL || !begin())
        return;

    fseek(fp, (long)off, SEEK_SET);
    stride = (w * bpp + 31) / 32 * 4;
    used = (w * bpp + 7) / 8;
    mask = (1 << bpp) - 1;
    for (i = 0; i < img_h && !stop; ++i) {
        y = top_down ? i : img_h - 1 - i;
        check_keys();
        if (!row_needed(y)) {
            skip(stride);
            continue;
        }
        d = rowbuf;
        if (bpp == 8 || bpp == 24) {
            /* Whole rows at once, far faster than byte by byte; BMP
             * keeps blue first. */
            if (fread(d, 1, (unsigned)used, fp) != (unsigned)used)
                at_eof = 1;
            if (bpp == 24)
                for (x = 0; x < img_w; ++x, d += 3) {
                    c = d[0];
                    d[0] = d[2];
                    d[2] = (u8)c;
                }
        } else if (bpp < 8) {   /* unpack, leftmost pixel in the high bits */
            for (x = 0, shift = 0, c = 0; x < img_w; ++x) {
                if (shift == 0) {
                    c = get8();
                    shift = 8;
                }
                shift -= bpp;
                *d++ = (u8)((c >> shift) & mask);
            }
        } else {
            for (x = 0; x < img_w; ++x, d += 3) {
                pix = bpp == 16 ? get16le() : get32le();
                d[0] = (u8)bfield(pix, 0);
                d[1] = (u8)bfield(pix, 1);
                d[2] = (u8)bfield(pix, 2);
            }
        }
        skip(stride - used);
        if (at_eof)
            fail("file too short");
        put_row(y, rowbuf);
    }
}

/* ------------------------------------------------------------------ */
/* Canonical Huffman codes, for both inflate and JPEG.  Decoding goes  */
/* a bit at a time as in Mark Adler's puff.c: count[len] codes have    */
/* each length, and the symbols are listed in code order.              */
/* ------------------------------------------------------------------ */
struct huff {
    u16 count[17];
    u16 sym[288];
};
static struct huff ht[8];       /* inflate: 0 and 1; JPEG: DC 0-3, AC 4-7 */

static unsigned zbit(void);
static unsigned jbit(void);

/* The next symbol, or -1 for an invalid code. */
static int huff_decode(const struct huff *h, int jpeg)
{
    unsigned code = 0, first = 0, index = 0, len, n;
    for (len = 1; len <= 16; ++len) {
        code |= jpeg ? jbit() : zbit();
        n = h->count[len];
        if (code >= first && code - first < n)
            return h->sym[index + code - first];
        index += n;
        first = (first + n) << 1;
        code <<= 1;
    }
    return -1;
}

/* Build a code from n code lengths (inflate's form). */
static void huff_build(struct huff *h, const u8 *len, unsigned n)
{
    u16 offs[17];
    unsigned i;
    memset(h->count, 0, sizeof h->count);
    for (i = 0; i < n; ++i)
        h->count[len[i]]++;
    h->count[0] = 0;
    offs[1] = 0;
    for (i = 1; i < 16; ++i)
        offs[i + 1] = offs[i] + h->count[i];
    for (i = 0; i < n; ++i)
        if (len[i])
            h->sym[offs[len[i]]++] = (u16)i;
}

/* ------------------------------------------------------------------ */
/* PNG: all colour types and bit depths, not interlaced.  The zlib     */
/* stream in the IDAT chunks is inflated (RFC 1950/1951) a byte at a   */
/* time into the row assembler, through a 32 KB window.               */
/* ------------------------------------------------------------------ */
static u8 *zwin;                /* the last 32 KB of output */
static unsigned zpos;
static unsigned zbuf, zcnt;     /* bits not yet used */
static u32 idat_left;           /* bytes left in this IDAT chunk */
static unsigned ctype, depth;   /* PNG colour type and bit depth */
static unsigned prb, pbpp;      /* row bytes, bytes per pixel (>= 1) */
static unsigned ppos, pfilt, py;
static u8 *pcur, *pprev;        /* this row and the one before */

/* The next byte of compressed data, across IDAT chunks. */
static unsigned zbyte(void)
{
    while (idat_left == 0) {
        skip(4);                /* CRC */
        idat_left = get32be();
        if (get32be() != 0x49444154L || at_eof) {     /* "IDAT" */
            fail("PNG data ends early");
            idat_left = 0;
            return 0;
        }
    }
    --idat_left;
    return get8();
}

static unsigned zbit(void)
{
    unsigned b;
    if (zcnt == 0) {
        zbuf = zbyte();
        zcnt = 8;
    }
    b = zbuf & 1;
    zbuf >>= 1;
    --zcnt;
    return b;
}

static unsigned zbits(unsigned n)
{
    unsigned v = 0, i;
    for (i = 0; i < n; ++i)
        v |= zbit() << i;
    return v;
}

static unsigned paeth(unsigned a, unsigned b, unsigned c)
{
    int pa = (int)b - (int)c, pb = (int)a - (int)c, pc = pa + pb;
    if (pa < 0) pa = -pa;
    if (pb < 0) pb = -pb;
    if (pc < 0) pc = -pc;
    return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}

/* a * b / 255, rounded: for blending with alpha (onto black). */
static unsigned mul255(unsigned a, unsigned b)
{
    unsigned t = a * b + 128;
    return (t + (t >> 8)) >> 8;
}

/* Undo the row's filter (PNG specification, section 9). */
static void png_unfilter(void)
{
    u8 *c = pcur, *p = pprev;
    unsigned i, n = prb, b = pbpp;
    switch (pfilt) {
    case 0:
        break;
    case 1:                     /* Sub */
        for (i = b; i < n; ++i)
            c[i] += c[i - b];
        break;
    case 2:                     /* Up */
        for (i = 0; i < n; ++i)
            c[i] += p[i];
        break;
    case 3:                     /* Average */
        for (i = 0; i < b; ++i)
            c[i] += p[i] >> 1;
        for (; i < n; ++i)
            c[i] += (c[i - b] + p[i]) >> 1;
        break;
    case 4:                     /* Paeth */
        for (i = 0; i < b; ++i)
            c[i] += p[i];
        for (; i < n; ++i)
            c[i] += paeth(c[i - b], p[i], p[i - b]);
        break;
    default:
        fail("bad PNG data");
    }
}

/* Convert an unfiltered row to the delivered format.  16-bit samples
 * keep their high byte; alpha blends onto black. */
static void png_convert(const u8 *s, u8 *d)
{
    unsigned x, st = depth == 16 ? 2 : 1, shift = 0, mask, mul, c = 0;
    switch (ctype) {
    case 0:                     /* grey */
    case 3:                     /* palette */
        if (depth >= 8) {
            for (x = 0; x < img_w; ++x)
                d[x] = s[x * st];
            break;
        }
        mask = (1 << depth) - 1;
        mul = ctype == 0 ? 255 / mask : 1;
        for (x = 0; x < img_w; ++x) {
            if (shift == 0) {
                c = *s++;
                shift = 8;
            }
            shift -= depth;
            d[x] = (u8)(((c >> shift) & mask) * mul);
        }
        break;
    case 4:                     /* grey and alpha */
        for (x = 0; x < img_w; ++x)
            d[x] = (u8)mul255(s[2 * x * st], s[(2 * x + 1) * st]);
        break;
    case 2:                     /* RGB */
        for (x = 0; x < 3 * img_w; ++x)
            d[x] = s[x * st];
        break;
    case 6:                     /* RGB and alpha */
        for (x = 0; x < img_w; ++x, d += 3) {
            c = s[(4 * x + 3) * st];
            d[0] = (u8)mul255(s[4 * x * st], c);
            d[1] = (u8)mul255(s[(4 * x + 1) * st], c);
            d[2] = (u8)mul255(s[(4 * x + 2) * st], c);
        }
        break;
    }
}

/* Each inflated byte: a filter type byte, then prb bytes of row. */
static void png_byte(unsigned b)
{
    u8 *t;
    if (ppos == 0)
        pfilt = b;
    else
        pcur[ppos - 1] = (u8)b;
    if (ppos++ < prb)
        return;
    ppos = 0;
    png_unfilter();
    check_keys();
    if (!stop && row_needed(py)) {
        png_convert(pcur, rowbuf);
        put_row(py, rowbuf);
    }
    t = pcur;                   /* this row is the next one's "previous" */
    pcur = pprev;
    pprev = t;
    if (++py >= img_h)
        stop = 1;
}

static void zput(unsigned b)
{
    zwin[zpos] = (u8)b;
    zpos = (zpos + 1) & 0x7FFF;
    png_byte(b);
}

static void inflate(void)
{
    static const u16 lbase[29] = {
        3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
        35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
    static const u8 lext[29] = {
        0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
        3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
    static const u16 dbase[30] = {
        1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
        257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145,
        8193, 12289, 16385, 24577 };
    static const u8 dext[30] = {
        0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
        7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };
    static const u8 order[19] = {
        16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
    static u8 lens[320];
    struct huff *hl = &ht[0], *hd = &ht[1];
    unsigned last, type, i, n, len, nlen, ndist;
    int sym;

    i = zbyte();                /* zlib header: deflate, no dictionary */
    n = zbyte();
    if ((i & 15) != 8 || ((i << 8) | n) % 31 || (n & 32)) {
        fail("bad PNG data");
        return;
    }
    do {
        last = zbit();
        type = zbits(2);
        if (type == 0) {        /* stored block */
            zcnt = 0;
            len = zbyte();
            len |= zbyte() << 8;
            zbyte();
            zbyte();
            while (len-- && !stop)
                zput(zbyte());
            continue;
        }
        if (type == 1) {        /* fixed codes */
            for (i = 0; i < 288; ++i)
                lens[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            huff_build(hl, lens, 288);
            memset(lens, 5, 30);
            huff_build(hd, lens, 30);
        } else if (type == 2) { /* dynamic codes */
            nlen = zbits(5) + 257;
            ndist = zbits(5) + 1;
            n = zbits(4) + 4;
            memset(lens, 0, 19);
            for (i = 0; i < n; ++i)
                lens[order[i]] = (u8)zbits(3);
            huff_build(hl, lens, 19);
            for (i = 0; i < nlen + ndist;) {
                sym = huff_decode(hl, 0);
                if (sym < 0)
                    break;
                if (sym < 16) {
                    lens[i++] = (u8)sym;
                    continue;
                }
                if (sym == 16) {
                    if (i == 0)
                        break;
                    len = lens[i - 1];
                    n = 3 + zbits(2);
                } else {
                    len = 0;
                    n = sym == 17 ? 3 + zbits(3) : 11 + zbits(7);
                }
                if (i + n > nlen + ndist)
                    break;
                while (n--)
                    lens[i++] = (u8)len;
            }
            if (i != nlen + ndist || nlen > 286 || ndist > 30) {
                fail("bad PNG data");
                return;
            }
            huff_build(hl, lens, nlen);
            huff_build(hd, lens + nlen, ndist);
        } else {
            fail("bad PNG data");
            return;
        }
        while (!stop) {         /* the block's literals and copies */
            sym = huff_decode(hl, 0);
            if (sym < 0 || sym > 285) {
                fail("bad PNG data");
                return;
            }
            if (sym < 256)
                zput(sym);
            else if (sym == 256)
                break;
            else {
                sym -= 257;
                len = lbase[sym] + zbits(lext[sym]);
                sym = huff_decode(hd, 0);
                if (sym < 0 || sym > 29) {
                    fail("bad PNG data");
                    return;
                }
                n = dbase[sym] + zbits(dext[sym]);
                while (len-- && !stop)
                    zput(zwin[(zpos - n) & 0x7FFF]);
            }
        }
    } while (!last && !stop);
}

static void load_png(void)
{
    static const u8 chans[7] = { 1, 0, 3, 1, 2, 0, 4 };
    u32 len, type, w = 0, h = 0, bits;
    unsigned i, n, il = 0;
    int have_ihdr = 0;

    img_type = "PNG";
    skip(8);                    /* signature */
    for (;;) {
        len = get32be();
        type = get32be();
        if (at_eof) {
            fail("no picture data in PNG file");
            return;
        }
        if (type == 0x49484452L) {              /* IHDR */
            w = get32be();
            h = get32be();
            depth = get8();
            ctype = get8();
            n = get8() | get8();                /* compression, filter */
            il = get8();
            if (n || ctype > 6 || !chans[ctype]) {
                fail("unsupported PNG format");
                return;
            }
            have_ihdr = 1;
            len -= 13;
        } else if (type == 0x504C5445L) {       /* PLTE */
            memset(pal, 0, sizeof pal);
            for (i = 0; i < 768 && i < len; ++i)
                pal[i] = (u8)get8();
            pal_n = i / 3;
            len -= i;
        } else if (type == 0x74524E53L && ctype == 3) { /* tRNS */
            for (i = 0; i < 256 && i < len; ++i) {
                n = get8();
                pal[3 * i] = (u8)mul255(pal[3 * i], n);
                pal[3 * i + 1] = (u8)mul255(pal[3 * i + 1], n);
                pal[3 * i + 2] = (u8)mul255(pal[3 * i + 2], n);
            }
            len -= i;
        } else if (type == 0x49444154L) {       /* IDAT */
            break;
        } else if (type == 0x49454E44L) {       /* IEND */
            fail("no picture data in PNG file");
            return;
        }
        skip(len + 4);          /* the rest, and the CRC */
    }
    if (!have_ihdr) {
        fail("bad PNG file");
        return;
    }
    img_w = (unsigned)w;
    img_h = (unsigned)h;
    if (w == 0 || h == 0 || w > MAXW || h > MAXH) {
        fail("unsupported picture size");
        return;
    }
    if (il) {
        fail("interlaced PNG not supported");
        return;
    }
    bits = (u32)chans[ctype] * depth;
    if (!(depth == 1 || depth == 2 || depth == 4 || depth == 8 || depth == 16) ||
        (ctype == 3 && depth > 8) || (ctype != 0 && ctype != 3 && depth < 8)) {
        fail("unsupported PNG format");
        return;
    }
    prb = (unsigned)((w * bits + 7) / 8);
    pbpp = (unsigned)((bits + 7) / 8);
    fmt = ctype == 3 ? FMT_INDEX : ctype == 0 || ctype == 4 ? FMT_GRAY : FMT_RGB;
    if ((w * bits + 7) / 8 >= 65000L) {
        fail("unsupported picture size");
        return;
    }
    zwin = alloc(32768L);
    pcur = alloc(prb);
    pprev = alloc(prb);
    rowbuf = alloc(fmt == FMT_RGB ? 3 * w : w);
    if (stop || !begin())
        return;
    memset(pprev, 0, prb);      /* the row above the first is zeros */
    idat_left = len;
    inflate();
    if (py < img_h)
        fail("PNG data ends early");
}

/* ------------------------------------------------------------------ */
/* JPEG: baseline and extended sequential Huffman JPEG (JFIF), grey or */
/* YCbCr, with 1x or 2x chroma subsampling either way.  Progressive    */
/* JPEG would need the whole picture's coefficients in memory, so it   */
/* is not supported.                                                   */
/* ------------------------------------------------------------------ */
struct comp {
    unsigned id, h, v, tq, td, ta, sx, sy;
    int pred;                   /* DC predictor */
    int q[64];                  /* dequantization, with the IDCT scaling */
    u8 *rows[16];               /* this MCU row of the component */
};
static struct comp jc[3];
static int blk[64];
static unsigned jbuf, jcnt, jmark;

/* Zigzag order to natural order. */
static const u8 zz[64] = {
     0,  1,  8, 16,  9,  2,  3, 10, 17, 24, 32, 25, 18, 11,  4,  5,
    12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13,  6,  7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63
};

/* The next bit of entropy-coded data.  FF 00 stands for FF; at any
 * other marker, zeros are supplied. */
static unsigned jbit(void)
{
    unsigned c;
    if (jcnt == 0) {
        c = 0;
        if (!jmark) {
            c = get8();
            if (c == 0xFF) {
                do                      /* (FF bytes may pad a marker) */
                    jmark = get8();
                while (jmark == 0xFF);
                c = jmark ? 0 : 0xFF;
            }
        }
        jbuf = c;
        jcnt = 8;
    }
    --jcnt;
    return (jbuf >> jcnt) & 1;
}

/* An s-bit signed value (JPEG's RECEIVE and EXTEND). */
static int jvalue(unsigned s)
{
    unsigned v = 0, i;
    for (i = 0; i < s; ++i)
        v = (v << 1) | jbit();
    if (v < (1U << (s - 1)))
        return (int)v - (int)((1U << s) - 1);
    return (int)v;
}

/* At a restart marker: skip to it and reset the DC predictors. */
static void jrestart(void)
{
    jcnt = 0;
    if (!jmark) {
        while (get8() != 0xFF && !at_eof)
            ;
        while (get8() == 0xFF && !at_eof)
            ;
    }
    jmark = 0;
    jc[0].pred = jc[1].pred = jc[2].pred = 0;
}

/* Decode one 8x8 block into blk[].  Returns 1 if it has AC terms, 0 if
 * only DC, -1 if the data is bad. */
static int jblock(struct comp *c)
{
    int s, r, k, ac = 0;
    memset(blk, 0, sizeof blk);
    s = huff_decode(&ht[c->td], 1);
    if (s < 0 || s > 15)
        return -1;
    if (s)
        c->pred += jvalue(s);
    blk[0] = c->pred * c->q[0];
    for (k = 1; k < 64; ++k) {
        s = huff_decode(&ht[4 + c->ta], 1);
        if (s < 0)
            return -1;
        r = s >> 4;
        s &= 15;
        if (s == 0) {
            if (r != 15)
                break;          /* end of block */
            k += 15;            /* sixteen zeros */
            continue;
        }
        k += r;
        if (k > 63)
            return -1;
        blk[zz[k]] = jvalue(s) * c->q[zz[k]];
        ac = 1;
    }
    return ac;
}

/* MUL(v, c) is (v * c) >> 8 for a variable v and a constant c below 768,
 * done as two 16-bit multiplies: v * c = v * (c / 256) * 256 + v * (c % 256),
 * and v * (c % 256) is split the same way by v's high and low bytes.
 * Unsigned arithmetic wraps, so the result is exact whenever it fits an
 * int.  A long multiply would call the compiler's 32-bit multiply routine
 * instead: several times slower on any 16-bit processor, 386 included. */
#define MUL(v, c) ((int)((c) / 256 * (unsigned)(v) + \
                         (unsigned)((v) >> 8) * ((c) & 255) + \
                         (((unsigned)(v) & 255) * ((c) & 255) >> 8)))

/* One 8-point IDCT, in place, of p[0], p[s], ... p[7s]: the Arai-Agui-
 * Nakajima flow graph (as in IJG's jidctfst.c), with 8-bit constants. */
static void idct1(int *p, int s)
{
    int t0, t1, t2, t3, t4, t5, t6, t7, t10, t11, t12, t13;
    int z5, z10, z11, z12, z13;

    if (s == 8 && !(p[8] | p[16] | p[24] | p[32] | p[40] | p[48] | p[56])) {
        p[8] = p[16] = p[24] = p[32] = p[40] = p[48] = p[56] = p[0];
        return;                 /* a column with no AC terms */
    }
    t10 = p[0] + p[4 * s];      /* even part */
    t11 = p[0] - p[4 * s];
    t13 = p[2 * s] + p[6 * s];
    t12 = p[2 * s] - p[6 * s];
    t12 = MUL(t12, 362) - t13;                          /* 1.414213562 */
    t0 = t10 + t13;
    t3 = t10 - t13;
    t1 = t11 + t12;
    t2 = t11 - t12;
    z13 = p[5 * s] + p[3 * s];  /* odd part */
    z10 = p[5 * s] - p[3 * s];
    z11 = p[s] + p[7 * s];
    z12 = p[s] - p[7 * s];
    t7 = z11 + z13;
    t11 = z11 - z13;
    t11 = MUL(t11, 362);                                /* 1.414213562 */
    z5 = z10 + z12;
    z5 = MUL(z5, 473);                                  /* 1.847759065 */
    t10 = MUL(z12, 277) - z5;                           /* 1.082392200 */
    t12 = z5 - MUL(z10, 669);                           /* 2.613125930 */
    t6 = t12 - t7;
    t5 = t11 - t6;
    t4 = t10 + t5;
    p[0] = t0 + t7;
    p[7 * s] = t0 - t7;
    p[s] = t1 + t6;
    p[6 * s] = t1 - t6;
    p[2 * s] = t2 + t5;
    p[5 * s] = t2 - t5;
    p[4 * s] = t3 + t4;
    p[3 * s] = t3 - t4;
}

static u8 clamp(int v)
{
    return (u8)(v < 0 ? 0 : v > 255 ? 255 : v);
}

/* Inverse-transform blk[] into 8 rows at column x.  The dequantization
 * left the values 4 times too large and the two passes add 8 more, so
 * the result is divided by 32, then 128 is added back. */
static void jput(int ac, u8 **rows, unsigned x)
{
    unsigned i, j;
    int *p;
    u8 *o;
    if (!ac) {                  /* flat block */
        u8 v = clamp(((blk[0] + 16) >> 5) + 128);
        for (i = 0; i < 8; ++i)
            memset(rows[i] + x, v, 8);
        return;
    }
    for (i = 0; i < 8; ++i)
        idct1(blk + i, 8);
    for (i = 0; i < 8; ++i) {
        p = blk + 8 * i;
        idct1(p, 1);
        o = rows[i] + x;
        for (j = 0; j < 8; ++j)
            o[j] = clamp(((p[j] + 16) >> 5) + 128);
    }
}

static void load_jpeg(void)
{
    /* cos(k pi / 16) * sqrt(2), in 1/16384ths: the AAN scale factors */
    static const u16 aan[8] = { 16384, 22725, 21407, 19266,
                                16384, 12873, 8867, 4520 };
    static u16 qt[4][64];
    static int cr_r[256], cb_b[256], cr_g[256], cb_g[256];
    struct comp *c;
    unsigned m, len, i, j, k, n, nc = 0, ns, ri = 0, rleft, hmax = 1, vmax = 1;
    unsigned mx, my, mcus_x, mcus_y, x, v, h, gray;
    unsigned so[3];             /* scan order of the components */
    int r;
    u32 y;
    u8 *d, *yr, *cbr, *crr;

    img_type = "JPEG";
    skip(2);                    /* SOI */
    for (;;) {                  /* markers up to the start of scan */
        if (get8() != 0xFF) {
            fail("bad JPEG file");
            return;
        }
        do
            m = get8();
        while (m == 0xFF);
        if (at_eof) {
            fail("JPEG file ends early");
            return;
        }
        if (m == 0x01 || m == 0xD8 || (m >= 0xD0 && m <= 0xD7))
            continue;           /* markers without a length */
        if (m == 0xD9) {
            fail("no picture in JPEG file");
            return;
        }
        len = get16be();
        if (len < 2) {
            fail("bad JPEG file");
            return;
        }
        len -= 2;
        if (m == 0xDB) {        /* DQT: quantization tables */
            while (len >= 65) {
                n = get8();     /* precision (8 or 16 bits) and table */
                k = n >> 4 ? 129 : 65;
                if (len < k) {
                    fail("bad JPEG file");
                    return;
                }
                len -= k;
                for (k = 0; k < 64; ++k)
                    qt[n & 3][zz[k]] = n >> 4 ? get16be() : get8();
            }
        } else if (m == 0xC4) { /* DHT: Huffman tables */
            while (len >= 17) {
                struct huff *t;
                n = get8();
                t = &ht[(n >> 4 ? 4 : 0) + (n & 3)];
                t->count[0] = 0;
                for (k = 1, j = 0; k <= 16; ++k)
                    j += t->count[k] = (u16)get8();
                if (j > 256 || len < 17 + j) {
                    fail("bad JPEG file");
                    return;
                }
                for (k = 0; k < j; ++k)
                    t->sym[k] = (u16)get8();
                len -= 17 + j;
            }
        } else if (m == 0xC0 || m == 0xC1) {   /* SOF: frame header */
            if (get8() != 8) {
                fail("only 8-bit JPEG is supported");
                return;
            }
            img_h = get16be();
            img_w = get16be();
            nc = get8();
            if (nc != 1 && nc != 3) {
                fail("CMYK JPEG not supported");
                return;
            }
            if (len < 6 + 3 * nc) {
                fail("bad JPEG file");
                return;
            }
            for (i = 0; i < nc; ++i) {
                jc[i].id = get8();
                n = get8();
                jc[i].h = n >> 4;
                jc[i].v = n & 15;
                jc[i].tq = get8() & 3;
            }
            len -= 6 + 3 * nc;
        } else if (m >= 0xC2 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) {
            fail(m == 0xC2 ? "progressive JPEG not supported"
                           : "unsupported JPEG type");
            return;
        } else if (m == 0xDD && len >= 2) {    /* DRI: restart interval */
            ri = get16be();
            len -= 2;
        } else if (m == 0xDA) { /* SOS: start of scan */
            break;
        }
        skip(len);
    }

    ns = get8();
    if (nc == 0 || ns != nc) {
        fail(nc ? "multi-scan JPEG not supported" : "bad JPEG file");
        return;
    }
    for (i = 0; i < ns; ++i) {
        k = get8();
        n = get8();
        for (j = 0; j < nc && jc[j].id != k; ++j)
            ;
        if (j == nc) {
            fail("bad JPEG file");
            return;
        }
        so[i] = j;
        jc[j].td = (n >> 4) & 3;
        jc[j].ta = n & 3;
    }
    skip(3);                    /* spectral selection: fixed in baseline */
    if (img_w == 0 || img_h == 0 || img_w > MAXW) {
        fail("unsupported picture size");
        return;
    }
    /* Sampling: 1 or 2 in each direction.  A lone component has one
     * block per MCU whatever its factors say. */
    for (i = 0; i < nc; ++i) {
        c = &jc[i];
        if (nc == 1)
            c->h = c->v = 1;
        if (c->h < 1 || c->h > 2 || c->v < 1 || c->v > 2) {
            fail("unsupported JPEG sampling");
            return;
        }
        if (c->h > hmax)
            hmax = c->h;
        if (c->v > vmax)
            vmax = c->v;
    }
    mcus_x = (img_w + 8 * hmax - 1) / (8 * hmax);
    mcus_y = (img_h + 8 * vmax - 1) / (8 * vmax);
    /* Grey: a one-component picture, or -g with a full-size Y. */
    gray = nc == 1 || (opt_gray && jc[0].h == hmax && jc[0].v == vmax);
    fmt = gray ? FMT_GRAY : FMT_RGB;
    for (i = 0; i < nc; ++i) {
        c = &jc[i];
        c->sx = c->h < hmax;
        c->sy = c->v < vmax;
        c->pred = 0;
        /* Dequantization with the AAN scale factors folded in, times 4
         * for precision in the 16-bit IDCT. */
        for (k = 0; k < 64; ++k)
            c->q[k] = (int)(((((long)qt[c->tq][k] * aan[k >> 3] + 8192) >> 14)
                             * aan[k & 7] + 2048) >> 12);
        if (i == 0 || !gray)
            for (k = 0; k < 8 * c->v; ++k)
                if ((c->rows[k] = alloc(8L * mcus_x * c->h)) == NULL)
                    return;
    }
    if (!gray) {
        rowbuf = alloc(3L * img_w);
        for (i = 0; i < 256; ++i) {     /* YCbCr to RGB (JFIF) */
            long t = (long)i - 128;
            cr_r[i] = (int)((91881L * t + 32768L) >> 16);
            cb_b[i] = (int)((116130L * t + 32768L) >> 16);
            cr_g[i] = (int)((46802L * t + 32768L) >> 16);
            cb_g[i] = (int)((22554L * t + 32768L) >> 16);
        }
    }
    if (stop || !begin())
        return;

    jcnt = jmark = 0;
    rleft = ri;
    for (my = 0; my < mcus_y && !stop; ++my) {
        for (mx = 0; mx < mcus_x && !stop; ++mx) {
            if (ri) {
                if (rleft == 0) {
                    jrestart();
                    rleft = ri;
                }
                --rleft;
            }
            for (i = 0; i < nc && !stop; ++i) {
                c = &jc[so[i]];
                for (v = 0; v < c->v && !stop; ++v)
                    for (h = 0; h < c->h && !stop; ++h) {
                        r = jblock(c);
                        if (r < 0)
                            fail("bad JPEG data");
                        else if (c == jc || !gray)  /* (skip unused chroma) */
                            jput(r, c->rows + 8 * v, 8 * (mx * c->h + h));
                    }
            }
            if (at_eof)
                fail("JPEG file ends early");
        }
        /* Deliver this MCU row's picture rows (even after bad data). */
        for (j = 0; j < 8 * vmax && !quit && !dead; ++j) {
            y = (u32)my * 8 * vmax + j;
            if (y >= img_h)
                break;
            check_keys();
            if (!row_needed((unsigned)y))
                continue;
            if (gray) {
                put_row((unsigned)y, jc[0].rows[j]);
                continue;
            }
            yr = jc[0].rows[j >> jc[0].sy];
            cbr = jc[1].rows[j >> jc[1].sy];
            crr = jc[2].rows[j >> jc[2].sy];
            for (x = 0, d = rowbuf; x < img_w; ++x, d += 3) {
                int yy = yr[x >> jc[0].sx];
                unsigned cb = cbr[x >> jc[1].sx], cr = crr[x >> jc[2].sx];
                d[0] = clamp(yy + cr_r[cr]);
                d[1] = clamp(yy - cb_g[cb] - cr_g[cr]);
                d[2] = clamp(yy + cb_b[cb]);
            }
            put_row((unsigned)y, rowbuf);
        }
    }
}

/* ------------------------------------------------------------------ */

static void on_break(int sig)
{
    (void)sig;
    quit = 1;
    signal(SIGINT, on_break);
}

/* -r: restart a PGC whose picture is left on show, as at power-up, back
 * on its text display: the cold restart flag.  Only a board with a PGC
 * type byte (0 to 4) whose memory keeps what is written is touched, and
 * not a LIB Shell board. */
static int reset_pgc(void)
{
    static const unsigned segs[2] = { 0xC600, 0xC640 };
    unsigned type;
    int i;
    for (i = 0; i < 2; ++i) {
        SETWIN(segs[i]);
        type = pgc_steady(P_TYPE);
        if (type > 4 || ls_probe())
            continue;
        pgc_set(P_ERREN, 1);
        if (pgc_get(P_ERREN) != 1)
            continue;
        say("pgcimg: restarting the PGC at %04X:0000\n", segs[i]);
        pgc_set(P_COLD, 1);
        if (pgc_flag_clears(P_COLD, SECONDS(15))) {
            say("pgcimg: done\n");
            return 0;
        }
        say("pgcimg: the board did not restart: switch the PC off and on\n");
        return 1;
    }
    say("pgcimg: no PGC found\n");
    return 1;
}

static void usage(void)
{
    puts("PGCIMG " VERSION " - show BMP, PNG and JPEG pictures on an IBM PGC, a Matrox PG board\n"
         "or another PGC-compatible board\n"
         "\n"
         "usage: PGCIMG [-c] [-g] [-n] [-v] [-d] picture\n"
         "       PGCIMG -r\n"
         "  -c  crop pictures larger than the screen instead of shrinking them\n"
         "  -g  grey scale\n"
         "  -n  no dithering\n"
         "  -v  describe the board and the picture afterwards\n"
         "  -d  diagnose: report each step as it happens\n"
         "  -r  restart a PGC left showing a picture (back to its text)\n"
         "\n"
         "Press a key to return to DOS; Esc stops loading.");
    exit(1);
}

int main(int argc, char **argv)
{
    const char *name = NULL;
    unsigned m[4];
    int i, c, opt_reset = 0;

    for (i = 1; i < argc; ++i) {
        if ((argv[i][0] == '-' || argv[i][0] == '/') && argv[i][1] &&
            !argv[i][2]) {      /* -x or /x */
            switch (argv[i][1] | 0x20) {
            case 'c': opt_crop = 1; break;
            case 'g': opt_gray = 1; break;
            case 'n': opt_nodither = 1; break;
            case 'v': opt_verbose = 1; break;
            case 'd': opt_debug = 1; break;
            case 'r': opt_reset = 1; break;
            default: usage();
            }
        } else if (name == NULL)
            name = argv[i];
        else
            usage();
    }
    tee = !isatty(fileno(stdout));
    if (opt_reset)
        return reset_pgc();
    if (name == NULL)
        usage();
    fp = fopen(name, "rb");
    if (fp == NULL) {
        say("pgcimg: cannot open %s\n", name);
        return 1;
    }
    setvbuf(fp, NULL, _IOFBF, 4096);
    /* The spacing (port reads before each board access) starts at 2,
     * the fastest on one 386 with an IBM PGC.  PGCWAIT sets it instead,
     * for good. */
    if (getenv("PGCWAIT") != NULL) {
        gap_reads = (unsigned)atoi(getenv("PGCWAIT"));
        gap_fixed = 1;
    }
    if (gap_reads < 1 || gap_reads > 1000) {
        gap_reads = 2;
        gap_fixed = 0;
    }
    gap_first = gap_reads;
    note("PGCIMG " VERSION ": diagnosing %s\n", name);
    for (i = 0; i < 4; ++i)
        m[i] = get8();
    rewind(fp);
    at_eof = 0;
    signal(SIGINT, on_break);

    if (m[0] == 'B' && m[1] == 'M')
        load_bmp();
    else if (m[0] == 0x89 && m[1] == 'P' && m[2] == 'N' && m[3] == 'G')
        load_png();
    else if (m[0] == 0xFF && m[1] == 0xD8)
        load_jpeg();
    else
        fail("not a BMP, PNG or JPEG file");
    t_sent = BIOSTICKS() - t_shown;

    if (board != NONE) {
        if (shown && !quit && !dead) {
            note("\nWaiting for a key\n");
            c = getch();        /* the picture stays until a key */
            if (c == 0 || c == 0xE0)
                (void)getch();
        }
        board_close();
    }
    fclose(fp);

    if (light && !gap_fixed)    /* the spacing for full checking */
        gap_reads = gap_full;
    if (opt_verbose) {
        say("PGCIMG " VERSION "\n");
        if (board != NONE)
            say("Board:   %s at %04X:0000, %ux%u, %d-bit LUT\n",
                board_name, board_seg, scr_w, scr_h,
                board != VERTICOM ? (dac8 ? 8 : 4) : vt_model == VT_M16 ? 4 : 6);
        if (board == PGC) {
            say("Bus:     %lu bus retries, %lu bad pointer reads, spacing %u port reads\n",
                bus_retries, bad_reads, gap_reads);
            say("Checks:  %lu writes: %lu%% checked lightly (one read-back), "
                "%lu%% picture bytes not read back\n", writes,
                writes ? light_writes * 100 / writes : 0,
                writes ? unread_writes * 100 / writes : 0);
        }
        if (shown) {
            say("Picture: %s %ux%u, shown %ux%u\n",
                img_type, img_w, img_h, out_w, out_h);
            t_sent = t_sent * 100 / 182;        /* (tenths of a second) */
            t_board = t_board * 100 / 182;
            t_waited = t_waited * 100 / 182;
            say("Time:    %lu.%lu s in all, %lu.%lu s of it sending rows to the board",
                t_sent / 10, t_sent % 10, t_board / 10, t_board % 10);
            if (board == PGC)
                say(" (%lu.%lu s waiting for it)", t_waited / 10, t_waited % 10);
            say("\n");
        }
    }
    if (err_count)
        say("pgcimg: the board reported %lu error%s: the first %u (%s), the last %u (%s)\n",
            err_count, err_count > 1 ? "s" : "", first_err, err_name(first_err),
            board_err, err_name(board_err));
    else if (board_err)
        say("pgcimg: the board reported error %u\n", board_err);
    if (err == NULL && dead)
        err = "the board stopped answering";
    if (pgc_reset)
        say("pgcimg: the board was restarted to bring back the text display\n");
    if (opt_debug) {
        say("%lu bus retries (writes that did not read back), %lu bad pointer "
            "reads,\n%lu reads that changed; spacing %u port reads (started at %u%s)\n",
            bus_retries, bad_reads, read_changes, gap_reads, gap_first,
            gap_fixed ? ", from PGCWAIT" : "");
        for (i = 0; i < (int)bad_n; ++i)
            say("  wrote %02X at %03Xh, read back %02X\n",
                bad_want[i], bad_at[i], bad_got[i]);
    }
    if (err == NULL && board == NONE)
        err = "no board found";
    if (err != NULL) {
        say("pgcimg: %s: %s\n", name, err);
        if (board == NONE && pgc_nowrite)
            say("A byte written at %04X:0308 did not read back.  Turn off BIOS shadowing\n"
                "and caching of C0000-C7FFF, and keep memory managers off C6000-C7FFF\n"
                "(for EMM386: X=C600-C7FF).  A board left stuck by another program\n"
                "needs the PC switched off and on.\n", pgc_nowrite);
        else if (board == NONE && !quit)
            say("Looked for a LIB Shell board at C600h (or $PG1281), a Verticom "
                "M-series board\nat BC000h and a PGC at C6000h and C6400h.\n");
        if (board == NONE && vt_other)
            say("Something answered at ports 3D8h and 3DAh like a Verticom "
                "M-series board, but\nnot as its ROM does.  If VERT.COM is "
                "loaded, take it out of CONFIG.SYS and\nrestart: PGCIMG "
                "loads a program of its own into the board.\n");
        return 1;
    }
    return 0;
}
