#ifndef M_MANDELBROT_COORDINATES_H
#define M_MANDELBROT_COORDINATES_H

#include <mpfr.h>

/*  All view coordinates and pixel steps are MPFR values, so the zoom depth is
    no longer limited by the 53-bit double mantissa.  The working precision is
    raised automatically when the pixel step shrinks.  GUARD_BITS is the number
    of extra bits kept below the pixel spacing to absorb rounding errors. */
#define MIN_PRECISION 128
#define GUARD_BITS 64

extern mpfr_prec_t current_precision;
extern mpfr_t Xmin, Xmax, Ymin, Ymax, Xrange, Yrange, xstep, ystep;

void init_coordinates (void);
void clear_coordinates (void);
void update_precision (void);
void zoom_at_click (int zoom_in);
void zoom_quadrant (int xside, int yside);

#endif /* M_MANDELBROT_COORDINATES_H */
