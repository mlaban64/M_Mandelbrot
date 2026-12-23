# Changelog

All notable changes to M_Mandelbrot are documented in this file. The project
follows the GPL-3.0-or-later license model; see `LICENSE.md` for details.

## [Unreleased] — 2026-12-23

### Added

- **Windows port.** The program now targets Windows 11 with a native Win32/GDI
  graphics backend (`gfxlib_win11.c` / `gfxlib_win11.h`) in place of the
  original X11 backend. Rendering uses an off-screen 32-bpp DIB section and a
  worker pool based on Win32 threads instead of Xlib and pthreads. Timing uses
  `QueryPerformanceCounter` instead of `gettimeofday`.
- **Interactive iteration controls.** Added `+` and `-` to add or subtract 100
  from `MAX_ITER` (clamped to a minimum of 100), and `d`/`h` to double or
  halve the iteration count. All restart rendering with the new setting.
- **Palette randomization with cached redraw.** Pressing `r` generates a new
  random palette and redraws the completed image from cached per-pixel palette
  indices, without recalculating Mandelbrot iterations.
- **Exact tiled final rendering.** The exact MPFR final pass distributes
  32 × 32 pixel tiles dynamically across the persistent worker pool. Tile
  scheduling changes only which worker computes a pixel, so the final image is
  bit-for-bit unchanged.
- **Progressive tile display and cancellation.** Completed tiles are copied
  directly into the window while rendering continues. Incoming mouse or
  keyboard input and window-close events cancel the active pass promptly.
- **Adaptive two-level preview.** Previews first render coarse 16 × 16 pixel
  blocks using the current `MAX_ITER`, then refine only tiles that contain
  colour or iteration transitions down to 8 × 8 pixel blocks. Flat interior
  and exterior regions stay coarse. A double-precision fast path is used when
  the view fits safely in double precision, with an MPFR fallback otherwise.
- **Fast interior tests.** Cardioid and period-2 bulb interior tests avoid
  iterating known interior points.
- **Parameter persistence.** The `s` command saves the view, precision,
  iteration count, image dimensions, and palette to `params.txt`;
  `--paramfile` loads such a file, restoring the saved state.
- **Command-line options.** Added `--iterations`, `--threads`, `--paramfile`,
  and `--help`.
- **Automatic MPFR precision growth.** Precision starts at 128 bits and is
  raised automatically as the pixel spacing shrinks, with no fixed zoom limit.
- **Documentation.** Added `README.md`, `LICENSE.md`, and this `CHANGELOG.md`.

### Changed

- **Threading.** Replaced the original pthread worker model with a persistent
  Win32 worker pool. Workers claim tiles from a shared atomic queue and write
  into a private framebuffer.
- **Graphics blitting.** `gfxlib_blit_rgb()` copies packed RGB blocks directly
  into the back buffer and accepts a source row stride, allowing
  sub-rectangles of the full frame buffer to be blitted correctly.
- **Window handling.** Added `gfxlib_window_open()` so clicking the window's
  close button exits the program cleanly, including during rendering.
- **Project configuration.** Added the GNAT/Alire project files and the
  Makefile build, targeting Windows with the MPFR/GMP libraries from MSYS2.

### Fixed

- **Preview iteration consistency.** The preview pass now uses the current
  `MAX_ITER` instead of a hard-coded 200-iteration cap. Increasing the
  iteration count no longer leaves high-iteration regions black in the
  preview while the final image colours them, keeping previews in sync with
  the rendered image near the Mandelbrot-set border.
- Corrected tiled blits to pass the framebuffer row stride, fixing sub-tile and
  sub-rectangle copies.
- Corrected worker rendering so each worker computes its own tile rather than
  all workers drawing the same row.

### Unmaintained / Preserved

- **The Linux/X11/pthread version is no longer maintained.** The original
  Linux sources remain available under `src/backup/linux_threaded/` for
  reference, but all current development and support target Windows.
