# M_Mandelbrot

M_Mandelbrot is an interactive Mandelbrot-set explorer for Windows 11. It
renders a fixed 3000 × 2000 image using arbitrary-precision MPFR arithmetic,
lets you zoom around any point or into screen quadrants, adjust the iteration
limit while the program is running, and regenerate the colour palette without
recalculating the image. A fast double-precision adaptive preview gives quick
visual feedback, while the final image is always computed at full resolution
with MPFR.

The program is written in C and uses a small Win32/GDI graphics backend
(`gfxlib_win11.c` / `gfxlib_win11.h`), the same interface used by the
M_GraphiX project.

## Table of contents

- [Summary](#summary)
- [Requirements](#requirements)
- [Building](#building)
- [Architecture](#architecture)
- [User manual](#user-manual)
  - [Starting the program](#starting-the-program)
  - [Command-line options](#command-line-options)
  - [Mouse and window controls](#mouse-and-window-controls)
  - [Keyboard controls](#keyboard-controls)
  - [Statistics and progress](#statistics-and-progress)
  - [Saved parameter files](#saved-parameter-files)
  - [Deep zooms and precision](#deep-zooms-and-precision)
- [Project layout](#project-layout)
- [License](#license)
- [AI-assisted development disclaimer](#ai-assisted-development-disclaimer)

## Summary

- Interactive Mandelbrot-set viewer with a native Win32 window.
- Arbitrary-precision coordinates and iteration arithmetic using MPFR/GMP.
- Automatic precision growth as the zoom deepens; no fixed zoom limit.
- Fast two-level adaptive preview with a double-precision fast path and an
  MPFR fallback.
- Exact, bit-for-bit reproducible final rendering at full resolution.
- Multi-threaded rendering through a persistent Win32 worker pool using
  dynamically claimed tiles.
- Prompt cancellation: clicking or pressing a key during a render cancels it
  and starts a new preview/final render immediately.
- Random colour palette generation and instant redraw from cached palette
  indices.
- Save and reload the complete view, precision, iteration count, and palette.
- Portable parameter file format with enough decimal digits to round-trip the
  MPFR values at the saved precision.

## Requirements

- Windows 11 (the backend uses Win32/GDI and calls `SetProcessDPIAware`).
- A C compiler, such as the MinGW-w64 GCC toolchain from MSYS2.
- MPFR and GMP, including headers and static libraries (`libmpfr.a` and
  `libgmp.a`). The supplied build files default to
  `D:/Apps/msys64/mingw64`.
- Optional: GNAT/Alire (`alr`) or `gprbuild` if you prefer the supplied GNAT
  project file instead of the Makefile or a direct GCC command.

Linking requires the standard Windows libraries `gdi32`, `user32`,
`kernel32`, and `m`.

## Building

### With Alire (recommended when available)

From the repository root:

```sh
alr build --release
# or, for a development build:
alr build
```

The executable is written to `bin/M_Mandelbrot.exe`.

The project file looks for MPFR/GMP under `D:/Apps/msys64/mingw64`. Override
that location with the `MPFR_PREFIX` external variable:

```sh
alr build --release -- -XMPFR_PREFIX=C:/path/to/mingw64
```

### With gprbuild

```sh
gprbuild -P m_mandelbrot.gpr -XMPFR_PREFIX=D:/Apps/msys64/mingw64
```

### With MinGW-w64 / MSYS2 Make

From an MSYS2 MinGW shell:

```sh
cd src
make
# or:
make MPFR_PREFIX=C:/path/to/mingw64
```

The Makefile writes `../bin/M_Mandelbrot.exe`.

### Direct GCC command

From the `src` directory:

```sh
gcc -O3 -Wall -I D:/Apps/msys64/mingw64/include \
    -o ../bin/M_Mandelbrot.exe main.c app_config.c coordinates.c \
    palette.c timing.c console.c mandelbrot.c params_file.c gfxlib_win11.c \
    D:/Apps/msys64/mingw64/lib/libmpfr.a \
    D:/Apps/msys64/mingw64/lib/libgmp.a \
    -lgdi32 -luser32 -lkernel32 -lm
```

Create `bin/` first if it does not exist.

## Architecture

M_Mandelbrot is a single-process C program organized into a small main/event
loop, a renderer, a coordinate model, and a graphics backend.

### Main flow

`src/main.c` parses the command line, initializes the MPFR coordinate system
and the renderer/worker pool, opens the 3000 × 2000 window, and prints the
in-program manual. The event loop then renders a preview pass followed by the
exact final pass. While waiting for rendering to finish, completed tiles are
copied to the window as they become available, and input is monitored so the
user can interrupt a slow pass at any time.

The console prints the current coordinates, ranges, MPFR precision,
`MAX_ITER`, thread count, and the elapsed time of the final pass.

### Rendering pipeline

`src/mandelbrot.c` is the rendering engine:

- **Persistent worker pool.** `MAX_THREADS` Win32 threads are created once
  during initialization and reused for every render. Workers claim tiles from
  a shared atomic queue (`InterlockedIncrement` on `next_task`), so faster
  threads automatically take more work. There is no per-frame thread creation.
- **Framebuffer and index cache.** The renderer owns a 3000 × 2000 `uint32_t`
  RGB frame buffer plus a parallel `uint16_t` palette-index buffer. Keeping
  the palette indices allows the image to be recoloured later without
  repeating any Mandelbrot iterations.
- **Adaptive two-level preview.** A preview pass first renders coarse 16 × 16
  pixel blocks using the current `MAX_ITER`, so preview colours and black
  regions match the final render. It records an iteration/escape metric for
  every block. A second pass refines only regions containing colour or
  iteration transitions down to 8 × 8 pixel blocks; flat interior and
  exterior areas remain coarse. When the coordinate range fits safely in
  double precision, the preview uses a fast `double` escape-time path;
  otherwise it falls back to MPFR. Quick cardioid and period-2 bulb tests
  classify interior points without iterating them.
- **Exact final rendering.** The final pass always renders every pixel at
  full resolution with MPFR arithmetic and the full `MAX_ITER`. It divides the
  image into 32 × 32 pixel tiles distributed dynamically across the worker
  pool. Tile assignment affects only scheduling, not the arithmetic,
  rounding, coordinates, iteration counts, or colour mapping, so the final
  image is bit-for-bit identical to a sequential full-resolution MPFR render.
- **Progressive display and cancellation.** The main thread waits for workers
  while periodically copying completed tiles into the window back buffer
  through `gfxlib_blit_rgb()`. If the window closes or an input event arrives,
  a cancellation flag stops the workers; the interrupted render is drained
  and the event is handled before a new pass begins.

### Coordinates and precision

`src/coordinates.c` stores `Xmin`, `Xmax`, `Ymin`, `Ymax`, `Xrange`, `Yrange`,
and the per-pixel steps `xstep` and `ystep` as MPFR values. The initial
precision is 128 bits (`MIN_PRECISION`), with 64 guard bits below the pixel
spacing. After every zoom, `update_precision()` inspects the exponent of the
pixel step and raises the precision of all view variables when the zoom depth
requires it. Precision never decreases during a session.

`zoom_at_click()` zooms by a factor of two around the clicked pixel;
`zoom_quadrant()` zooms by two into one quadrant or the centre of the current
view.

### Graphics backend

`src/gfxlib_win11.c` implements the drawing and input API on Win32/GDI:

- Drawing goes to an off-screen 32-bpp DIB section (the equivalent of the
  X11 backing store). The DIB is blitted to the window on
  `gfxlib_flushwindow()` and on `WM_PAINT`.
- Coordinates use client-area pixels with the origin at the upper left.
- `gfxlib_blit_rgb()` copies a packed RGB image block into the back buffer and
  accepts a `source_stride` in pixels, allowing arbitrary sub-rectangles of
  the full frame buffer to be blitted directly.
- `gfxlib_window_open()` reports whether the window still exists so the main
  loop can exit cleanly when the user clicks the close button.
- Mouse clicks and key presses are returned as event codes; the mouse
  coordinates are exposed through `x_click`/`y_click`.

### Palette, parameters, and timing

- `src/palette.c` generates the 256-entry colour palette. The runtime `r`
  command uses the `initialize_palette_random_03()` generator, which creates
  a random starting colour and walks through nearby colours.
- `src/params_file.c` writes and reads the line-oriented parameter file,
  including image dimensions, view coordinates, options, precision, palette,
  and iteration count. Values are printed with enough significant decimal
  digits to round-trip at the saved precision.
- `src/console.c` prints the manual and iteration statistics.
- `src/timing.c` uses `QueryPerformanceCounter`/`QueryPerformanceFrequency`
  for high-resolution elapsed-time measurements.

## User manual

### Starting the program

Run `bin/M_Mandelbrot.exe` from a console or terminal so the printed manual,
iteration statistics, and elapsed times are visible. The application opens a
3000 × 2000 window titled `M_Mandelbrot`.

When started without a parameter file, the program initializes the default
Mandelbrot view and generates a random colour palette. It then renders a fast
adaptive preview, prints the statistics, and renders the exact final image.
The console remains usable alongside the graphics window.

### Command-line options

```text
M_Mandelbrot.exe [--iterations <integer>] [--threads <integer>]
                 [--paramfile [<filename>]]
```

- `--iterations <n>` — starting maximum iteration count (`MAX_ITER`).
  Default: `100`. Must be a positive integer.
- `--threads <n>` — number of rendering worker threads. Default: `4`.
  Must be between `1` and `2000` (`MAX_THREADS_LIMIT`, equal to the image
  height).
- `--paramfile [<filename>]` — load a parameter file previously saved with
  the `s` key.
  - If no filename is supplied, `param.txt` is tried first. If that file does
    not exist, `params.txt` is tried as a fallback.
  - If the filename has no extension, `.txt` is appended (for example,
    `myzoom` becomes `myzoom.txt`). A dot in a directory name does not count
    as an extension.
  - The form `--paramfile=<filename>` is also accepted.
- `--help`, `-h` — print the usage summary and exit.

Examples:

```sh
M_Mandelbrot.exe --iterations 400 --threads 8
M_Mandelbrot.exe --paramfile
M_Mandelbrot.exe --paramfile myzoom
M_Mandelbrot.exe --paramfile=myzoom
```

If a parameter file is loaded, its saved view, precision, iteration count,
and palette are restored. If `--iterations` was also given, the value stored
in the parameter file takes precedence.

Starting from `bin/` with `params.txt` in the current working directory, the
default `--paramfile` lookup finds `params.txt` via the fallback. Use an
explicit path or filename to load a different file.

### Mouse and window controls

- **Left mouse button** — zoom in by a factor of 2, centring the clicked
  location in the new view.
- **Right mouse button** — zoom out by a factor of 2, centring the clicked
  location in the new view.
- **Window close button** — exits the program cleanly. The main loop checks
  `gfxlib_window_open()` and stops even if a render is in progress.

A click or key press made while a render is running cancels that render.
Depending on the command, the program either restarts rendering with the new
parameters or redraws from cache.

### Keyboard controls

Keep the graphics window focused (or click it) so key presses reach the
application.

| Key | Action |
| --- | --- |
| `1` | Zoom by 2 into the upper-right quadrant. |
| `2` | Zoom by 2 into the upper-left quadrant. |
| `3` | Zoom by 2 into the lower-left quadrant. |
| `4` | Zoom by 2 into the lower-right quadrant. |
| `c` | Zoom by 2 into the centre quadrant. |
| `d` | Double `MAX_ITER` and restart rendering. |
| `h` | Halve `MAX_ITER` (integer division) and restart rendering. |
| `+` | Add 100 to `MAX_ITER` and restart rendering. |
| `-` | Subtract 100 from `MAX_ITER`, clamped to a minimum of 100, and restart rendering. |
| `i` | Re-render the current view with the current parameters. |
| `r` | Generate a new random palette and redraw the current image. |
| `m` | Print the manual to the console. |
| `s` | Save the current parameters and palette to `params.txt` in the working directory. |
| `q` | Quit the program and close the window. |

Notes:

- `r` uses the cached palette-index buffer when a complete final image is
  available, so the redraw is effectively instantaneous and does not repeat
  any Mandelbrot iterations. If the image is incomplete (for example, `r` was
  pressed during an interrupted render), the program restarts rendering with
  the new palette.
- `d`, `h`, `+`, `-`, quadrant zooms, and mouse zooms change the view or
  iteration limit and restart with a new preview/final pass.
- `s` always writes the current state, including any palette randomized with
  `r`, to `params.txt` in the current directory. If the file cannot be
  written, an error message is printed.

### Statistics and progress

After the preview pass, the program prints:

```text
ITERATION STATS
---------------
Xmin = ..., Xmax = ...
Ymin = ..., Ymax = ...
Xrange = ..., Yrange = ...
precision = ... bits
MAX_ITER = ...
NUMBER OF THREADS = ...
```

After the final pass completes without interruption, it prints the elapsed
time in seconds with microsecond resolution. If the final pass is cancelled,
the elapsed-time line is omitted and a new render starts after the event is
handled. Console messages include `EVENT = <code>` for each handled input and
messages describing zoom, iteration-limit, palette, save, and re-iteration
actions.

### Saved parameter files

Pressing `s` writes `params.txt` in the current working directory. The file is
plain text, line-oriented, and contains comment lines beginning with `#`:

```text
# M_Mandelbrot parameters
version 1
xres 3000
yres 2000
Xmin ...
Xmax ...
Ymin ...
Ymax ...
Xrange ...
Yrange ...
precision 128
max_iter 200
palette_res 256
palette
0 0 0
...
```

- `xres` and `yres` record the image dimensions. The current program always
  uses 3000 × 2000; loading a file saved for other dimensions prints a warning
  and uses the fixed current size.
- `Xmin`, `Xmax`, `Ymin`, `Ymax`, `Xrange`, and `Yrange` are stored as MPFR
  decimal values with enough significant digits to round-trip at the saved
  precision.
- `precision` is the MPFR precision in bits.
- `max_iter` restores `MAX_ITER`.
- `palette_res` must be `256`; the following `palette` section contains 256
  lines of `r g b` values in the range 0–255.
- Unknown fields are skipped by the reader. Loading fails with an error if
  any required coordinate, iteration, or palette field is missing or
  unreadable.

A file written with `s` can be loaded with `--paramfile` to reproduce the
same view, iteration limit, precision, and palette later.

### Deep zooms and precision

Because coordinates are stored in MPFR, zoom depth is not limited by the
53-bit double-precision mantissa. The displayed MPFR precision starts at
128 bits and is raised automatically as the pixel spacing shrinks. Precision
is never lowered during a session. Deep zooms therefore become progressively
slower: the precision, and thus the cost of every MPFR operation, grows with
depth, and the maximum iteration count should also be increased as the zoom
deepens. The preview pass remains fast through its adaptive block sizes and
optional double-precision path, while the final pass always uses exact MPFR
arithmetic.

## Project layout

| Path | Purpose |
| --- | --- |
| `src/main.c` | Command-line parsing, startup, event loop, command dispatch. |
| `src/app_config.c`, `src/app_config.h` | Fixed image dimensions, defaults, runtime settings, command codes. |
| `src/coordinates.c`, `src/coordinates.h` | MPFR view coordinates, automatic precision, zoom operations. |
| `src/mandelbrot.c`, `src/mandelbrot.h` | Preview/final renderers, tile scheduler, worker pool, framebuffers. |
| `src/palette.c`, `src/palette.h` | Colour palette generators. |
| `src/params_file.c`, `src/params_file.h` | Parameter file reader and writer. |
| `src/console.c`, `src/console.h` | Console manual and iteration statistics. |
| `src/timing.c`, `src/timing.h` | High-resolution Win32 timing. |
| `src/gfxlib_win11.c`, `src/gfxlib_win11.h` | Win32/GDI graphics, events, and window backend. |
| `src/Makefile` | MinGW-w64/MSYS2 build. |
| `m_mandelbrot.gpr`, `config/`, `alire.toml` | GNAT/Alire project and configuration. |
| `bin/` | Built executable and sample `params.txt`. |
| `src/backup/` | Preserved historical Linux/X11/pthread sources; no longer maintained. |

## License

M_Mandelbrot is free software licensed under the GNU General Public License
version 3 or (at your option) any later version (`GPL-3.0-or-later`). You may
use, study, share, fork, and modify the code under those terms. See
[`LICENSE.md`](LICENSE.md) for the complete license text.

## AI-assisted development disclaimer

Part of this code has been generated or modified through AI-assisted software
development using OpenCode and the DeepSeek V4.1 Flash 1214 Free model.
The resulting changes were reviewed, built, and tested, but no warranty is
made regarding their completeness or fitness for any particular purpose.
