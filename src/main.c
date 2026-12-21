#include "gfxlib_win11.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <windows.h>

#include "app_config.h"
#include "console.h"
#include "coordinates.h"
#include "mandelbrot.h"
#include "palette.h"
#include "params_file.h"
#include "timing.h"

static char *
duplicate_string (const char *text)
{
  size_t length = strlen (text) + 1;
  char *copy = malloc (length);

  if (copy != NULL)
    memcpy (copy, text, length);

  return copy;
}

/* Add .txt when the file name has no extension. */
static char *
with_txt_extension (const char *filename)
{
  const char *base = filename;
  const char *p;
  char *result;
  size_t length;
  int has_extension = 0;

  for (p = filename; *p != '\0'; p++)
    {
      if (*p == '/' || *p == '\\')
        base = p + 1;
    }

  for (p = base; *p != '\0'; p++)
    {
      if (*p == '.')
        {
          has_extension = 1;
          break;
        }
    }

  if (has_extension)
    return duplicate_string (filename);

  length = strlen (filename);
  result = malloc (length + sizeof (".txt"));
  if (result == NULL)
    return NULL;

  memcpy (result, filename, length);
  memcpy (result + length, ".txt", sizeof (".txt"));
  return result;
}

static void
print_usage (const char *program)
{
  fprintf (stderr,
           "Usage: %s [--iterations <integer>] [--threads <integer>] "
           "[--paramfile [<filename>]]\n",
           program);
  fprintf (stderr, "  --iterations <n>  starting MAX_ITER (default %d)\n", DEFAULT_MAX_ITER);
  fprintf (stderr, "  --threads <n>     number of worker threads (default %d, max %d)\n",
           DEFAULT_MAX_THREADS, MAX_THREADS_LIMIT);
  fprintf (stderr, "  --paramfile [<f>] load parameters (default %s, .txt is added if needed)\n",
           DEFAULT_PARAMFILE);
}

static int
parse_positive_int (const char *text, int *value)
{
  char *end;
  long parsed;

  errno = 0;
  parsed = strtol (text, &end, 10);
  if (errno != 0 || end == text || *end != '\0' || parsed < 1 || parsed > INT_MAX)
    return 0;

  *value = (int)parsed;
  return 1;
}

static int
parse_arguments (int argc, char *argv[], char **paramfile)
{
  int i;

  *paramfile = NULL;

  for (i = 1; i < argc; i++)
    {
      if (strcmp (argv[i], "--iterations") == 0)
        {
          if (i + 1 >= argc || !parse_positive_int (argv[i + 1], &MAX_ITER))
            {
              fprintf (stderr, "Invalid or missing value for --iterations\n");
              return 0;
            }
          i++;
        }
      else if (strcmp (argv[i], "--threads") == 0)
        {
          if (i + 1 >= argc || !parse_positive_int (argv[i + 1], &MAX_THREADS))
            {
              fprintf (stderr, "Invalid or missing value for --threads\n");
              return 0;
            }
          i++;
        }
      else if (strcmp (argv[i], "--paramfile") == 0
               || strncmp (argv[i], "--paramfile=", 12) == 0)
        {
          const char *name = DEFAULT_PARAMFILE;

          if (argv[i][11] == '=')
            {
              name = argv[i] + 12;
              if (*name == '\0')
                name = DEFAULT_PARAMFILE;
            }
          else if (i + 1 < argc && argv[i + 1][0] != '-')
            {
              name = argv[++i];
            }

          free (*paramfile);
          *paramfile = with_txt_extension (name);
          if (*paramfile == NULL)
            {
              fprintf (stderr, "Out of memory while handling --paramfile\n");
              return 0;
            }
        }
      else if (strcmp (argv[i], "--help") == 0 || strcmp (argv[i], "-h") == 0)
        {
          print_usage (argv[0]);
          exit (EXIT_SUCCESS);
        }
      else
        {
          fprintf (stderr, "Unknown option: %s\n", argv[i]);
          return 0;
        }
    }

  if (MAX_THREADS > MAX_THREADS_LIMIT)
    {
      fprintf (stderr, "--threads must be between 1 and %d\n", MAX_THREADS_LIMIT);
      return 0;
    }

  return 1;
}

