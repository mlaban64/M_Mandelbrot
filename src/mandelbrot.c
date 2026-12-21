#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif

#include "mandelbrot.h"

#include "coordinates.h"
#include "gfxlib_win11.h"

#include <mpfr.h>
#include <stddef.h>
#include <stdlib.h>

/* Preview renders every PREVIEW_BLOCK x PREVIEW_BLOCK screen pixels with one
   sample and limits the iteration count so the first image appears quickly. */
#define PREVIEW_BLOCK 8
#define PREVIEW_MAX_ITER 200

/* Maximum exponent difference between the coordinate magnitude and the pixel
   step for which a double-precision preview is considered safe. */
#define DOUBLE_SAFE_BITS 45

#define BLACK_COLOR 0xFF000000u
#define INDEX_BLACK 0xFFFFu

typedef struct render_job
{
  int block_size;
  int iter_limit;
  int use_double;
  int check_interior;
  mpfr_prec_t precision;
  double xmin_d, ymax_d, xstep_d, ystep_d;
  int unit_begin;
  int unit_end;
  volatile LONG next_unit;
  volatile LONG cancel;
  int workers_done;
} render_job;

typedef struct worker_ctx
{
  mpfr_t cx, cy, zx, zy, zxsq, zysq, sum, ozx, t, stepb;
  mpfr_t it1, it2, it3;
  mpfr_prec_t prec;
  int initialized;
} worker_ctx;

typedef struct worker
{
  HANDLE thread;
  worker_ctx ctx;
} worker;

static unsigned int *frame_buffer = NULL;
static unsigned short *index_buffer = NULL;
static int frame_valid = 0;

static CRITICAL_SECTION pool_lock;
static CONDITION_VARIABLE pool_cv;
static int pool_lock_ready = 0;
static int pool_shutdown = 0;
static unsigned int pool_generation = 0;
static render_job *volatile pool_active_job = NULL;
static HANDLE pool_job_done = NULL;
static int pool_worker_count = 0;
static worker *pool_workers = NULL;

static void clear_worker_ctx (worker_ctx *ctx);
static void process_job (render_job *job, worker_ctx *ctx);

/* ------------------------------------------------------------------ */
/* Colour and small helpers                                           */
/* ------------------------------------------------------------------ */

static unsigned int
packed_color_from_index (unsigned short index)
{
  if (index >= PAL_RES)
    return BLACK_COLOR;

  return 0xFF000000u | ((unsigned int) RGB[index][0] << 16)
         | ((unsigned int) RGB[index][1] << 8) | (unsigned int) RGB[index][2];
}

static int
inside_cardioid_bulb_double (double cx, double cy)
{
  double x = cx - 0.25;
  double y2 = cy * cy;
  double q = x * x + y2;
  double dx;

  /* Main cardioid. */
  if (q * (q + x) <= 0.25 * y2)
    return 1;

  /* Period-2 bulb. */
  dx = cx + 1.0;
  if (dx * dx + y2 <= 0.0625)
    return 1;

  return 0;
}

static void
fill_block (int x0, int y0, int block_size, unsigned short index,
            unsigned int color)
{
  int x1 = x0 + block_size;
  int y1 = y0 + block_size;
  int x, y;

  if (x1 > XRES)
    x1 = XRES;
  if (y1 > YRES)
    y1 = YRES;

  for (y = y0; y < y1; y++)
    {
      unsigned int *row = frame_buffer + (size_t) y * (size_t) XRES;
      unsigned short *irow = index_buffer + (size_t) y * (size_t) XRES;

      for (x = x0; x < x1; x++)
        {
          row[x] = color;
          irow[x] = index;
        }
    }
}

/* ------------------------------------------------------------------ */
/* MPFR worker context                                                */
/* ------------------------------------------------------------------ */

