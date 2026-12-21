#include "app_config.h"

double MY_PI = 3.141592653589793238462643383279502884197;
int MAX_ITER = DEFAULT_MAX_ITER;
int MAX_THREADS = DEFAULT_MAX_THREADS;

/* Mouse state used by gfxlib_win11.c (the Ada M_GraphiX package exports
   these variables instead). */
int x_click, y_click, button_click;

/* Interactive command codes. */
int ZOOM_IN = 1;  /* LHM button */
int ZOOM_OUT = 3; /* RHM button */
int DOUBLE_ITER = 'd';
int HALF_ITER = 'h';
int PLUS100_ITER = '+';
int MINUS100_ITER = '-';
int RANDOMIZE_PALETTE = 'r';
int UR_QUADRANT = '1';
int UL_QUADRANT = '2';
int LL_QUADRANT = '3';
int LR_QUADRANT = '4';
int CN_QUADRANT = 'c';
int RE_ITERATE = 'i';
int PRINT_MANUAL = 'm';
int SAVE_PARAMS = 's';
