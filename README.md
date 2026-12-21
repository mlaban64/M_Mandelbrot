# M_Mandelbrot — Windows port

This is the Windows port of the original Linux/X11/pthreads version of
M_Mandelbrot.  The graphics layer is the same Win32/GDI implementation
used by the M_GraphiX library (`gfxlib_win11.c` / `gfxlib_win11.h`).

## Recent changes

* **Interactive iteration controls:** added `+` and `-` to add or subtract
  100 from `MAX_ITER` (clamped to a minimum of 100) and restart rendering.
* **Palette randomization without recalculation:** pressing `r` generates a
  new random palette and redraws the cached image from stored palette indices.
* **Faster preview and final rendering:** added a persistent Win32 worker
  pool, direct framebuffer blitting, event-cancellable passes, cardioid and
  period-2 bulb interior tests, and a double-precision preview fast path.
* **Exact tiled final rendering:** the MPFR final pass now distributes 32×32
  pixel tiles dynamically across the worker pool while preserving the exact
  arithmetic and final image.
* **Adaptive multi-level preview:** previews now start at 16×16 blocks and
  refine only tiles with colour/iteration transitions down to 8×8 blocks.
* **Stride-aware tile blits:** `gfxlib_blit_rgb()` now takes a source row
  stride so sub-rectangles of the full frame buffer blit correctly.

## What changed

* **Graphics:** Xlib (`gfxlib.c`) replaced by `gfxlib_win11.c`, which draws
  into an off-screen 32-bpp DIB and blits it to a native Win32 window.
  `gfxlib_blit_rgb()` was added so rendered image blocks can be copied
  directly into the back buffer without per-pixel drawing calls; it accepts
  the source row stride so sub-rectangles of the full frame buffer can be
  blitted directly.
* **Threads:** `pthread_create` / `pthread_join` replaced by a persistent
  Win32 worker thread pool.  Workers claim tiles from a shared atomic queue,
  write into a private framebuffer, and can be cancelled promptly when a new
  input event arrives.  The main thread copies completed tiles to the window
  as they finish, so progress is visible before a whole pass has completed.
* **Timing:** `gettimeofday` replaced by `QueryPerformanceCounter`.
* **Worker rows fixed:** the previous threaded version passed `Py = iy` for
  all four threads, so every thread drew the same row.  Each thread now
  draws its own tile.
* **Exact tiled final rendering:** the final MPFR pass is split into 32×32
  pixel tiles traded through the shared queue for better load balancing near
  the fractal boundary.  Tile scheduling changes only which worker computes
  a pixel, not the arithmetic, rounding, coordinates, iteration count or
  colour mapping, so the final image is bit-for-bit unchanged.  Completed
  tiles are copied to the window while rendering continues.
* **Adaptive multi-level preview:** each image is first rendered as a very
  coarse 16×16 block preview with an iteration cap of 200.  A second preview
  pass then refines only coarse tiles containing colour/iteration transitions
  down to 8×8 blocks; flat interior and exterior regions stay at 16×16.  When
  the view fits safely in double precision, the preview uses a fast
  double-precision escape-time path; otherwise it falls back to MPFR.  The
  final image is always rendered at full resolution with the full `MAX_ITER`
  and MPFR arithmetic.
* **Interior tests:** the preview and final paths use fast main-cardioid and
  period-2 bulb tests to colour interior points black without iterating
  them.
* **Cached image / palette redraw:** the renderer stores a per-pixel palette
  index alongside the RGB frame buffer.  Pressing `r` generates a new random
  palette and redraws the cached image directly, without recalculating any
  Mandelbrot iterations.
* **Iteration controls:** the interactive commands `d`, `h`, `+` and `-`
  double, halve, add 100 to, or subtract 100 from `MAX_ITER` and restart the
  render.  `MAX_ITER` is clamped to a minimum of 100 when subtracting.
* **Window close:** `gfxlib_window_open()` was added so that clicking the
  window's close button exits the program instead of leaving the main loop
  spinning.
* The original Linux sources are preserved under
  `src/backup/linux_threaded/`.

## Build

### With the GNAT project file (recommended if gprbuild is available)

```sh
alr build --release
# or: alr build            (development profile)
```

The executable is written to `bin/M_Mandelbrot.exe`.

