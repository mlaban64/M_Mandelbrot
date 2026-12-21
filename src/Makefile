# Windows build for M_Mandelbrot (MinGW-w64 / MSYS2).
#
# See backup/linux_threaded/ for the original X11/pthread sources.

CC      = gcc

# MPFR and GMP (static) from MSYS2.  Override on the command line if they live
# somewhere else:  make MPFR_PREFIX=C:/path/to/mingw64
MPFR_PREFIX ?= D:/Apps/msys64/mingw64

CFLAGS  = -O3 -Wall -I$(MPFR_PREFIX)/include
LIBS    = -lgdi32 -luser32 -lkernel32 -lm \
          $(MPFR_PREFIX)/lib/libmpfr.a $(MPFR_PREFIX)/lib/libgmp.a

DEPS    = gfxlib_win11.h app_config.h coordinates.h palette.h timing.h \
          console.h mandelbrot.h params_file.h
OBJ     = main.o gfxlib_win11.o app_config.o coordinates.o palette.o \
          timing.o console.o mandelbrot.o params_file.o

# This Makefile lives in src/, so the project's bin folder is one level up.
BIN_DIR = ../bin
TARGET  = $(BIN_DIR)/M_Mandelbrot.exe

all: $(TARGET)

$(BIN_DIR):
	mkdir -p $(BIN_DIR)

%.o: %.c $(DEPS)
	$(CC) -c -o $@ $< $(CFLAGS)

$(TARGET): $(OBJ) | $(BIN_DIR)
	$(CC) -o $@ $^ $(CFLAGS) $(LIBS)

clean:
	rm -f $(OBJ) $(TARGET)

.PHONY: all clean
