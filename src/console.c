#include "console.h"

#include "app_config.h"
#include "coordinates.h"
#include "params_file.h"

#include <stdio.h>

/* Print iteration stats */
void
print_iteration_stats (void)
{
  int digits = (int)(current_precision * 0.3010299956639812) + 2;

  if (digits > 80)
    digits = 80; /* keep the console output readable at extreme precision */

  printf ("\nITERATION STATS\n");
  printf ("---------------\n");
  mpfr_printf ("Xmin = %.*Rg, Xmax = %.*Rg\n", digits, Xmin, digits, Xmax);
  mpfr_printf ("Ymin = %.*Rg, Ymax = %.*Rg\n", digits, Ymin, digits, Ymax);
  mpfr_printf ("Xrange = %.*Rg, Yrange = %.*Rg\n", digits, Xrange, digits, Yrange);
  printf ("precision = %lu bits\n", (unsigned long)current_precision);
  printf ("MAX_ITER = %d\n", MAX_ITER);
  printf ("NUMBER OF THREADS = %d\n\n", MAX_THREADS);
  fflush (stdout);
}

/* Print basic instructions */
void
print_manual (void)
{
  printf ("\nM_Mandelbrot v1.0\n\nUsage:\n");
  printf ("press 'm' to print these instructions\n");
  printf ("Click the LHM button anywhere in the screen to zoom in by a factor "
          "of 2 with the clicked location as centre\n");
  printf ("Click the RHM button anywhere in the screen to zoom out by a factor "
          "of 2 with the clicked location as centre\n");
  printf ("press 'q' to quit the program and close the window\n");
  printf ("press 'd' to double the maximum number of iterations and restart "
          "the iteration\n");
  printf ("press 'h' to half the maximum number of iterations and restart the "
          "iteration\n");
  printf ("press '+' to add 100 to the maximum number of iterations and restart "
          "the iteration\n");
  printf ("press '-' to subtract 100 from the maximum number of iterations "
          "(minimum 100) and restart the iteration\n");
  printf ("press 'r' to randomize the color palette and redraw the current "
          "image without recalculating it\n");
  printf ("press '1' to zoom in on the upper-right quadrant of the screen\n");
  printf ("press '2' to zoom in on the upper-left quadrant of the screen\n");
  printf ("press '3' to zoom in on the lower-left quadrant of the screen\n");
  printf ("press '4' to zoom in on the lower-right quadrant of the screen\n");
  printf ("press 'c' to zoom in on the center quadrant of the screen\n");
  printf ("press 'i' to rerun the iteration with its current parameters\n");
  printf ("press 's' to save the current parameters and palette to %s\n",
          PARAMS_FILENAME);
  printf ("The MPFR precision is raised automatically as you zoom in; deeper "
          "zooms are slower\n");
  printf ("\nYou can click or press any time. You do not have to wait for the "
          "current iteration to finish\n");
  printf ("The program will print the complex plane parameters and other stats "
          "at the start of each iteration.\nIt will print the time spent after "
          "completting the iteration.\n\n");
}