static void
clear_worker_ctx (worker_ctx *ctx)
{
  if (!ctx->initialized)
    return;

  mpfr_clear (ctx->cx);
  mpfr_clear (ctx->cy);
  mpfr_clear (ctx->zx);
  mpfr_clear (ctx->zy);
  mpfr_clear (ctx->zxsq);
  mpfr_clear (ctx->zysq);
  mpfr_clear (ctx->sum);
  mpfr_clear (ctx->ozx);
  mpfr_clear (ctx->t);
  mpfr_clear (ctx->stepb);
  mpfr_clear (ctx->it1);
  mpfr_clear (ctx->it2);
  mpfr_clear (ctx->it3);
  ctx->initialized = 0;
}

static void
ensure_worker_ctx (worker_ctx *ctx, mpfr_prec_t prec)
{
  if (ctx->initialized && ctx->prec == prec)
    return;

  clear_worker_ctx (ctx);

  mpfr_init2 (ctx->cx, prec);
  mpfr_init2 (ctx->cy, prec);
  mpfr_init2 (ctx->zx, prec);
  mpfr_init2 (ctx->zy, prec);
  mpfr_init2 (ctx->zxsq, prec);
  mpfr_init2 (ctx->zysq, prec);
  mpfr_init2 (ctx->sum, prec);
  mpfr_init2 (ctx->ozx, prec);
  mpfr_init2 (ctx->t, prec);
  mpfr_init2 (ctx->stepb, prec);
  mpfr_init2 (ctx->it1, prec);
  mpfr_init2 (ctx->it2, prec);
  mpfr_init2 (ctx->it3, prec);
  ctx->prec = prec;
  ctx->initialized = 1;
}

static int
inside_cardioid_bulb_mpfr (worker_ctx *ctx, const mpfr_t cx, const mpfr_t cy)
{
  /* Main cardioid: q = (cx - 0.25)^2 + cy^2; q*(q + cx - 0.25) <= cy^2/4 */
  mpfr_sub_d (ctx->it1, cx, 0.25, MPFR_RNDN);
  mpfr_sqr (ctx->it2, ctx->it1, MPFR_RNDN);
  mpfr_sqr (ctx->it3, cy, MPFR_RNDN);
  mpfr_add (ctx->it2, ctx->it2, ctx->it3, MPFR_RNDN);
  mpfr_add (ctx->it1, ctx->it2, ctx->it1, MPFR_RNDN);
  mpfr_mul (ctx->it1, ctx->it2, ctx->it1, MPFR_RNDN);
  mpfr_div_2ui (ctx->it3, ctx->it3, 2, MPFR_RNDN);
  if (mpfr_cmp (ctx->it1, ctx->it3) <= 0)
    return 1;

  /* Period-2 bulb: (cx + 1)^2 + cy^2 <= 1/16 */
  mpfr_add_d (ctx->it1, cx, 1.0, MPFR_RNDN);
  mpfr_sqr (ctx->it1, ctx->it1, MPFR_RNDN);
  mpfr_sqr (ctx->it2, cy, MPFR_RNDN);
  mpfr_add (ctx->it1, ctx->it1, ctx->it2, MPFR_RNDN);
  mpfr_set_d (ctx->it3, 0.0625, MPFR_RNDN);
  if (mpfr_cmp (ctx->it1, ctx->it3) <= 0)
    return 1;

  return 0;
}

/* ------------------------------------------------------------------ */
/* Pixel iteration                                                    */
/* ------------------------------------------------------------------ */

static unsigned short
run_double_pixel (render_job *job, double cx, double cy)
{
  double x, y, x2, y2;
  int iter = 0;

  if (job->check_interior && inside_cardioid_bulb_double (cx, cy))
    return INDEX_BLACK;

  /* Same iteration/colour convention as the original MPFR renderer. */
  x = cx;
  y = cy;
  x2 = x * x;
  y2 = y * y;

  while (x2 + y2 < 4.0)
    {
      double nx = x2 - y2 + cx;
      double ny = 2.0 * x * y + cy;

      x = nx;
      y = ny;
      iter++;
      if (iter == job->iter_limit)
        break;
      x2 = x * x;
      y2 = y * y;
    }

  if (iter == job->iter_limit)
    return INDEX_BLACK;
  return (unsigned short) (iter % PAL_RES);
}

