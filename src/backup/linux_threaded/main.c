#include "gfxlib.h"
#include <X11/Xlib.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>

/* Some global variables to hold the X11 objects */
extern Display *gfxlib_display;
extern Window gfxlib_window;
extern GC gfxlib_gc;
extern Colormap gfxlib_colormap;
extern int x_click, y_click, button_click;

// time keeping vars & functions
struct timeval start_time, end_time;
void print_time_passed ();

// dispay vars & functions
#define PAL_RES 256
double MY_PI = 3.141592653589793238462643383279502884197;
int XRES = 3000;
int YRES = 2000;
int ZOOM_IN = 1;  // LHM button
int ZOOM_OUT = 3; // RHM button
int DOUBLE_ITER = 'd';
int HALF_ITER = 'h';
int UR_QUADRANT = '1';
int UL_QUADRANT = '2';
int LL_QUADRANT = '3';
int LR_QUADRANT = '4';
int CN_QUADRANT = 'c';
int RE_ITERATE = 'i';
int PRINT_MANUAL = 'm';
int RGB[PAL_RES][3]; // color palette

void print_manual ();

void initialize_palette_random ();
void initialize_palette_grey ();
void initialize_palette_01 ();
void initialize_palette_02 ();
void initialize_palette_03 ();
void initialize_palette_04 ();

// mandelbrot vars & functions
int MAX_ITER = 100;
typedef double MY_FLOAT;
MY_FLOAT Xmin, Xmax, Ymin, Ymax, Xrange, Yrange, xstep, ystep;

// Thread vars & functions
#define MAX_THREADS 4
typedef struct m_params
{
  MY_FLOAT cy;
  int Py;
} m_params;

pthread_t my_threads[MAX_THREADS];
m_params iter_params[MAX_THREADS];

void print_iteration_stats ();
void *mandelbrot_line (void *argp);

