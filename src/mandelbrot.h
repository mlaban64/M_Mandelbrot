#ifndef M_MANDELBROT_MANDELBROT_H
#define M_MANDELBROT_MANDELBROT_H

#include <windows.h>

#include "app_config.h"

/* Render a complete frame into the internal frame buffer and copy it to
   the graphics back buffer as work progresses.  Returns 0 when the pass
   completed, or non-zero when it was cancelled by a window/input event. */
int render_mandelbrot (int preview);

/* Recolour the last completed frame using the current palette and display it
   without recomputing the Mandelbrot iterations.  Returns 0 on success and
   non-zero if no complete frame is available. */
int redraw_mandelbrot (void);

int init_mandelbrot (void);
void cleanup_mandelbrot (void);

#endif /* M_MANDELBROT_MANDELBROT_H */