static unsigned short
run_mpfr_pixel (render_job *job, worker_ctx *ctx, const mpfr_t cx,
                const mpfr_t cy)
{
  int iter = 0;

  if (job->check_interior && inside_cardioid_bulb_mpfr (ctx, cx, cy))
    return INDEX_BLACK;

  mpfr_set (ctx->zx, cx, MPFR_RNDN);
  mpfr_set (ctx->zy, cy, MPFR_RNDN);
  mpfr_sqr (ctx->zxsq, ctx->zx, MPFR_RNDN);
  mpfr_sqr (ctx->zysq, ctx->zy, MPFR_RNDN);
  mpfr_add (ctx->sum, ctx->zxsq, ctx->zysq, MPFR_RNDN);

  while (mpfr_cmp_ui (ctx->sum, 4) < 0)
    {
      if (job->cancel)
        return INDEX_BLACK;

      mpfr_sub (ctx->ozx, ctx->zxsq, ctx->zysq, MPFR_RNDN);
      mpfr_add (ctx->ozx, ctx->ozx, cx, MPFR_RNDN);

      mpfr_mul (ctx->t, ctx->zx, ctx->zy, MPFR_RNDN);
      mpfr_mul_2ui (ctx->t, ctx->t, 1, MPFR_RNDN);
      mpfr_add (ctx->zy, ctx->t, cy, MPFR_RNDN);
      mpfr_swap (ctx->zx, ctx->ozx);

      iter++;
      if (iter == job->iter_limit)
        break;

      mpfr_sqr (ctx->zxsq, ctx->zx, MPFR_RNDN);
      mpfr_sqr (ctx->zysq, ctx->zy, MPFR_RNDN);
      mpfr_add (ctx->sum, ctx->zxsq, ctx->zysq, MPFR_RNDN);
    }

  if (iter == job->iter_limit)
    return INDEX_BLACK;
  return (unsigned short) (iter % PAL_RES);
}

/* ------------------------------------------------------------------ */
/* Block-row rendering                                                */
/* ------------------------------------------------------------------ */

static void
process_block_row_double (render_job *job, int brow)
{
  int block_size = job->block_size;
  int y0 = brow * block_size;
  int block_cols = (XRES + block_size - 1) / block_size;
  double half = 0.5 * (double) block_size;
  double cy = job->ymax_d
              - ((double) (brow * block_size) + half) * job->ystep_d;
  int bx;

  for (bx = 0; bx < block_cols; bx++)
    {
      double cx;
      unsigned short index;
      unsigned int color;

      if (job->cancel)
        return;

      cx = job->xmin_d
           + ((double) (bx * block_size) + half) * job->xstep_d;
      index = run_double_pixel (job, cx, cy);
      color = packed_color_from_index (index);

      if (block_size == 1)
        {
          size_t pos = (size_t) y0 * (size_t) XRES + (size_t) bx;

          frame_buffer[pos] = color;
          index_buffer[pos] = index;
        }
      else
        fill_block (bx * block_size, y0, block_size, index, color);
    }
}

