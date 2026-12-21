#ifndef M_MANDELBROT_APP_CONFIG_H
#define M_MANDELBROT_APP_CONFIG_H

/* Fixed image dimensions. */
#define XRES 3000
#define YRES 2000
#define PAL_RES 256

/* Defaults, overridable on the command line. */
#define DEFAULT_MAX_ITER 100
#define DEFAULT_MAX_THREADS 4
#define MAX_THREADS_LIMIT YRES

/* Mathematical constant used by the palette generators. */
extern double MY_PI;

/* Runtime settings (overridable on the command line). */
extern int MAX_ITER;
extern int MAX_THREADS;

/* Mouse state filled in by gfxlib_win11.c. */
extern int x_click, y_click, button_click;

/* Interactive command codes. */
extern int ZOOM_IN;  /* left mouse button */
extern int ZOOM_OUT; /* right mouse button */
extern int DOUBLE_ITER;
extern int HALF_ITER;
extern int PLUS100_ITER;
extern int MINUS100_ITER;
extern int RANDOMIZE_PALETTE;
extern int UR_QUADRANT;
extern int UL_QUADRANT;
extern int LL_QUADRANT;
extern int LR_QUADRANT;
extern int CN_QUADRANT;
extern int RE_ITERATE;
extern int PRINT_MANUAL;
extern int SAVE_PARAMS;

/* Colour palette shared by the palette generators and the worker threads. */
extern int RGB[PAL_RES][3];

#endif /* M_MANDELBROT_APP_CONFIG_H */
