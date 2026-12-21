#include "params_file.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_config.h"
#include "coordinates.h"

/*  Number of significant decimal digits needed to round-trip a value at the
    current MPFR precision. */
static int
decimal_digits (void)
{
  return (int)(current_precision * 0.3010299956639812) + 2;
}

/* Write "name value" with enough digits to read the value back exactly. */
static int
write_mpfr_value (FILE *f, const char *name, mpfr_t value, int digits)
{
  size_t size = (size_t)digits + 64;
  char *text = malloc (size);
  int written;
  int ok;

  if (text == NULL)
    return 0;

  written = mpfr_snprintf (text, size, "%.*Rg", digits, value);
  if (written < 0 || (size_t)written >= size)
    {
      free (text);
      return 0;
    }

  ok = fprintf (f, "%s %s\n", name, text) >= 0;
  free (text);
  return ok;
}

int
save_parameters (const char *filename)
{
  FILE *f;
  int digits;
  int i;
  int ok = 1;

  f = fopen (filename, "w");
  if (f == NULL)
    return 0;

  digits = decimal_digits ();

  if (fprintf (f, "# M_Mandelbrot parameters\n") < 0)
    ok = 0;
  if (fprintf (f, "version 1\n") < 0)
    ok = 0;
  if (fprintf (f, "xres %d\n", XRES) < 0)
    ok = 0;
  if (fprintf (f, "yres %d\n", YRES) < 0)
    ok = 0;

  if (!write_mpfr_value (f, "Xmin", Xmin, digits))
    ok = 0;
  if (!write_mpfr_value (f, "Xmax", Xmax, digits))
    ok = 0;
  if (!write_mpfr_value (f, "Ymin", Ymin, digits))
    ok = 0;
  if (!write_mpfr_value (f, "Ymax", Ymax, digits))
    ok = 0;
  if (!write_mpfr_value (f, "Xrange", Xrange, digits))
    ok = 0;
  if (!write_mpfr_value (f, "Yrange", Yrange, digits))
    ok = 0;

  if (fprintf (f, "precision %lu\n", (unsigned long)current_precision) < 0)
    ok = 0;
  if (fprintf (f, "max_iter %d\n", MAX_ITER) < 0)
    ok = 0;
  if (fprintf (f, "palette_res %d\n", PAL_RES) < 0)
    ok = 0;
  if (fprintf (f, "palette\n") < 0)
    ok = 0;

  for (i = 0; i < PAL_RES; i++)
    {
      if (fprintf (f, "%d %d %d\n", RGB[i][0], RGB[i][1], RGB[i][2]) < 0)
        ok = 0;
    }

  if (fclose (f) != 0)
    ok = 0;

  return ok;
}

static void
skip_line (FILE *f)
{
  int c;

  while ((c = fgetc (f)) != EOF && c != '\n')
    ;
}

/* Find the precision field before the MPFR values are parsed, because the
   values must be read at the saved precision to round-trip exactly. */
static int
read_saved_precision (FILE *f, mpfr_prec_t *precision)
{
  char token[64];

  while (fscanf (f, "%63s", token) == 1)
    {
      if (token[0] == '#')
        {
          skip_line (f);
          continue;
        }

      if (strcmp (token, "precision") == 0)
        {
          unsigned long value;

          if (fscanf (f, "%lu", &value) != 1)
            return 0;
          if (value < (unsigned long)MPFR_PREC_MIN
              || value > (unsigned long)MPFR_PREC_MAX)
            return 0;

          *precision = (mpfr_prec_t)value;
          return 1;
        }
    }

  return 0;
}

