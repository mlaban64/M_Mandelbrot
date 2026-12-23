#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif

#include "mandelbrot.h"

#include "coordinates.h"
#include "gfxlib_win11.h"

#include <mpfr.h>
#include <stddef.h>
#include <stdlib.h>

/* Preview block size.  Previews use the current MAX_ITER so their colours
   and black regions stay consistent with the exact final render. */
#define PREVIEW_BLOCK 8

/* Adaptive preview: a very coarse first pass followed by refinement of tiles
   that contain colour/iteration transitions down to PREVIEW_BLOCK blocks. */
#define PREVIEW_COARSE_BLOCK 16
#define PREVIEW_COARSE_TILE_CELLS 16
#define PREVIEW_REFINE_TILE_CELLS 8
#define PREVIEW_EDGE_ITER_DIFF 4
#define PREVIEW_SCALE (PREVIEW_COARSE_BLOCK / PREVIEW_BLOCK)
#define PREVIEW_COARSE_CELLS_PER_TILE \
  (PREVIEW_REFINE_TILE_CELLS / PREVIEW_SCALE)

/* Final pass tile size in pixels. */
#define FINAL_TILE_CELLS 32

/* Maximum exponent difference between the coordinate magnitude and the pixel
   step for which a double-precision preview is considered safe. */
#define DOUBLE_SAFE_BITS 45

#define BLACK_COLOR 0xFF000000u
#define INDEX_BLACK 0xFFFFu

typedef struct render_task
{
  int gx0, gy0, gx1, gy1; /* sample-cell rectangle: [gx0,gx1) x [gy0,gy1) */
} render_task;

typedef struct render_job
{
  int block_size;
  int iter_limit;
  int use_double;
  int check_interior;
  mpfr_prec_t precision;
  double xmin_d, ymax_d, xstep_d, ystep_d;
  int grid_w, grid_h;
  const render_task *tasks;
  int task_count;
  mpfr_t *cx_table;
  int *metric;
  volatile LONG *completed;
  unsigned char *flushed;
  volatile LONG next_task;
  volatile LONG cancel;
  int workers_done;
} render_job;

typedef struct pass_spec
{
  int block_size;
  int iter_limit;
  int use_double;
  int check_interior;
  int grid_w, grid_h;
  const render_task *tasks;
  int task_count;
  int *metric;
} pass_spec;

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

