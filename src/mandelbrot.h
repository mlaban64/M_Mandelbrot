#ifndef M_MANDELBROT_MANDELBROT_H
#define M_MANDELBROT_MANDELBROT_H

#include <windows.h>

#include "app_config.h"

/* Render a complete frame into the internal frame buffer and copy it to
   the graphics back buffer as work progresses.  Returns 0 when the pass
   completed, or non-zero when it was cancelled by a window/input event. */
int render_mandelbrot (int preview);

int init_mandelbrot (void);
void cleanup_mandelbrot (void);

#endif /* M_MANDELBROT_MANDELBROT_H */