int
main (void)
{
  char c;
  int ev, keep_running = 1, reiterate = 1;
  int ix, iy, iter, color;
  int i, threads, iret;
  MY_FLOAT cy;

  // Set all starting parameters
  Xmin = -2.5;
  Xmax = 1.25;
  Ymin = -1.25;
  Ymax = 1.25;
  Xrange = Xmax - Xmin;
  Yrange = Ymax - Ymin;

  xstep = Xrange / XRES;
  ystep = Yrange / YRES;

  gfxlib_openwindow (XRES, YRES, "M_Mandelbrot");
  gfxlib_flushwindow ();
  gfxlib_setcolor (255, 255, 255);
  initialize_palette_04 ();

  print_manual ();

  while (keep_running)
    {

      if (reiterate)
        {
          print_iteration_stats ();
          // Get start time record
          gettimeofday (&start_time, NULL);
          for (iy = 0; iy < YRES; iy++)
            {
              // Start all threads
              for (i = 0; i < MAX_THREADS; i++)
                {
                  iter_params[i].cy = Ymax - (iy + i) * ystep - ystep / 2.0;
                  ;
                  iter_params[i].Py = iy;
                  iret = pthread_create (&my_threads[i], NULL, mandelbrot_line,
                                         &iter_params[i]);
                  if (iret > 0)
                    printf ("ERROR creating thread %d\n", i);
                  else
                    printf ("Thread %d started\n", i);
                }
              // Wait for all threads to finish
              for (i = 0; i < MAX_THREADS; i++)
                pthread_join (my_threads[i], NULL);

              if (gfxlib_checkevent_waiting ())
                break;
            }
          // Get end time record and print duration
          gettimeofday (&end_time, NULL);
          print_time_passed (start_time, end_time);

          reiterate = 0; // loop done, now wait...
        }

      ev = (int)gfxlib_checkevent_waiting ();
      if (ev > 0)
        {
          c = gfxlib_waitforevent ();
          printf ("EVENT = %d\n", c);
          if (c == 'q')
            {
              keep_running = 0;
              break;
            }
          if (c == ZOOM_IN)
            {

              printf ("Zooming in by factor 2.0 on XY = %d, %d\n", x_click,
                      y_click);
              Xrange = Xrange / 2.0;
              Yrange = Yrange / 2.0;
              Xmin = Xmin + x_click * xstep - Xrange / 2.0;
              Xmax = Xmin + Xrange;
              Ymin = Ymin + (YRES - y_click) * ystep - Yrange / 2.0;
              Ymax = Ymin + Yrange;
              xstep = Xrange / XRES;
              ystep = Yrange / YRES;
              reiterate = 1; // start new loop
            }
          if (c == ZOOM_OUT)
            {
              printf ("Zooming in by factor 2.0 on XY = %d, %d\n", x_click,
                      y_click);
              Xrange = Xrange * 2.0;
              Yrange = Yrange * 2.0;
              Xmin = Xmin + x_click * xstep - Xrange / 2.0;
              Xmax = Xmin + Xrange;
              Ymin = Ymin + (YRES - y_click) * ystep - Yrange / 2.0;
              Ymax = Ymin + Yrange;
              xstep = Xrange / XRES;
              ystep = Yrange / YRES;
              reiterate = 1; // start new loop
            }
          if (c == DOUBLE_ITER)
            {

              MAX_ITER = MAX_ITER * 2;
              printf ("Doubling MAX_ITER to %d\n", MAX_ITER);
              reiterate = 1; // start new loop
            }
          if (c == HALF_ITER)
            {

              MAX_ITER = MAX_ITER / 2;
              printf ("Halving MAX_ITER to %d\n", MAX_ITER);
              reiterate = 1; // start new loop
            }
          if (c == UR_QUADRANT)
            {
              printf ("Upper-Right Quadrant\n");
              Xrange = Xrange / 2.0;
              Yrange = Yrange / 2.0;
              Xmin = Xmin + Xrange;
              Ymin = Ymin + Yrange;
              xstep = Xrange / XRES;
              ystep = Yrange / YRES;
              reiterate = 1; // start new loop
            }
          if (c == UL_QUADRANT)
            {
              printf ("Upper-Left Quadrant\n");
              Xrange = Xrange / 2.0;
              Yrange = Yrange / 2.0;
              Xmax = Xmin + Xrange;
              Ymin = Ymin + Yrange;
              xstep = Xrange / XRES;
              ystep = Yrange / YRES;
              reiterate = 1; // start new loop
            }
          if (c == LL_QUADRANT)
            {
              printf ("Lower-Left Quadrant\n");
              Xrange = Xrange / 2.0;
              Yrange = Yrange / 2.0;
              Xmax = Xmin + Xrange;
              Ymax = Ymin + Yrange;
              xstep = Xrange / XRES;
              ystep = Yrange / YRES;
              reiterate = 1; // start new loop
            }
          if (c == LR_QUADRANT)
            {
              printf ("Lower-Right Quadrant\n");
              Xrange = Xrange / 2.0;
              Yrange = Yrange / 2.0;
              Xmin = Xmin + Xrange;
              Ymax = Ymin + Yrange;
              xstep = Xrange / XRES;
              ystep = Yrange / YRES;
              reiterate = 1; // start new loop
            }
          if (c == CN_QUADRANT)
            {
              printf ("Centre Quadrant\n");
              Xrange = Xrange / 2.0;
              Yrange = Yrange / 2.0;
              Xmin = Xmin + Xrange / 2.0;
              Xmax = Xmin + Xrange;
              Ymin = Ymin + Yrange / 2.0;
              Ymax = Ymin + Yrange;
              xstep = Xrange / XRES;
              ystep = Yrange / YRES;
              reiterate = 1; // start new loop
            }
          if (c == RE_ITERATE)
            {
              printf ("Re-iterate current image\n");
              gfxlib_setclearwindow_color (0, 0, 0);
              gfxlib_clearwindow ();
              reiterate = 1; // start new loop
            }
          if (c == PRINT_MANUAL)
            {
              print_manual ();
            }
        }
    }

  gfxlib_closewindow ();
  return 0;
}

// The main iteration function
void *
mandelbrot_line (void *argv)
{
  MY_FLOAT ozx, zx, zy, zxsq, zysq, cx, cy;
  register int iter, col, ix, iy;
  m_params *iter_params;

  iter_params = (m_params *)argv;

  cy = iter_params->cy;
  iy = iter_params->Py;

  for (ix = 0; ix < XRES; ix++)
    {
      cx = Xmin + ix * xstep + xstep / 2.0;

      zx = cx;
      zy = cy;
      zxsq = zx * zx;
      zysq = zy * zy;
      iter = 0;

      while (zxsq + zysq < 4)
        {
          ozx = zxsq - zysq + cx;
          zy = 2.0 * zx * zy + cy;
          zx = ozx;
          iter = iter + 1;
          if (iter == MAX_ITER)
            break;

          // Calculate the squares for length and next iteration
          zxsq = zx * zx;
          zysq = zy * zy;
        }

      // Color the pixel as per palette, else black when MAX_ITER was reached
      if (iter == MAX_ITER)
        {
          gfxlib_setcolor (0, 0, 0);
          gfxlib_setpixel (ix, iy);
        }
      else
        {
          col = iter % PAL_RES;
          gfxlib_setcolor (RGB[col][0], RGB[col][1], RGB[col][2]);
          gfxlib_setpixel (ix, iy);
        }
    }
  return ((void *)NULL);
}

