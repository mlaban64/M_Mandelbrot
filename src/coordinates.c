#include "coordinates.h"

#include "app_config.h"

mpfr_prec_t current_precision;
mpfr_t Xmin, Xmax, Ymin, Ymax, Xrange, Yrange, xstep, ystep;

static mpfr_prec_t precision_for_xstep (void);

/* Initialise the MPFR view at the default Mandelbrot window. */
void
init_coordinates (void)
{
  current_precision = MIN_PRECISION;

  mpfr_init2 (Xmin, current_precision);
  mpfr_init2 (Xmax, current_precision);
  mpfr_init2 (Ymin, current_precision);
  mpfr_init2 (Ymax, current_precision);
  mpfr_init2 (Xrange, current_precision);
  mpfr_init2 (Yrange, current_precision);
  mpfr_init2 (xstep, current_precision);
  mpfr_init2 (ystep, current_precision);

  mpfr_set_d (Xmin, -2.5, MPFR_RNDN);
  mpfr_set_d (Xmax, 1.25, MPFR_RNDN);
  mpfr_set_d (Ymin, -1.25, MPFR_RNDN);
  mpfr_set_d (Ymax, 1.25, MPFR_RNDN);

  mpfr_sub (Xrange, Xmax, Xmin, MPFR_RNDN);
  mpfr_sub (Yrange, Ymax, Ymin, MPFR_RNDN);
  mpfr_div_ui (xstep, Xrange, (unsigned long)XRES, MPFR_RNDN);
  mpfr_div_ui (ystep, Yrange, (unsigned long)YRES, MPFR_RNDN);

  update_precision ();
}

void
clear_coordinates (void)
{
  mpfr_clear (Xmin);
  mpfr_clear (Xmax);
  mpfr_clear (Ymin);
  mpfr_clear (Ymax);
  mpfr_clear (Xrange);
  mpfr_clear (Yrange);
  mpfr_clear (xstep);
  mpfr_clear (ystep);
  mpfr_free_cache ();
}

/*  Number of mantissa bits needed to resolve the current pixel step, plus a
    safety margin for accumulated rounding errors. */
static mpfr_prec_t
precision_for_xstep (void)
{
  mpfr_exp_t e;
  long bits;

  if (mpfr_zero_p (xstep))
    return current_precision;

  e = mpfr_get_exp (xstep);
  bits = 1 - (long)e + GUARD_BITS;
  if (bits < MIN_PRECISION)
    bits = MIN_PRECISION;

  return (mpfr_prec_t)bits;
}

/*  Raise the precision of all view variables when the zoom becomes too deep
    for the current precision.  Precision is never lowered, which keeps the
    already computed coordinates intact. */
void
update_precision (void)
{
  mpfr_prec_t p = precision_for_xstep ();

  if (p > current_precision)
    {
      mpfr_prec_round (Xmin, p, MPFR_RNDN);
      mpfr_prec_round (Xmax, p, MPFR_RNDN);
      mpfr_prec_round (Ymin, p, MPFR_RNDN);
      mpfr_prec_round (Ymax, p, MPFR_RNDN);
      mpfr_prec_round (Xrange, p, MPFR_RNDN);
      mpfr_prec_round (Yrange, p, MPFR_RNDN);
      mpfr_prec_round (xstep, p, MPFR_RNDN);
      mpfr_prec_round (ystep, p, MPFR_RNDN);
      current_precision = p;
    }

  /*  Recompute the steps at the (possibly) new precision. */
  mpfr_div_ui (xstep, Xrange, (unsigned long)XRES, MPFR_RNDN);
  mpfr_div_ui (ystep, Yrange, (unsigned long)YRES, MPFR_RNDN);
}

/*  Zoom by a factor of two around the last mouse click. */
void
zoom_at_click (int zoom_in)
{
  mpfr_t t;

  mpfr_init2 (t, current_precision);

  if (zoom_in)
    {
      mpfr_div_2ui (Xrange, Xrange, 1, MPFR_RNDN);
      mpfr_div_2ui (Yrange, Yrange, 1, MPFR_RNDN);
    }
  else
    {
      mpfr_mul_2ui (Xrange, Xrange, 1, MPFR_RNDN);
      mpfr_mul_2ui (Yrange, Yrange, 1, MPFR_RNDN);
    }

  /*  Xmin = Xmin + x_click*xstep - Xrange/2 */
  mpfr_mul_si (t, xstep, (long)x_click, MPFR_RNDN);
  mpfr_add (Xmin, Xmin, t, MPFR_RNDN);
  mpfr_div_2ui (t, Xrange, 1, MPFR_RNDN);
  mpfr_sub (Xmin, Xmin, t, MPFR_RNDN);
  mpfr_add (Xmax, Xmin, Xrange, MPFR_RNDN);

  /*  Ymin = Ymin + (YRES - y_click)*ystep - Yrange/2 */
  mpfr_mul_si (t, ystep, (long)(YRES - y_click), MPFR_RNDN);
  mpfr_add (Ymin, Ymin, t, MPFR_RNDN);
  mpfr_div_2ui (t, Yrange, 1, MPFR_RNDN);
  mpfr_sub (Ymin, Ymin, t, MPFR_RNDN);
  mpfr_add (Ymax, Ymin, Yrange, MPFR_RNDN);

  update_precision ();
  mpfr_clear (t);
}

/*  Zoom into one quadrant (or the centre when xside and yside are zero).
    xside: -1 = left, 0 = centre, +1 = right
    yside: -1 = lower, 0 = centre, +1 = upper               */
void
zoom_quadrant (int xside, int yside)
{
  mpfr_t t;

  mpfr_init2 (t, current_precision);

  mpfr_div_2ui (Xrange, Xrange, 1, MPFR_RNDN);
  mpfr_div_2ui (Yrange, Yrange, 1, MPFR_RNDN);

  if (xside > 0)
    mpfr_add (Xmin, Xmin, Xrange, MPFR_RNDN);
  else if (xside == 0)
    {
      mpfr_div_2ui (t, Xrange, 1, MPFR_RNDN);
      mpfr_add (Xmin, Xmin, t, MPFR_RNDN);
    }

  if (yside > 0)
    mpfr_add (Ymin, Ymin, Yrange, MPFR_RNDN);
  else if (yside == 0)
    {
      mpfr_div_2ui (t, Yrange, 1, MPFR_RNDN);
      mpfr_add (Ymin, Ymin, t, MPFR_RNDN);
    }

  mpfr_add (Xmax, Xmin, Xrange, MPFR_RNDN);
  mpfr_add (Ymax, Ymin, Yrange, MPFR_RNDN);

  update_precision ();
  mpfr_clear (t);
}
