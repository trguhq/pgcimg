/*
 * Simulated boards for testing pgcimg.c on a PC host (Linux, gcc).
 * Copyright (c) 2026 trguhq.  MIT License: see LICENSE.
 *
 * run_tests.py compiles pgcimg.c with its hardware access (PEEKB, POKEB,
 * PEEKW, POKEW, SETWIN, BIOSTICK, PORT61) redirected to the functions
 * here, and links this file.  The environment selects the board:
 *
 *   SIM=ibm      IBM PGC: board type 3, LUT with 4 bits a primary
 *   SIM=matrox   Matrox PG-640A in PGC mode: answers FLAGRD 30, takes LUTX
 *   SIM=pg1280   Matrox PG-1280 in PGC mode: 1280 x 1024
 *   SIM=vmi      VMI Image Manager 1024: type 2 at 3FAh, 1024 x 800, takes
 *                LUTX; 3 at 3F8h as if copying IBM, but no IBM self-test
 *                results; answers neither FLAGRD 21 nor FLAGRD 30
 *   SIM=vmi640   the same in its 640 x 480 mode (type 6), with 0 at 3F8h
 *   SIM=ls       Matrox PG Series 1 with the LIB Shell, 8-bit DAC
 *   SIM=ls4      the same with a 4-bit DAC
 *   SIM=none     no board
 *   SIMSEG=C640  where the board is (hex segment; default C600)
 *   SIMSLOW=n    command bytes or words the board takes per port 61h read
 *                (default 1; 0 = a board that never answers)
 *   SIMOUT=f.ppm the screen, written when the program restores the LUT
 *   SIMWARM=0    a PGC that ignores the warm restart flag
 *   SIMSTUCK=1   a PGC left inside an unfinished IMAGEW by another program
 *   SIMNOWRITE=1 a communication area that does not keep what is written
 *                (as with BIOS shadowing): reads return the start-up copy
 *   SIMFLAKY=n   every nth byte access to a PGC fails: the write is lost,
 *                the read returns FFh (an access cut short on a fast PC)
 *   SIMDIE=n     a PGC that stops taking commands after n bytes (stuck in
 *                a command), until a cold restart
 *   SIMNODISP=1  a PGC that does not go back to its text display (DISPLA 1)
 *                until a cold restart
 *
 * The boards check what the program sends: command formats, ring and FIFO
 * overflows, values out of range, the board left in hex mode, the display
 * not restored.  Each finding is printed as "SIM PROBLEM", and the count
 * at exit as "problems N".  The board only works while the program pauses
 * (reads port 61h), so a program that polled without pausing would make
 * no progress: "max polls without pause" reports the longest run of
 * pointer reads between pauses.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { NONE, IBM, MATROX, PG1280, LS, LS4, VMI, VMI640 };
static int kind = -1;
static unsigned seg_here = 0xC600, cur;
static unsigned char mem[0x400];        /* the PGC communication area */
static unsigned W = 640, H = 480;
static unsigned char *fb;               /* the screen, one byte a pixel */
static unsigned char lut[256][3], saved[256][3];
static int hexmode, display = 1, drawn, snapped, slow = 1, color = 255;
static int warm_ok = 1, nowrite;
static unsigned flaky, accesses;
static unsigned long die, taken;
static int nodisp;              /* SIMNODISP=1: DISPLA 1 is ignored */
static unsigned char cmd[8192];         /* the PGC command being received */
static unsigned clen;
static long polls_no_pause, max_polls_no_pause, ticks_calls;
static const char *out;
static int problems;

static void problem(const char *m) { fprintf(stderr, "SIM PROBLEM: %s\n", m); ++problems; }