// print elapsed time between two time stamp records
void
print_time_passed (struct timeval st, struct timeval et)
{
  unsigned long passed_time, secs, msecs;

  passed_time = (unsigned long)((et.tv_sec - st.tv_sec) * 1000000 + et.tv_usec
                                - st.tv_usec);
  secs = passed_time / 1000000;
  msecs = passed_time - (secs * 1000000);
  printf ("Time passed: %lu.%lu seconds\n", secs, msecs);

  return;
}

// Initialize color palette as randomm colors
void
initialize_palette_random ()
{
  int i;

  for (i = 0; i < PAL_RES; i++)
    {
      RGB[i][0] = rand () % PAL_RES;
      RGB[i][1] = rand () % PAL_RES;
      RGB[i][2] = rand () % PAL_RES;
    }
}

// Initialize color palette as grey values
void
initialize_palette_grey ()
{
  int i;

  for (i = 0; i < PAL_RES; i++)
    {
      RGB[i][0] = RGB[i][1] = RGB[i][2] = (int)(256.0 * ((float)i / PAL_RES));
    }
}

// Initialize color palette as flowing values
void
initialize_palette_01 ()
{
  int i;

  for (i = 0; i < PAL_RES; i++)
    {
      RGB[i][0] = (PAL_RES - i) % 256;
      RGB[i][1] = 63 + (4 * i % 192);
      RGB[i][2] = (i * 3 + (PAL_RES / 8)) % 256;
    }
}

// Initialize color palette as flowing values
void
initialize_palette_02 ()
{
  int i;

  for (i = 0; i < PAL_RES; i++)
    {
      RGB[i][0] = abs (PAL_RES - 2 * i) % 256;
      RGB[i][1] = (i * 3 + 15) % 256;
      RGB[i][2] = 63 + (4 * i % 192);
    }
}

// Initialize color palette as flowing values
void
initialize_palette_03 ()
{
  int i;

  for (i = 0; i < PAL_RES; i++)
    {
      RGB[i][0]
        = abs ((int)(sin (i * 2.0 * MY_PI / PAL_RES) * 255.0 + 0.5)) % 256;
      RGB[i][1]
        = abs ((int)(cos (i * 2.0 * MY_PI / PAL_RES) * 255.0 + 0.5)) % 256;
      RGB[i][2]
        = abs ((int)(cos (i * 1.0 * MY_PI / PAL_RES) * 255.0 + 0.5)) % 256;
    }
}

// Initialize color palette as flowing values
void
initialize_palette_04 ()
{
  int i;

  for (i = 0; i < PAL_RES; i++)
    {
      RGB[i][0]
        = (int)(256 * (0.5 + 0.5 * sin (i * 4.0 * MY_PI / PAL_RES))) % 256;
      RGB[i][1]
        = (int)(256 * (0.5 + 0.5 * sin (i * 2.0 * MY_PI / PAL_RES))) % 256;
      RGB[i][2]
        = (int)(256 * (0.5 + 0.5 * sin (i * 3.0 * MY_PI / PAL_RES))) % 256;
    }
}
// Print iteration stats
void
print_iteration_stats ()
{
  printf ("\nITERATION STATS\n");
  printf ("---------------\n");
  printf ("Xmin = %2.80g, Xmax = %2.80g\n", Xmin, Xmax);
  printf ("Ymin = %2.80g, Ymax = %2.80g\n", Ymin, Ymax);
  printf ("Xrange = %2.80g, Yrange = %2.80g\n", Xrange, Yrange);
  printf ("MAX_ITER = %u\n\n", MAX_ITER);
}

// Print basic instructions
void
print_manual ()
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
  printf ("press '1' to zoom in on the upper-right quadrant of the screen\n");
  printf ("press '2' to zoom in on the upper-left quadrant of the screen\n");
  printf ("press '3' to zoom in on the lower-left quadrant of the screen\n");
  printf ("press '4' to zoom in on the lower-right quadrant of the screen\n");
  printf ("press 'c' to zoom in on the center quadrant of the screen\n");
  printf ("press 'i' to rerun the iteration with its current parameters\n");
  printf ("\nYou can click or press any time. You do not have to wait for the "
          "current iteration to finish\n");
  printf ("The program will print the complex plane parameters and other stats "
          "at the start of each iteration.\nIt will print the time spent after "
          "completting the iteration.\n\n");
}