/* result is the escaped iteration count, or -1 for interior/limit. */
static void
store_cell (render_job *job, int gx, int gy, int result)
{
  unsigned short index;
  unsigned int color;

  if (job->metric != NULL)
    job->metric[(size_t) gy * (size_t) job->grid_w + (size_t) gx] = result;

  if (result < 0)
    index = INDEX_BLACK;
  else
    index = (unsigned short) (result % PAL_RES);

  color = packed_color_from_index (index);

  if (job->block_size == 1)
    {
      size_t pos = (size_t) gy * (size_t) XRES + (size_t) gx;

      frame_buffer[pos] = color;
      index_buffer[pos] = index;
    }
  else
    fill_block (gx * job->block_size, gy * job->block_size,
                job->block_size, index, color);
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

/* Return the escaped iteration count, or -1 for interior / iteration limit. */
static int
run_double_pixel (render_job *job, double cx, double cy)
{
  double x, y, x2, y2;
  int iter = 0;

  if (job->check_interior && inside_cardioid_bulb_double (cx, cy))
    return -1;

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
    return -1;
  return iter;
}

static int
run_mpfr_pixel (render_job *job, worker_ctx *ctx, const mpfr_t cx,
                const mpfr_t cy)
{
  int iter = 0;

  if (job->check_interior && inside_cardioid_bulb_mpfr (ctx, cx, cy))
    return -1;

  mpfr_set (ctx->zx, cx, MPFR_RNDN);
  mpfr_set (ctx->zy, cy, MPFR_RNDN);
  mpfr_sqr (ctx->zxsq, ctx->zx, MPFR_RNDN);
  mpfr_sqr (ctx->zysq, ctx->zy, MPFR_RNDN);
  mpfr_add (ctx->sum, ctx->zxsq, ctx->zysq, MPFR_RNDN);

  while (mpfr_cmp_ui (ctx->sum, 4) < 0)
    {
      if (job->cancel)
        return -1;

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
    return -1;
  return iter;
}

/* ------------------------------------------------------------------ */
/* Tile rendering                                                     */
/* ------------------------------------------------------------------ */

static void
process_task_double (render_job *job, const render_task *task)
{
  int block_size = job->block_size;
  double half = 0.5 * (double) block_size;
  int gy, gx;

  for (gy = task->gy0; gy < task->gy1; gy++)
    {
      double cy = job->ymax_d
                  - ((double) (gy * block_size) + half) * job->ystep_d;

      if (job->cancel)
        return;

      for (gx = task->gx0; gx < task->gx1; gx++)
        {
          double cx;
          int result;

          if (job->cancel)
            return;

          cx = job->xmin_d
               + ((double) (gx * block_size) + half) * job->xstep_d;
          result = run_double_pixel (job, cx, cy);
          if (job->cancel)
            return;
          store_cell (job, gx, gy, result);
        }
    }
}

static void
process_task_mpfr (render_job *job, worker_ctx *ctx,
                   const render_task *task)
{
  int block_size = job->block_size;
  int gy, gx;

  ensure_worker_ctx (ctx, job->precision);

  mpfr_mul_ui (ctx->stepb, ystep, (unsigned long) block_size, MPFR_RNDN);

  for (gy = task->gy0; gy < task->gy1; gy++)
    {
      if (job->cancel)
        return;

      /* cy = Ymax - gy*B*ystep - (B/2)*ystep */
      mpfr_mul_ui (ctx->t, ctx->stepb, (unsigned long) gy, MPFR_RNDN);
      mpfr_sub (ctx->cy, Ymax, ctx->t, MPFR_RNDN);
      mpfr_div_2ui (ctx->t, ctx->stepb, 1, MPFR_RNDN);
      mpfr_sub (ctx->cy, ctx->cy, ctx->t, MPFR_RNDN);

      for (gx = task->gx0; gx < task->gx1; gx++)
        {
          int result;

          if (job->cancel)
            return;

          result = run_mpfr_pixel (job, ctx, job->cx_table[gx], ctx->cy);
          if (job->cancel)
            return;
          store_cell (job, gx, gy, result);
        }
    }
}

static void
process_job (render_job *job, worker_ctx *ctx)
{
  for (;;)
    {
      LONG raw;
      int task_index;

      if (job->cancel)
        return;

      raw = InterlockedIncrement (&job->next_task);
      task_index = (int) raw - 1;
      if (task_index >= job->task_count)
        return;

      if (job->use_double)
        process_task_double (job, &job->tasks[task_index]);
      else
        process_task_mpfr (job, ctx, &job->tasks[task_index]);

      if (job->cancel)
        return;

      InterlockedExchange (&job->completed[task_index], 1);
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

/* Copy any tasks finished by the workers into the window back buffer. */
static int
flush_completed_tasks (render_job *job, int force_all)
{
  int i;
  int any = 0;

  for (i = 0; i < job->task_count; i++)
    {
      const render_task *task;
      int x0, y0, x1, y1;

      if (job->flushed[i])
        continue;
      if (!force_all && !job->completed[i])
        continue;

      task = &job->tasks[i];
      x0 = task->gx0 * job->block_size;
      y0 = task->gy0 * job->block_size;
      x1 = task->gx1 * job->block_size;
      y1 = task->gy1 * job->block_size;
      if (x1 > XRES)
        x1 = XRES;
      if (y1 > YRES)
        y1 = YRES;

      if (x1 > x0 && y1 > y0)
        {
          gfxlib_blit_rgb (x0, y0, x1 - x0, y1 - y0,
                           frame_buffer + (size_t) y0 * (size_t) XRES
                               + (size_t) x0,
                           XRES);
          any = 1;
        }
      job->flushed[i] = 1;
    }

  return any;
}

/* Wait for the current job.  While waiting, copy completed tiles to the
   window and check for input/window events so a slow pass remains
   cancellable; if an event arrives, ask the workers to stop and drain the
   job before returning. */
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

      flush_completed_tasks (job, 0);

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
/* Coordinate table and task construction                             */
/* ------------------------------------------------------------------ */

static mpfr_t *
build_cx_table (int grid_w, int block_size, mpfr_prec_t precision)
{
  mpfr_t stepb, half, cur;
  mpfr_t *table;
  int i;

  table = malloc ((size_t) grid_w * sizeof (*table));
  if (table == NULL)
    return NULL;

  mpfr_init2 (stepb, precision);
  mpfr_init2 (half, precision);
  mpfr_init2 (cur, precision);

  /* Same recurrence as the original row renderer:
     cx0 = Xmin + (B/2)*xstep, then cx += B*xstep per sample. */
  mpfr_mul_ui (stepb, xstep, (unsigned long) block_size, MPFR_RNDN);
  mpfr_div_2ui (half, stepb, 1, MPFR_RNDN);
  mpfr_add (cur, Xmin, half, MPFR_RNDN);

  for (i = 0; i < grid_w; i++)
    {
      mpfr_init2 (table[i], precision);
      mpfr_set (table[i], cur, MPFR_RNDN);
      mpfr_add (cur, cur, stepb, MPFR_RNDN);
    }

  mpfr_clear (stepb);
  mpfr_clear (half);
  mpfr_clear (cur);

  return table;
}

static void
clear_cx_table (mpfr_t *table, int grid_w)
{
  int i;

  if (table == NULL)
    return;
  for (i = 0; i < grid_w; i++)
    mpfr_clear (table[i]);
  free (table);
}

static render_task *
build_grid_tasks (int grid_w, int grid_h, int tile_cells, int *count)
{
  int tiles_w = (grid_w + tile_cells - 1) / tile_cells;
  int tiles_h = (grid_h + tile_cells - 1) / tile_cells;
  int total = tiles_w * tiles_h;
  render_task *tasks = malloc ((size_t) total * sizeof (*tasks));
  int tx, ty;
  int index = 0;

  if (tasks == NULL)
    return NULL;

  for (ty = 0; ty < tiles_h; ty++)
    {
      for (tx = 0; tx < tiles_w; tx++)
        {
          int gx0 = tx * tile_cells;
          int gy0 = ty * tile_cells;
          int gx1 = gx0 + tile_cells;
          int gy1 = gy0 + tile_cells;

          if (gx1 > grid_w)
            gx1 = grid_w;
          if (gy1 > grid_h)
            gy1 = grid_h;

          tasks[index].gx0 = gx0;
          tasks[index].gy0 = gy0;
          tasks[index].gx1 = gx1;
          tasks[index].gy1 = gy1;
          index++;
        }
    }

  *count = total;
  return tasks;
}

/* Execute one complete pass over the tasks described by spec. */
static int
run_render_pass (const pass_spec *spec)
{
  render_job job;
  volatile LONG *completed = NULL;
  unsigned char *flushed = NULL;
  mpfr_t *cx_table = NULL;
  double xmin_d = 0.0, ymax_d = 0.0, xstep_d = 0.0, ystep_d = 0.0;
  int rc;

  if (spec->task_count <= 0)
    return 0;

  if (!gfxlib_window_open ())
    return 1;
  if (gfxlib_checkevent_waiting () != 0)
    return 1;

  completed = (volatile LONG *) calloc ((size_t) spec->task_count,
                                        sizeof (LONG));
  flushed = calloc ((size_t) spec->task_count, 1);
  if (completed == NULL || flushed == NULL)
    {
      free ((void *) completed);
      free (flushed);
      return 1;
    }

  if (!spec->use_double)
    {
      cx_table = build_cx_table (spec->grid_w, spec->block_size,
                                 current_precision);
      if (cx_table == NULL)
        {
          free ((void *) completed);
          free (flushed);
          return 1;
        }
    }
  else
    {
      xmin_d = mpfr_get_d (Xmin, MPFR_RNDN);
      ymax_d = mpfr_get_d (Ymax, MPFR_RNDN);
      xstep_d = mpfr_get_d (xstep, MPFR_RNDN);
      ystep_d = mpfr_get_d (ystep, MPFR_RNDN);
    }

  job.block_size = spec->block_size;
  job.iter_limit = spec->iter_limit;
  job.use_double = spec->use_double;
  job.check_interior = spec->check_interior;
  job.precision = current_precision;
  job.xmin_d = xmin_d;
  job.ymax_d = ymax_d;
  job.xstep_d = xstep_d;
  job.ystep_d = ystep_d;
  job.grid_w = spec->grid_w;
  job.grid_h = spec->grid_h;
  job.tasks = spec->tasks;
  job.task_count = spec->task_count;
  job.cx_table = cx_table;
  job.metric = spec->metric;
  job.completed = completed;
  job.flushed = flushed;
  job.next_task = 0;
  job.cancel = 0;
  job.workers_done = 0;

  launch_render_job (&job);
  rc = wait_render_job (&job);

  if (rc == 0)
    {
      flush_completed_tasks (&job, 1);
      gfxlib_flushwindow ();
    }

  clear_cx_table (cx_table, spec->grid_w);
  free ((void *) completed);
  free (flushed);
  return rc;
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
/* Adaptive preview helpers                                           */
/* ------------------------------------------------------------------ */

static int
preview_results_differ (int a, int b)
{
  if (a < 0 || b < 0)
    return (a < 0) != (b < 0);

  {
    int diff = a - b;

    if (diff < 0)
      diff = -diff;
    return diff > PREVIEW_EDGE_ITER_DIFF;
  }
}

/* Build refinement tasks only for coarse-tile regions that contain a
   colour/iteration transition between neighbouring coarse samples. */
static render_task *
build_refine_tasks (const int *metric, int coarse_grid_w, int coarse_grid_h,
                    int refine_grid_w, int refine_grid_h, int *count_out)
{
  int per_tile = PREVIEW_COARSE_CELLS_PER_TILE;
  int groups_w = (coarse_grid_w + per_tile - 1) / per_tile;
  int groups_h = (coarse_grid_h + per_tile - 1) / per_tile;
  int max_tasks = groups_w * groups_h;
  render_task *tasks = malloc ((size_t) max_tasks * sizeof (*tasks));
  int count = 0;
  int ty, tx;

  if (tasks == NULL)
    return NULL;

  for (ty = 0; ty < groups_h; ty++)
    {
      for (tx = 0; tx < groups_w; tx++)
        {
          int gy0 = ty * per_tile;
          int gx0 = tx * per_tile;
          int gy1 = gy0 + per_tile;
          int gx1 = gx0 + per_tile;
          int gy, gx;
          int is_edge = 0;

          if (gy1 > coarse_grid_h)
            gy1 = coarse_grid_h;
          if (gx1 > coarse_grid_w)
            gx1 = coarse_grid_w;

          for (gy = gy0; gy < gy1 && !is_edge; gy++)
            {
              for (gx = gx0; gx < gx1 && !is_edge; gx++)
                {
                  int m = metric[(size_t) gy * (size_t) coarse_grid_w
                                 + (size_t) gx];

                  if (gx + 1 < coarse_grid_w
                      && preview_results_differ (
                          m, metric[(size_t) gy * (size_t) coarse_grid_w
                                    + (size_t) gx + 1]))
                    is_edge = 1;
                  else if (gx > 0
                           && preview_results_differ (
                               m,
                               metric[(size_t) gy * (size_t) coarse_grid_w
                                      + (size_t) gx - 1]))
                    is_edge = 1;
                  else if (gy + 1 < coarse_grid_h
                           && preview_results_differ (
                               m,
                               metric[(size_t) (gy + 1)
                                          * (size_t) coarse_grid_w
                                      + (size_t) gx]))
                    is_edge = 1;
                  else if (gy > 0
                           && preview_results_differ (
                               m,
                               metric[(size_t) (gy - 1)
                                          * (size_t) coarse_grid_w
                                      + (size_t) gx]))
                    is_edge = 1;
                }
            }

          if (is_edge)
            {
              int rx0 = tx * PREVIEW_REFINE_TILE_CELLS;
              int ry0 = ty * PREVIEW_REFINE_TILE_CELLS;
              int rx1 = rx0 + PREVIEW_REFINE_TILE_CELLS;
              int ry1 = ry0 + PREVIEW_REFINE_TILE_CELLS;

              if (rx1 > refine_grid_w)
                rx1 = refine_grid_w;
              if (ry1 > refine_grid_h)
                ry1 = refine_grid_h;

              if (rx1 > rx0 && ry1 > ry0)
                {
                  tasks[count].gx0 = rx0;
                  tasks[count].gy0 = ry0;
                  tasks[count].gx1 = rx1;
                  tasks[count].gy1 = ry1;
                  count++;
                }
            }
        }
    }

  *count_out = count;
  return tasks;
}

static int
render_preview (int fits_double, int overlaps)
{
  int iter_limit = MAX_ITER;
  int use_double = fits_double;
  int check_interior = use_double && overlaps;
  int coarse_grid_w = (XRES + PREVIEW_COARSE_BLOCK - 1) / PREVIEW_COARSE_BLOCK;
  int coarse_grid_h = (YRES + PREVIEW_COARSE_BLOCK - 1) / PREVIEW_COARSE_BLOCK;
  int refine_grid_w = (XRES + PREVIEW_BLOCK - 1) / PREVIEW_BLOCK;
  int refine_grid_h = (YRES + PREVIEW_BLOCK - 1) / PREVIEW_BLOCK;
  int *coarse_metric = NULL;
  render_task *coarse_tasks = NULL;
  render_task *refine_tasks = NULL;
  int coarse_count = 0;
  int refine_count = 0;
  int rc = 1;
  pass_spec spec;

  frame_valid = 0;

  coarse_metric = calloc ((size_t) coarse_grid_w * (size_t) coarse_grid_h,
                          sizeof (*coarse_metric));
  if (coarse_metric == NULL)
    return 1;

  coarse_tasks = build_grid_tasks (coarse_grid_w, coarse_grid_h,
                                   PREVIEW_COARSE_TILE_CELLS, &coarse_count);
  if (coarse_tasks == NULL)
    goto done;

  spec.block_size = PREVIEW_COARSE_BLOCK;
  spec.iter_limit = iter_limit;
  spec.use_double = use_double;
  spec.check_interior = check_interior;
  spec.grid_w = coarse_grid_w;
  spec.grid_h = coarse_grid_h;
  spec.tasks = coarse_tasks;
  spec.task_count = coarse_count;
  spec.metric = coarse_metric;

  if (run_render_pass (&spec) != 0)
    goto done;

  refine_tasks = build_refine_tasks (coarse_metric, coarse_grid_w,
                                     coarse_grid_h, refine_grid_w,
                                     refine_grid_h, &refine_count);
  if (refine_tasks == NULL)
    goto done;

  if (refine_count > 0)
    {
      spec.block_size = PREVIEW_BLOCK;
      spec.iter_limit = iter_limit;
      spec.use_double = use_double;
      spec.check_interior = check_interior;
      spec.grid_w = refine_grid_w;
      spec.grid_h = refine_grid_h;
      spec.tasks = refine_tasks;
      spec.task_count = refine_count;
      spec.metric = NULL;

      if (run_render_pass (&spec) != 0)
        goto done;
    }

  gfxlib_flushwindow ();
  rc = 0;

done:
  free (refine_tasks);
  free (coarse_tasks);
  free (coarse_metric);
  return rc;
}

static int
render_final (int fits_double, int overlaps)
{
  render_task *tasks;
  int task_count = 0;
  pass_spec spec;
  int rc;

  tasks = build_grid_tasks (XRES, YRES, FINAL_TILE_CELLS, &task_count);
  if (tasks == NULL)
    return 1;

  spec.block_size = 1;
  spec.iter_limit = MAX_ITER;
  spec.use_double = 0;
  spec.check_interior = fits_double && overlaps;
  spec.grid_w = XRES;
  spec.grid_h = YRES;
  spec.tasks = tasks;
  spec.task_count = task_count;
  spec.metric = NULL;

  rc = run_render_pass (&spec);
  free (tasks);
  if (rc != 0)
    return rc;

  gfxlib_flushwindow ();
  frame_valid = 1;
  return 0;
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
  int fits_double = coordinates_fit_double ();
  int overlaps = view_overlaps_interior_bbox ();

  if (preview)
    return render_preview (fits_double, overlaps);
  return render_final (fits_double, overlaps);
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
                 | ((unsigned int) RGB[i][1] << 8) | (unsigned int) RGB[i][2];

  count = (size_t) XRES * (size_t) YRES;
  for (i = 0; i < count; i++)
    {
      unsigned short index = index_buffer[i];

      frame_buffer[i] = (index < PAL_RES) ? palette[index] : BLACK_COLOR;
    }

  gfxlib_blit_rgb (0, 0, XRES, YRES, frame_buffer, XRES);
  gfxlib_flushwindow ();
  return 0;
}
