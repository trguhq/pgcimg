# Makefile for PGCIMG.EXE, a 16-bit MS-DOS program (compact memory model).
#
#   OpenWatcom:            wmake
#   Borland C++:           make            (Turbo C: make -DTCC)
#   Microsoft C 6 and up:  nmake
#
# Each compiles and links pgcimg.c in one step; it includes vert68k.h, the
# program PGCIMG loads into Verticom boards (made from m68k/vert.s by
# m68k/build.sh).  For other makes, or for Microsoft C 5.1, type the
# compiler line by hand (see README.md).

!ifdef __MAKEOPTS__
# OpenWatcom WMAKE.  -0: 8086 code, -mc: compact model, -os: small code,
# -s: no stack checks.
CC = wcl
CFLAGS = -q -bt=dos -l=dos -0 -mc -os -s
!else
!ifdef __MAKE__
# Borland MAKE.  -mc: compact model, -O -Z: optimize, -d: merge strings.
!ifdef TCC
CC = tcc
!else
CC = bcc
!endif
CFLAGS = -mc -O -Z -d
!else
# Microsoft NMAKE.  /AC: compact model, /Os: small code, /Gs: no stack
# checks.
CC = cl
CFLAGS = /AC /Os /Gs
!endif
!endif

pgcimg.exe: pgcimg.c vert68k.h
	$(CC) $(CFLAGS) pgcimg.c

clean:
	-del pgcimg.obj
	-del pgcimg.exe
