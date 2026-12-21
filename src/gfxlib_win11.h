#ifndef GFXLIB_WIN11_H
#define GFXLIB_WIN11_H

/*
 * gfxlib_win11.h
 *
 * Windows 11 port of the X11-based gfxlib interface (gfxlib.h).
 *
 * The function names and signatures are identical to the original X11
 * version, so the Ada bindings in m_graphix.ads (imported as
 * gfxlib_openwindow, gfxlib_setpixel, ...) do not have to change.
 *
 * Implementation notes:
 *   - Drawing goes into an off-screen 32 bpp DIB section (the equivalent
 *     of the X11 backing store) and is blitted to the window on
 *     gfxlib_flushwindow() and on WM_PAINT.
 *   - Coordinates are client-area pixels with the origin in the upper
 *     left corner, exactly like X11.
 *   - gfxlib_drawstring()/gfxlib_drawtext() take the y coordinate as the
 *     text baseline, exactly like XDrawString().
 *
 * Link the final executable with gdi32 (and user32); the library itself
 * only uses Kernel32/User32/Gdi32 entry points.
 */

#ifdef __cplusplus
extern "C"
{
#endif

/* Opens the window */
void gfxlib_openwindow (int width, int height, char *title);

/* Close the window */
void gfxlib_closewindow (void);

/* Set a pixel at (x,y) */
void gfxlib_setpixel (int x, int y);

/* Copy a packed 32-bit image block into the back buffer at (x,y).
   The pixel format is the DIB layout: low byte blue, then green, red,
   and the high byte ignored (0xFFRRGGBB as a 32-bit value).  source_stride
   is the distance in pixels between consecutive rows of pixels. */
void gfxlib_blit_rgb (int x, int y, int width, int height,
                      const unsigned int *pixels, int source_stride);

/* Draw a line in the current foreground color */
void gfxlib_drawline (int x1, int y1, int x2, int y2);

/* Draw a string in the current foreground color; y is the baseline */
void gfxlib_drawstring (int x, int y, char *string);

/* Draw a string in white (kept for compatibility with the X11 version) */
void gfxlib_drawtext (int x, int y, char *string);

/* Change the current drawing color. */
void gfxlib_setcolor (int red, int green, int blue);

/* Change the current background color. */
void gfxlib_setbackcolor (int red, int green, int blue);

/* Clear the graphics window to the clear-window color. */
void gfxlib_clearwindow (void);

/* Change the color used by gfxlib_clearwindow(). */
void gfxlib_setclearwindow_color (int red, int green, int blue);

/* Wait for the user to press a key or mouse button. */
char gfxlib_waitforevent (void);

/* Check to see if an event is waiting. */
int gfxlib_checkevent_waiting (void);

/* Returns 1 while the window exists and 0 after it has been closed (either
   by gfxlib_closewindow() or by the user clicking the close button). */
int gfxlib_window_open (void);

/* Flush all previous output to the window. */
void gfxlib_flushwindow (void);

#ifdef __cplusplus
}
#endif

#endif /* GFXLIB_WIN11_H */