static void init(void)
{
    const char *s;
    if (kind >= 0) return;
    s = getenv("SIM");
    kind = !s ? IBM : !strcmp(s, "matrox") ? MATROX : !strcmp(s, "pg1280") ? PG1280 :
           !strcmp(s, "ls") ? LS : !strcmp(s, "ls4") ? LS4 : !strcmp(s, "none") ? NONE :
           !strcmp(s, "vmi") ? VMI : !strcmp(s, "vmi640") ? VMI640 : IBM;
    if ((s = getenv("SIMSEG"))) seg_here = strtoul(s, 0, 16);
    if ((s = getenv("SIMSLOW"))) slow = atoi(s);
    if ((s = getenv("SIMWARM"))) warm_ok = atoi(s);
    if ((s = getenv("SIMNOWRITE"))) nowrite = atoi(s);
    if ((s = getenv("SIMFLAKY"))) flaky = atoi(s);
    if ((s = getenv("SIMDIE"))) die = atol(s);
    if ((s = getenv("SIMNODISP"))) nodisp = atoi(s);
    out = getenv("SIMOUT");
    if (kind == PG1280 || kind == LS || kind == LS4) { W = 1280; H = 1024; }
    if (kind == VMI) { W = 1024; H = 800; }
    fb = calloc(W, H);
    memset(mem, 0, sizeof mem);
    if (kind == IBM) { mem[0x3F8] = 3; mem[0x3F9] = 1; mem[0x30C] = mem[0x30D] = 1; }
    if (kind == MATROX) mem[0x3F8] = 2;
    if (kind == PG1280) mem[0x3F8] = 0;
    if (kind == VMI) { mem[0x3F8] = 3; mem[0x3FA] = 2; }
    if (kind == VMI640) { mem[0x3F8] = 0; mem[0x3FA] = 6; }
    /* ring pointers left by an earlier program */
    mem[0x300] = 0x37; mem[0x301] = 0x37; mem[0x302] = 5; mem[0x303] = 2;
    mem[0x304] = 9; mem[0x305] = 7;
    if ((s = getenv("SIMSTUCK")) && atoi(s)) {
        /* hex mode, inside IMAGEW line 0 x 0-639, waiting for pixels */
        static const unsigned char part[] = { 0xD9, 0, 0, 0, 0, 0x7F, 0x02, 0x83, 1, 2 };
        memcpy(cmd, part, sizeof part);
        clen = sizeof part;
        hexmode = 1;
    }
}

static void snapshot(void)
{
    FILE *f;
    unsigned i;
    if (snapped || !out) return;
    snapped = 1;
    f = fopen(out, "wb");
    fprintf(f, "P6\n%u %u\n255\n", W, H);
    for (i = 0; i < W * H; ++i) fwrite(lut[fb[i]], 1, 3, f);
    fclose(f);
}

static void put_lut(unsigned i, unsigned r, unsigned g, unsigned b, int four)
{
    if (four) { r = (r & 15) * 17; g = (g & 15) * 17; b = (b & 15) * 17; }
    lut[i][0] = r; lut[i][1] = g; lut[i][2] = b;
}

/* ---------------- PGC: hex-mode commands from the command ring -------- */

static void reply(unsigned b)
{
    unsigned w = mem[0x302];
    if (((w + 1) & 255) == mem[0x303]) { problem("reply ring overflow"); return; }
    mem[0x100 + w] = b;
    mem[0x302] = (w + 1) & 255;
}

static void error_code(unsigned c)
{
    unsigned w = mem[0x304];
    if (!mem[0x308]) return;
    mem[0x200 + w] = c;
    mem[0x304] = (w + 1) & 255;
}

static unsigned i16(unsigned o) { return cmd[o] | cmd[o + 1] << 8; }