static void
process_block_row_mpfr (render_job *job, worker_ctx *ctx, int brow)
{
  int block_size = job->block_size;
  int y0 = brow * block_size;
  int block_cols = (XRES + block_size - 1) / block_size;
  int bx;

  ensure_worker_ctx (ctx, job->precision);

  /* cy = Ymax - brow*B*ystep - (B/2)*ystep */
  mpfr_mul_ui (ctx->stepb, ystep, (unsigned long) block_size, MPFR_RNDN);
  mpfr_mul_ui (ctx->t, ctx->stepb, (unsigned long) brow, MPFR_RNDN);
  mpfr_sub (ctx->cy, Ymax, ctx->t, MPFR_RNDN);
  mpfr_div_2ui (ctx->t, ctx->stepb, 1, MPFR_RNDN);
  mpfr_sub (ctx->cy, ctx->cy, ctx->t, MPFR_RNDN);

  /* First block sample: cx = Xmin + (B/2)*xstep */
  mpfr_mul_ui (ctx->stepb, xstep, (unsigned long) block_size, MPFR_RNDN);
  mpfr_div_2ui (ctx->t, ctx->stepb, 1, MPFR_RNDN);
  mpfr_add (ctx->cx, Xmin, ctx->t, MPFR_RNDN);

  for (bx = 0; bx < block_cols; bx++)
    {
      unsigned short index;
      unsigned int color;

      if (job->cancel)
        return;

      index = run_mpfr_pixel (job, ctx, ctx->cx, ctx->cy);
      if (job->cancel)
        return;

      color = packed_color_from_index (index);

      if (block_size == 1)
        {
          size_t pos = (size_t) y0 * (size_t) XRES + (size_t) bx;

          frame_buffer[pos] = color;
          index_buffer[pos] = index;
        }
      else
        fill_block (bx * block_size, y0, block_size, index, color);

      mpfr_add (ctx->cx, ctx->cx, ctx->stepb, MPFR_RNDN);
    }
}

static void
process_job (render_job *job, worker_ctx *ctx)
{
  for (;;)
    {
      LONG raw;
      int unit;

      if (job->cancel)
        return;

      raw = InterlockedIncrement (&job->next_unit);
      unit = (int) raw - 1;
      if (unit >= job->unit_end)
        return;

      if (job->use_double)
        process_block_row_double (job, unit);
      else
        process_block_row_mpfr (job, ctx, unit);
    }
}

/* ------------------------------------------------------------------ */
/* Persistent worker pool                                             */
/* ------------------------------------------------------------------ */

static DWORD WINAPI
render_worker (LPVOID arg)
{
  worker *w = (worker *) arg;
  unsigned int seen = 0;
  render_job *job = NULL;

  EnterCriticalSection (&pool_lock);
  while (!pool_shutdown)
    {
      while (!pool_shutdown && pool_generation == seen)
        SleepConditionVariableCS (&pool_cv, &pool_lock, INFINITE);

      if (pool_shutdown)
        break;

      seen = pool_generation;
      job = pool_active_job;
      LeaveCriticalSection (&pool_lock);

      if (job != NULL)
        process_job (job, &w->ctx);

      EnterCriticalSection (&pool_lock);
      if (job != NULL)
        {
          job->workers_done++;
          if (job->workers_done == pool_worker_count)
            SetEvent (pool_job_done);
        }
      job = NULL;
    }
  LeaveCriticalSection (&pool_lock);

  clear_worker_ctx (&w->ctx);
  return 0;
}

static void
launch_render_job (render_job *job)
{
  ResetEvent (pool_job_done);

  EnterCriticalSection (&pool_lock);
  pool_active_job = job;
  pool_generation++;
  WakeAllConditionVariable (&pool_cv);
  LeaveCriticalSection (&pool_lock);
}

/* Wait for the current job.  While waiting, check for input/window events so
   a slow batch remains cancellable; if an event arrives, ask the workers to
   stop and drain the job before returning. */
static int
wait_render_job (render_job *job)
{
  for (;;)
    {
      DWORD w = WaitForSingleObject (pool_job_done, 10);

      if (w == WAIT_OBJECT_0)
        return job->cancel ? 1 : 0;
      if (w == WAIT_FAILED)
        {
          job->cancel = 1;
          WaitForSingleObject (pool_job_done, INFINITE);
          return 1;
        }

      if (!gfxlib_window_open ())
        {
          job->cancel = 1;
          WaitForSingleObject (pool_job_done, INFINITE);
          return 1;
        }

      if (gfxlib_checkevent_waiting () != 0)
        {
          job->cancel = 1;
          WaitForSingleObject (pool_job_done, INFINITE);
          return 1;
        }
    }
}

/* ------------------------------------------------------------------ */
/* Double-precision feasibility and interior-region checks            */
/* ------------------------------------------------------------------ */