int
read_parameters (const char *filename)
{
  FILE *f;
  mpfr_prec_t saved_precision;
  char token[64];
  int saved_xres = XRES;
  int saved_yres = YRES;
  int saved_palette_res = PAL_RES;
  int got_xmin = 0;
  int got_xmax = 0;
  int got_ymin = 0;
  int got_ymax = 0;
  int got_xrange = 0;
  int got_yrange = 0;
  int got_max_iter = 0;
  int got_palette = 0;
  int i;

  f = fopen (filename, "r");
  if (f == NULL)
    return 0;

  if (!read_saved_precision (f, &saved_precision))
    {
      fclose (f);
      return 0;
    }

  rewind (f);

  mpfr_set_prec (Xmin, saved_precision);
  mpfr_set_prec (Xmax, saved_precision);
  mpfr_set_prec (Ymin, saved_precision);
  mpfr_set_prec (Ymax, saved_precision);
  mpfr_set_prec (Xrange, saved_precision);
  mpfr_set_prec (Yrange, saved_precision);
  mpfr_set_prec (xstep, saved_precision);
  mpfr_set_prec (ystep, saved_precision);
  current_precision = saved_precision;

  while (fscanf (f, "%63s", token) == 1)
    {
      if (token[0] == '#')
        {
          skip_line (f);
          continue;
        }

      if (strcmp (token, "Xmin") == 0)
        {
          if (mpfr_inp_str (Xmin, f, 10, MPFR_RNDN) == 0)
            goto fail;
          got_xmin = 1;
        }
      else if (strcmp (token, "Xmax") == 0)
        {
          if (mpfr_inp_str (Xmax, f, 10, MPFR_RNDN) == 0)
            goto fail;
          got_xmax = 1;
        }
      else if (strcmp (token, "Ymin") == 0)
        {
          if (mpfr_inp_str (Ymin, f, 10, MPFR_RNDN) == 0)
            goto fail;
          got_ymin = 1;
        }
      else if (strcmp (token, "Ymax") == 0)
        {
          if (mpfr_inp_str (Ymax, f, 10, MPFR_RNDN) == 0)
            goto fail;
          got_ymax = 1;
        }
      else if (strcmp (token, "Xrange") == 0)
        {
          if (mpfr_inp_str (Xrange, f, 10, MPFR_RNDN) == 0)
            goto fail;
          got_xrange = 1;
        }
      else if (strcmp (token, "Yrange") == 0)
        {
          if (mpfr_inp_str (Yrange, f, 10, MPFR_RNDN) == 0)
            goto fail;
          got_yrange = 1;
        }
      else if (strcmp (token, "xres") == 0)
        {
          if (fscanf (f, "%d", &saved_xres) != 1)
            goto fail;
        }
      else if (strcmp (token, "yres") == 0)
        {
          if (fscanf (f, "%d", &saved_yres) != 1)
            goto fail;
        }
      else if (strcmp (token, "precision") == 0)
        {
          unsigned long value;

          if (fscanf (f, "%lu", &value) != 1)
            goto fail;
        }
      else if (strcmp (token, "max_iter") == 0)
        {
          if (fscanf (f, "%d", &MAX_ITER) != 1 || MAX_ITER < 1)
            goto fail;
          got_max_iter = 1;
        }
      else if (strcmp (token, "palette_res") == 0)
        {
          if (fscanf (f, "%d", &saved_palette_res) != 1
              || saved_palette_res != PAL_RES)
            goto fail;
        }
      else if (strcmp (token, "palette") == 0)
        {
          for (i = 0; i < PAL_RES; i++)
            {
              int r, g, b;

              if (fscanf (f, "%d %d %d", &r, &g, &b) != 3)
                goto fail;
              RGB[i][0] = r;
              RGB[i][1] = g;
              RGB[i][2] = b;
            }
          got_palette = 1;
        }
      else
        {
          skip_line (f);
        }
    }

  fclose (f);

  if (!got_xmin || !got_xmax || !got_ymin || !got_ymax
      || !got_xrange || !got_yrange || !got_max_iter || !got_palette)
    return 0;

  /* Rebuild the pixel steps from the loaded ranges. */
  mpfr_div_ui (xstep, Xrange, (unsigned long)XRES, MPFR_RNDN);
  mpfr_div_ui (ystep, Yrange, (unsigned long)YRES, MPFR_RNDN);

  if (saved_xres != XRES || saved_yres != YRES)
    fprintf (stderr,
             "Warning: parameter file is for %dx%d; using the current %dx%d\n",
             saved_xres, saved_yres, XRES, YRES);

  return 1;

fail:
  fclose (f);
  return 0;
}