/* Execute the command in cmd[0..clen) if it is complete: 1 when done. */
static int pgc_exec(void)
{
    unsigned op = cmd[0], i, x1, x2, line, n, x, p;
    int matrox = kind == MATROX || kind == PG1280;
    int vmi = kind == VMI || kind == VMI640;
    if (!hexmode) {             /* ASCII mode: only CX and CA are accepted */
        if (clen < 3) return 0;
        if (cmd[0] == 'C' && cmd[1] == 'X' && cmd[2] == ' ') hexmode = 1;
        else if (cmd[0] == 'C' && cmd[1] == 'A' && cmd[2] == ' ') ;
        else { clen--; memmove(cmd, cmd + 1, clen); return 0; }
        return 1;
    }
    switch (op) {
    case 'C':
        if (clen < 3) return 0;
        if (cmd[1] == 'X' && cmd[2] == ' ') return 1;
        if (cmd[1] == 'A' && cmd[2] == ' ') { hexmode = 0; return 1; }
        problem("bad C command"); return 1;
    case 0x04: color = 255; return 1;                   /* RESETF */
    case 0x06:                                          /* COLOR */
        if (clen < 2) return 0;
        color = cmd[1]; return 1;
    case 0x51:                                          /* FLAGRD */
        if (clen < 2) return 0;
        switch (cmd[1]) {
        case 4: reply(color); break;
        case 5: reply(display); break;
        case 21:
            if (vmi) { problem("FLAGRD 21 sent to a VMI board"); error_code(1); break; }
            reply(0); reply(0); reply((W - 1) & 255); reply((W - 1) >> 8);
            reply(0); reply(0); reply((H - 1) & 255); reply((H - 1) >> 8); break;
        case 30: if (matrox) reply(0); else error_code(1); break;
        default: problem("unknown FLAGRD");
        }
        return 1;
    case 0xED: memcpy(saved, lut, sizeof lut); return 1;   /* LUTSAV */
    case 0xEC:                                          /* LUTINT */
        if (clen < 2) return 0;
        if (cmd[1] == 255) { if (drawn) snapshot(); memcpy(lut, saved, sizeof lut); }
        return 1;
    case 0xEE:                                          /* LUT */
        if (clen < 5) return 0;
        if (cmd[2] > 15 || cmd[3] > 15 || cmd[4] > 15) problem("LUT value > 15");
        if (vmi) problem("LUT (4 bits) sent to a VMI board instead of LUTX");
        put_lut(cmd[1], cmd[2], cmd[3], cmd[4], 1); return 1;
    case 0xE6:                                          /* LUTX */
        if (clen < 5) return 0;
        if (!matrox && !vmi) problem("LUTX sent to IBM PGC");
        put_lut(cmd[1], cmd[2], cmd[3], cmd[4], 0); return 1;
    case 0x0F:                                          /* CLEARS */
        if (clen < 2) return 0;
        memset(fb, cmd[1], W * H); return 1;
    case 0xD0:                                          /* DISPLA */
        if (clen < 2) return 0;
        if (nodisp && cmd[1]) return 1;                 /* (SIMNODISP=1) */
        display = cmd[1];
        if (kind == IBM) mem[0x30C] = mem[0x30D] = display;  /* its flags */
        return 1;
    case 0xD9:                                          /* IMAGEW */
        if (clen < 7) return 0;
        line = i16(1); x1 = i16(3); x2 = i16(5);
        if (line >= H || x1 > x2 || x2 >= W) { problem("IMAGEW out of range"); return 1; }
        n = x2 - x1 + 1;
        for (p = 7, x = 0; x < n;) {                    /* complete yet? */
            if (p >= clen) return 0;
            if (cmd[p] & 0x80) { unsigned k = (cmd[p] & 0x7F) + 1; if (p + 1 + k > clen) return 0; p += 1 + k; x += k; }
            else { unsigned k = cmd[p] + 1; if (p + 2 > clen) return 0; p += 2; x += k; }
        }
        if (x != n) problem("IMAGEW packets overrun the segment");
        if (p != clen) problem("IMAGEW parse mismatch");
        for (p = 7, x = 0; x < n;) {
            unsigned char *row = fb + (H - 1 - line) * W + x1;
            if (cmd[p] & 0x80) { unsigned k = (cmd[p] & 0x7F) + 1; for (i = 0; i < k && x < n; ++i) row[x++] = cmd[p + 1 + i]; p += 1 + k; }
            else { unsigned k = cmd[p] + 1; for (i = 0; i < k && x < n; ++i) row[x++] = cmd[p + 1]; p += 2; }
        }
        drawn = 1;
        return 1;
    default:
        fprintf(stderr, "op %02X\n", op);
        problem("unknown PGC opcode");
        return 1;
    }
}