static void
update_max_exp (mpfr_exp_t *max_exp, int *have, const mpfr_t value)
{
  if (!mpfr_zero_p (value))
    {
      mpfr_exp_t e = mpfr_get_exp (value);

      if (!*have || e > *max_exp)
        *max_exp = e;
      *have = 1;
    }
}

static int
coordinates_fit_double (void)
{
  mpfr_exp_t step_exp, xstep_exp, ystep_exp;
  mpfr_exp_t coord_exp = 0;
  int have_coord = 0;

  if (mpfr_zero_p (xstep) || mpfr_zero_p (ystep))
    return 0;

  xstep_exp = mpfr_get_exp (xstep);
  ystep_exp = mpfr_get_exp (ystep);
  step_exp = (xstep_exp < ystep_exp) ? xstep_exp : ystep_exp;

  update_max_exp (&coord_exp, &have_coord, Xmin);
  update_max_exp (&coord_exp, &have_coord, Xmax);
  update_max_exp (&coord_exp, &have_coord, Ymin);
  update_max_exp (&coord_exp, &have_coord, Ymax);

  if (!have_coord)
    return 0;

  if (step_exp < -900 || coord_exp < -900 || coord_exp > 900)
    return 0;

  return (coord_exp - step_exp) <= DOUBLE_SAFE_BITS;
}

static int
view_overlaps_interior_bbox (void)
{
  /* Conservative bounding box covering the main cardioid and period-2 bulb. */
  if (mpfr_cmp_d (Xmin, 0.25) > 0 || mpfr_cmp_d (Xmax, -1.25) < 0)
    return 0;
  if (mpfr_cmp_d (Ymin, 0.7) > 0 || mpfr_cmp_d (Ymax, -0.7) < 0)
    return 0;
  return 1;
}

/* ------------------------------------------------------------------ */
/* Public interface                                                   */
/* ------------------------------------------------------------------ */

int
init_mandelbrot (void)
{
  int i;

  frame_buffer = malloc ((size_t) XRES * (size_t) YRES
                         * sizeof (*frame_buffer));
  if (frame_buffer == NULL)
    return -1;

  index_buffer = malloc ((size_t) XRES * (size_t) YRES
                         * sizeof (*index_buffer));
  if (index_buffer == NULL)
    {
      free (frame_buffer);
      frame_buffer = NULL;
      return -1;
    }

  frame_valid = 0;

  InitializeCriticalSection (&pool_lock);
  pool_lock_ready = 1;
  InitializeConditionVariable (&pool_cv);

  pool_job_done = CreateEvent (NULL, TRUE, FALSE, NULL);
  if (pool_job_done == NULL)
    {
      cleanup_mandelbrot ();
      return -1;
    }

  pool_shutdown = 0;
  pool_generation = 0;
  pool_active_job = NULL;
  pool_worker_count = MAX_THREADS;
  pool_workers = calloc ((size_t) MAX_THREADS, sizeof (*pool_workers));
  if (pool_workers == NULL)
    {
      cleanup_mandelbrot ();
      return -1;
    }

  for (i = 0; i < MAX_THREADS; i++)
    {
      pool_workers[i].thread = CreateThread (NULL, 0, render_worker,
                                             &pool_workers[i], 0, NULL);
      if (pool_workers[i].thread == NULL)
        {
          pool_worker_count = i;
          cleanup_mandelbrot ();
          return -1;
        }
    }

  return 0;
}

void
cleanup_mandelbrot (void)
{
  int i;

  if (pool_lock_ready)
    {
      EnterCriticalSection (&pool_lock);
      pool_shutdown = 1;
      WakeAllConditionVariable (&pool_cv);
      LeaveCriticalSection (&pool_lock);

      if (pool_workers != NULL)
        {
          for (i = 0; i < pool_worker_count; i++)
            {
              if (pool_workers[i].thread != NULL)
                {
                  WaitForSingleObject (pool_workers[i].thread, INFINITE);
                  CloseHandle (pool_workers[i].thread);
                  pool_workers[i].thread = NULL;
                }
            }
          free (pool_workers);
          pool_workers = NULL;
        }

      if (pool_job_done != NULL)
        {
          CloseHandle (pool_job_done);
          pool_job_done = NULL;
        }

      DeleteCriticalSection (&pool_lock);
      pool_lock_ready = 0;
      pool_worker_count = 0;
    }

  free (frame_buffer);
  frame_buffer = NULL;
  free (index_buffer);
  index_buffer = NULL;
  frame_valid = 0;
}