int
main (int argc, char *argv[])
{
  char c;
  char *paramfile;
  int parameters_loaded = 0;
  int keep_running = 1;
  int render_needed = 1;
  my_time start_time, end_time;

  if (!parse_arguments (argc, argv, &paramfile))
    {
      print_usage (argv[0]);
      free (paramfile);
      return EXIT_FAILURE;
    }

  /* Set all starting parameters */
  srand ((unsigned int) time (NULL));
  init_coordinates ();
  init_timing ();

  if (paramfile != NULL)
    {
      const char *loaded_file = NULL;

      if (read_parameters (paramfile))
        loaded_file = paramfile;
      else if (strcmp (paramfile, DEFAULT_PARAMFILE) == 0
               && strcmp (DEFAULT_PARAMFILE, PARAMS_FILENAME) != 0
               && read_parameters (PARAMS_FILENAME))
        loaded_file = PARAMS_FILENAME;

      if (loaded_file == NULL)
        {
          fprintf (stderr, "ERROR reading parameters from %s\n", paramfile);
          free (paramfile);
          clear_coordinates ();
          return EXIT_FAILURE;
        }

      printf ("Parameters loaded from %s\n", loaded_file);
      parameters_loaded = 1;
      free (paramfile);
      paramfile = NULL;
    }

  if (init_mandelbrot () != 0)
    {
      fprintf (stderr, "ERROR allocating iteration parameters\n");
      clear_coordinates ();
      return EXIT_FAILURE;
    }

  gfxlib_openwindow (XRES, YRES, "M_Mandelbrot");
  gfxlib_flushwindow ();
  gfxlib_setcolor (255, 255, 255);
  if (!parameters_loaded)
    {
      /* initialize_palette_random_01 (); */
      /* initialize_palette_random_02 (); */
      initialize_palette_random_03 ();
      /* initialize_palette_grey (); */
      /* initialize_palette_01 (); */
      /* initialize_palette_02 (); */
      /* initialize_palette_03 (); */
      /* initialize_palette_04 (); */
    }

  print_manual ();

  while (keep_running)
    {
      if (render_needed)
        {
          render_needed = 0;
          if (!gfxlib_window_open ())
            {
              keep_running = 0;
              break;
            }

          /* Fast coarse preview first. */
          if (render_mandelbrot (1) == 0)
            {
              gfxlib_flushwindow ();

              print_iteration_stats ();
              start_time = get_time ();
              if (render_mandelbrot (0) == 0)
                {
                  end_time = get_time ();
                  print_time_passed (start_time, end_time);
                }
              else
                {
                  if (!gfxlib_window_open ())
                    {
                      keep_running = 0;
                      break;
                    }
                  /* Final pass was interrupted: handle the event and
                     restart rendering if the program keeps running. */
                  render_needed = 1;
                }
            }
          else
            {
              if (!gfxlib_window_open ())
                {
                  keep_running = 0;
                  break;
                }
              /* Preview was interrupted: handle the event and restart. */
              render_needed = 1;
            }
        }

      if (!keep_running)
        break;

      if (render_needed)
        {
          /* Rendering was interrupted by an event that is still pending. */
          if (gfxlib_checkevent_waiting () == 0)
            continue;
          c = gfxlib_waitforevent ();
        }
      else
        {
          if (!gfxlib_window_open ())
            {
              keep_running = 0;
              break;
            }
          c = gfxlib_waitforevent ();
          if (!gfxlib_window_open ())
            {
              keep_running = 0;
              break;
            }
        }

      printf ("EVENT = %d\n", c);
      if (c == 'q')
        {
          keep_running = 0;
          break;
        }
      if (c == ZOOM_IN)
        {
          printf ("Zooming in by factor 2.0 on XY = %d, %d\n", x_click, y_click);
          zoom_at_click (1);
          render_needed = 1; /* start new loop */
        }
      if (c == ZOOM_OUT)
        {
          printf ("Zooming out by factor 2.0 on XY = %d, %d\n", x_click, y_click);
          zoom_at_click (0);
          render_needed = 1; /* start new loop */
        }
      if (c == DOUBLE_ITER)
        {
          MAX_ITER = MAX_ITER * 2;
          printf ("Doubling MAX_ITER to %d\n", MAX_ITER);
          render_needed = 1; /* start new loop */
        }
      if (c == HALF_ITER)
        {
          MAX_ITER = MAX_ITER / 2;
          printf ("Halving MAX_ITER to %d\n", MAX_ITER);
          render_needed = 1; /* start new loop */
        }
      if (c == PLUS100_ITER)
        {
          MAX_ITER = MAX_ITER + 100;
          printf ("Adding 100 to MAX_ITER: %d\n", MAX_ITER);
          render_needed = 1; /* start new loop */
        }
      if (c == MINUS100_ITER)
        {
          MAX_ITER = MAX_ITER - 100;
          if (MAX_ITER < 100)
            MAX_ITER = 100;
          printf ("Subtracting 100 from MAX_ITER: %d\n", MAX_ITER);
          render_needed = 1; /* start new loop */
        }
      if (c == RANDOMIZE_PALETTE)
        {
          printf ("Randomizing color palette and redrawing the image\n");
          initialize_palette_random_03 ();
          if (redraw_mandelbrot () != 0)
            render_needed = 1; /* image incomplete; render it again */
          fflush (stdout);
        }
      if (c == UR_QUADRANT)
        {
          printf ("Upper-Right Quadrant\n");
          zoom_quadrant (1, 1);
          render_needed = 1; /* start new loop */
        }
      if (c == UL_QUADRANT)
        {
          printf ("Upper-Left Quadrant\n");
          zoom_quadrant (-1, 1);
          render_needed = 1; /* start new loop */
        }
      if (c == LL_QUADRANT)
        {
          printf ("Lower-Left Quadrant\n");
          zoom_quadrant (-1, -1);
          render_needed = 1; /* start new loop */
        }
      if (c == LR_QUADRANT)
        {
          printf ("Lower-Right Quadrant\n");
          zoom_quadrant (1, -1);
          render_needed = 1; /* start new loop */
        }
      if (c == CN_QUADRANT)
        {
          printf ("Centre Quadrant\n");
          zoom_quadrant (0, 0);
          render_needed = 1; /* start new loop */
        }
      if (c == RE_ITERATE)
        {
          printf ("Re-iterate current image\n");
          gfxlib_setclearwindow_color (0, 0, 0);
          gfxlib_clearwindow ();
          render_needed = 1; /* start new loop */
        }
      if (c == PRINT_MANUAL)
        {
          print_manual ();
        }
      if (c == SAVE_PARAMS)
        {
          if (save_parameters (PARAMS_FILENAME))
            printf ("Parameters saved to %s\n", PARAMS_FILENAME);
          else
            printf ("ERROR saving parameters to %s\n", PARAMS_FILENAME);
          fflush (stdout);
        }
    }

  gfxlib_closewindow ();
  cleanup_mandelbrot ();
  clear_coordinates ();
  return EXIT_SUCCESS;
}