static void pgc_pump(unsigned budget)
{
    int i;
    if (mem[0x307] && warm_ok) {    /* warm restart: reset the rings */
        for (i = 0; i < 6; ++i) mem[0x300 + i] = 0;
        mem[0x307] = 0; clen = 0;
    }
    if (mem[0x306]) {               /* cold restart: start afresh */
        for (i = 0; i < 6; ++i) mem[0x300 + i] = 0;
        mem[0x306] = mem[0x307] = 0;
        clen = 0; hexmode = 0; display = 1; color = 255;
        if (kind == IBM) mem[0x30C] = mem[0x30D] = 1;
        die = 0; nodisp = 0;
    }
    while (budget-- && mem[0x301] != mem[0x300] && !(die && taken >= die)) {
        ++taken;
        if (clen >= sizeof cmd) { problem("command too long"); clen = 0; }
        cmd[clen++] = mem[mem[0x301]];
        mem[0x301] = (mem[0x301] + 1) & 255;
        if (pgc_exec()) clen = 0;
    }
}

/* ---------------- LIB Shell: command words through the FIFO ------------ */
static unsigned short q[4200], rq[4200];
static unsigned qn, rqh, rqn, adrl, adrh, ctrl, scratch1, scratch2;
static unsigned short lslut[256][3];

static void ls_reply(unsigned w) { if (rqn >= 4096) { problem("ls reply overflow"); return; } rq[(rqh + rqn++) % 4200] = w; }

static int ls_exec(void)        /* q[0..qn) holds a command; 1 if executed */
{
    unsigned op = q[0], i, n, x, y, w, h, k;
#define NEED(c) if (qn < (c)) return 0
    switch (op) {
    case 0x012F:                                        /* LSINQSYS */
        ls_reply(W); ls_reply(H); ls_reply(256); ls_reply(kind == LS4 ? 0x0104 : 0x0108);
        ls_reply(2048); ls_reply(1024); ls_reply(2048); ls_reply(0x0108); ls_reply(0x400); ls_reply(0);
        return 1;
    case 0x0130:                                        /* LSINQ */
        NEED(2);
        if (q[1] == 78) { ls_reply(1); ls_reply(0); }
        else if (q[1] == 88) { ls_reply(1); ls_reply(0xFF); }
        else ls_reply(0);
        return 1;
    case 0x0034:                                        /* LSLUTRD */
        NEED(4); n = q[3];
        for (i = 0; i < n; ++i) { ls_reply(lslut[q[2] + i][0]); ls_reply(lslut[q[2] + i][1]); ls_reply(lslut[q[2] + i][2]); }
        return 1;
    case 0x0033:                                        /* LSLUTMD */
        NEED(4); n = q[3]; NEED(4 + 3 * n);
        if (drawn) snapshot();
        for (i = 0; i < n; ++i) {
            for (k = 0; k < 3; ++k) {
                if (q[4 + 3 * i + k] > 255) problem("LUT value > 255");
                lslut[q[2] + i][k] = q[4 + 3 * i + k];
            }
            put_lut(q[2] + i, kind == LS4 ? q[4 + 3*i] >> 4 : q[4 + 3*i], kind == LS4 ? q[5 + 3*i] >> 4 : q[5 + 3*i],
                    kind == LS4 ? q[6 + 3*i] >> 4 : q[6 + 3*i], kind == LS4);
        }
        return 1;
    case 0x0032: case 0x0125: case 0x0048: NEED(3); return 1;
    case 0x0129: case 0x0137: case 0x001B: case 0x001C: case 0x0018: case 0x0124: NEED(2); return 1;
    case 0x0023: NEED(2); memset(fb, q[1], W * H); return 1;   /* KRHWCCLR */
    case 0x001F:                                        /* LSWRRST */
        NEED(5); x = q[1]; y = q[2]; w = q[3] - x + 1; h = q[4] - y + 1;
        if (q[3] < x || q[4] < y || q[3] >= W || q[4] >= H) { problem("LSWRRST out of range"); return 1; }
        n = (w * h + 1) / 2; NEED(5 + n);
        for (i = 0; i < w * h; ++i) {
            unsigned word = q[5 + i / 2];
            fb[(y + i / w) * W + x + i % w] = i & 1 ? word >> 8 : word & 255;
        }
        drawn = 1;
        return 1;
    default:
        fprintf(stderr, "ls op %04X\n", op); problem("unknown LIB Shell opcode"); return 1;
    }
}