int
render_mandelbrot (int preview)
{
  int block_size = preview ? PREVIEW_BLOCK : 1;
  int iter_limit;
  int fits_double;
  int use_double;
  int overlaps;
  int check_interior;
  int block_rows;
  int batch_block_rows;
  int brow_start;
  double xmin_d = 0.0, ymax_d = 0.0, xstep_d = 0.0, ystep_d = 0.0;

  if (preview)
    {
      iter_limit = (MAX_ITER < PREVIEW_MAX_ITER) ? MAX_ITER : PREVIEW_MAX_ITER;
      frame_valid = 0;
    }
  else
    iter_limit = MAX_ITER;

  fits_double = coordinates_fit_double ();
  use_double = preview && fits_double;
  overlaps = view_overlaps_interior_bbox ();

  if (use_double)
    check_interior = overlaps;
  else if (!preview && fits_double)
    check_interior = overlaps;
  else
    check_interior = 0;

  if (use_double)
    {
      xmin_d = mpfr_get_d (Xmin, MPFR_RNDN);
      ymax_d = mpfr_get_d (Ymax, MPFR_RNDN);
      xstep_d = mpfr_get_d (xstep, MPFR_RNDN);
      ystep_d = mpfr_get_d (ystep, MPFR_RNDN);
    }

  block_rows = (YRES + block_size - 1) / block_size;
  batch_block_rows = preview ? 8 : 4;

  for (brow_start = 0; brow_start < block_rows;
       brow_start += batch_block_rows)
    {
      render_job job;
      int brow_end = brow_start + batch_block_rows;
      int y0, y1;

      if (brow_end > block_rows)
        brow_end = block_rows;

      if (!gfxlib_window_open ())
        return 1;
      if (gfxlib_checkevent_waiting () != 0)
        return 1;

      job.block_size = block_size;
      job.iter_limit = iter_limit;
      job.use_double = use_double;
      job.check_interior = check_interior;
      job.precision = current_precision;
      job.xmin_d = xmin_d;
      job.ymax_d = ymax_d;
      job.xstep_d = xstep_d;
      job.ystep_d = ystep_d;
      job.unit_begin = brow_start;
      job.unit_end = brow_end;
      job.next_unit = brow_start;
      job.cancel = 0;
      job.workers_done = 0;

      launch_render_job (&job);
      if (wait_render_job (&job))
        return 1;

      y0 = brow_start * block_size;
      y1 = brow_end * block_size;
      if (y1 > YRES)
        y1 = YRES;
      if (y1 > y0)
        gfxlib_blit_rgb (0, y0, XRES, y1 - y0,
                         frame_buffer + (size_t) y0 * (size_t) XRES);
    }

  gfxlib_flushwindow ();
  if (!preview)
    frame_valid = 1;
  return 0;
}

int
redraw_mandelbrot (void)
{
  unsigned int palette[PAL_RES];
  size_t count;
  size_t i;

  if (!frame_valid || frame_buffer == NULL || index_buffer == NULL)
    return 1;

  for (i = 0; i < PAL_RES; i++)
    palette[i] = 0xFF000000u | ((unsigned int) RGB[i][0] << 16)
                 | ((unsigned int) RGB[i][1] << 8)
                 | (unsigned int) RGB[i][2];

  count = (size_t) XRES * (size_t) YRES;
  for (i = 0; i < count; i++)
    {
      unsigned short index = index_buffer[i];

      frame_buffer[i] = (index < PAL_RES) ? palette[index] : BLACK_COLOR;
    }

  gfxlib_blit_rgb (0, 0, XRES, YRES, frame_buffer);
  gfxlib_flushwindow ();
  return 0;
}
