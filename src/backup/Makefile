CC=gcc
CFLAGS=

LIBS=-lm -lX11 -lpthread

DEPS = gfxlib.h

OBJ = main.o gfxlib.o


%.o: %.c $(DEPS)
	$(CC) -c -o $@ $< $(CFLAGS)

M_Mandelbrot_Simple: $(OBJ)
	$(CC) -o $@ $^ $(CFLAGS) $(LIBS)