static unsigned short fifo[4096];
static unsigned fh, fn;
static void ls_pump(unsigned budget)
{
    while (budget-- && fn) {
        q[qn++] = fifo[fh]; fh = (fh + 1) % 4096; --fn;
        if (ls_exec()) qn = 0;
    }
}

static unsigned gsp_read(void)
{
    unsigned long a = (unsigned long)adrh << 16 | adrl;
    if (a == 0x00180000UL) return fn;           /* command FIFO count */
    if (a == 0x00180010UL) return rqn;          /* reply FIFO count */
    if (a == 0x00180020UL) return 0;            /* status: no error */
    if (a == 0xC0000130UL) return scratch1;
    if (a == 0xC0000140UL) return scratch2;
    return 0;
}

static void gsp_write(unsigned v)
{
    unsigned long a = (unsigned long)adrh << 16 | adrl;
    if (a == 0xC0000130UL) scratch1 = v;
    else if (a == 0xC0000140UL) scratch2 = v;
}

/* ---------------- what pgcimg.c calls ---------------------------------- */
static int here(void) { init(); return kind != NONE && cur == seg_here; }
void sim_setwin(unsigned seg) { init(); cur = seg; }

unsigned sim_rd8(unsigned o)
{
    if (!here()) return 0xFF;
    if (kind == LS || kind == LS4) {
        if (o >= 0x318 && o < 0x3B0) { problem("byte read of LS register"); return 0; }
        return mem[o];
    }
    if (o >= 0x300 && o <= 0x305 && ++polls_no_pause > max_polls_no_pause) max_polls_no_pause = polls_no_pause;
    if (flaky && ++accesses % flaky == 0) return 0xFF;
    return mem[o];
}

void sim_wr8(unsigned o, unsigned v)
{
    if (!here()) return;
    if (v > 255) problem("byte write > 255");
    if (flaky && kind != LS && kind != LS4 && ++accesses % flaky == 0) return;
    if (!nowrite) mem[o] = v;
}

unsigned sim_rd16(unsigned o)
{
    if (!here()) return 0xFFFF;
    if (kind == LS || kind == LS4) {
        switch (o) {
        case 0x318: return adrl;
        case 0x31A: return adrh;
        case 0x31C: if (++polls_no_pause > max_polls_no_pause) max_polls_no_pause = polls_no_pause; return gsp_read();
        case 0x31E: return ctrl;
        case 0x320:
            if (!rqn) { problem("read of empty reply FIFO"); return 0; }
            { unsigned w = rq[rqh]; rqh = (rqh + 1) % 4200; --rqn; return w; }
        }
    }
    return mem[o] | mem[o + 1] << 8;
}

void sim_wr16(unsigned o, unsigned v)
{
    if (!here()) return;
    if (kind == LS || kind == LS4) {
        switch (o) {
        case 0x318: adrl = v; return;
        case 0x31A: adrh = v; return;
        case 0x31C: gsp_write(v); return;
        case 0x31E: ctrl = v; return;
        case 0x320:
            if (fn >= 4096) { problem("command FIFO overflow"); return; }
            fifo[(fh + fn++) % 4096] = v; return;
        }
    }
    mem[o] = v & 255; mem[o + 1] = v >> 8;
}

/* The BIOS tick advances every 50 checks of it. */
unsigned sim_tick(void) { init(); return (unsigned)(++ticks_calls / 50); }

/* Each pause gives the board time to take commands. */
unsigned sim_port61(void)
{
    init();
    polls_no_pause = 0;
    if (kind == LS || kind == LS4) ls_pump(slow);
    else if (kind != NONE) pgc_pump(slow);
    return 0;
}

int kbhit(void) { return 0; }
int getch(void) { return 13; }

static void report(void)
{
    if (kind == IBM || kind == MATROX || kind == PG1280 || kind == VMI || kind == VMI640) {
        if (hexmode) problem("board left in hex mode");
        if (display != 1) problem("display not restored");
    }
    if (out && drawn && !snapped) snapshot();
    fprintf(stderr, "SIM: max polls without pause %ld, problems %d\n", max_polls_no_pause, problems);
}

__attribute__((constructor)) static void reg(void) { atexit(report); }