The coordinate arithmetic uses MPFR and GMP.  The project file looks for
their static libraries in `D:/Apps/msys64/mingw64`; override that with:

```sh
alr build --release -- -XMPFR_PREFIX=C:/path/to/mingw64
```

### With MinGW-w64 / MSYS2

From an MSYS2 MinGW shell:

```sh
cd src
make
# or: make MPFR_PREFIX=C:/path/to/mingw64
```

Or directly:

```sh
gcc -O3 -Wall -I D:/Apps/msys64/mingw64/include \
    -o M_Mandelbrot.exe main.c app_config.c coordinates.c palette.c \
    timing.c console.c mandelbrot.c params_file.c gfxlib_win11.c \
    D:/Apps/msys64/mingw64/lib/libmpfr.a \
    D:/Apps/msys64/mingw64/lib/libgmp.a \
    -lgdi32 -luser32 -lkernel32 -lm
```

The executable is written to `bin/M_Mandelbrot.exe` (the Makefile lives in
`src/`, so it writes to `../bin/M_Mandelbrot.exe`).

## Command-line options

```text
M_Mandelbrot.exe [--iterations <integer>] [--threads <integer>]
                 [--paramfile [<filename>]]
```

* `--iterations <n>` — starting maximum iteration count (default `100`)
* `--threads <n>` — number of worker threads (default `4`, maximum `2000`)
* `--paramfile [<filename>]` — load a parameter file saved with the `s` key.
  If no filename is given, `param.txt` is used.  If the name has no extension,
  `.txt` is appended.
* `--help` — print the usage summary

For example:

```sh
M_Mandelbrot.exe --iterations 400 --threads 8
M_Mandelbrot.exe --paramfile
M_Mandelbrot.exe --paramfile myzoom
```

`--iterations` sets the initial `MAX_ITER`; the `d`, `h`, `+` and `-` keys
change it at runtime.  Loading a parameter file restores the saved view,
precision, iteration count and palette instead of generating a new palette.
When `--paramfile` is used without a filename, `param.txt` is tried first; if
it does not exist, the save default `params.txt` is tried as a convenience.

## Run

Start `bin/M_Mandelbrot.exe` from a console/terminal so the iteration statistics
and the manual are visible.  The window title is `M_Mandelbrot`.

Controls:

* left mouse button — zoom in by 2 around the clicked point
* right mouse button — zoom out by 2 around the clicked point
* `1` `2` `3` `4` — zoom into the upper-right, upper-left, lower-left and
  lower-right quadrants
* `c` — zoom into the centre quadrant
* `d` / `h` — double / halve the maximum iteration count
* `+` / `-` — add / subtract 100 to/from the maximum iteration count
  (`-` stops at a minimum of 100)
* `i` — re-render with the current parameters
* `r` — generate a new random colour palette and redraw the current image
  from the cached per-pixel palette indices without recalculating it
* `m` — print the manual
* `s` — save the current parameters and palette to `params.txt`
* `q` — quit

Pressing a zoom, iteration or re-iterate command while a render is in
progress cancels that render and immediately starts a new preview/final pass.
The `r` command normally redraws the already completed image instantly; if it
is pressed while a render is still incomplete, the interrupted render restarts
with the new palette.

## Saved parameter file

Pressing `s` writes `params.txt` in the current working directory.  It is a
plain-text, line-oriented file containing:

* image dimensions (`xres`, `yres`)
* the view (`Xmin`, `Xmax`, `Ymin`, `Ymax`, `Xrange`, `Yrange`)
* the MPFR `precision` in bits
* `max_iter`
* `palette_res` followed by 256 `r g b` palette entries

The MPFR values are written with enough significant digits to round-trip at the
saved precision, so the file contains everything needed to regenerate the same
image later.  The saved palette reflects any palette randomized with `r`.

The iteration statistics show the current MPFR precision.  It starts at 128
bits and is raised automatically as the pixel spacing shrinks, so there is no
fixed zoom limit.  Deep zooms are slower: the precision (and therefore the
arithmetic cost) grows with the zoom depth, and the maximum iteration count
should be increased as well.

## AI-assisted development disclaimer

Part of this code has been generated or modified through AI-assisted software
development using OpenCode and the DeepSeek V4.1 Flash 1214 Free model.
The resulting changes were reviewed, built, and tested, but no warranty is
made regarding their completeness or fitness for any particular purpose.
