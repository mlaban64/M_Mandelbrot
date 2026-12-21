/*
 * gfxlib_win11.c
 *
 * Windows 11 (Win32/GDI) implementation of the gfxlib interface that was
 * originally written for X11.  The public function names and signatures
 * are unchanged, so the Ada bindings in m_graphix.ads keep working as-is.
 *
 * How it works
 * ------------
 * The X11 version relies on the X server's backing store: all drawing is
 * sent to the server and stays on screen until it is overdrawn.  Windows
 * does not keep window contents for us, so every drawing primitive here
 * renders into an off-screen 32 bpp DIB section (the back buffer) and
 * gfxlib_flushwindow() copies the modified rectangle to the window.  The
 * window procedure also repaints from the back buffer on WM_PAINT, so the
 * picture survives covering/uncovering, moving and minimizing.
 *
 * Events
 * ------
 * - Key presses are taken from WM_CHAR/WM_SYSCHAR, so the returned value is
 *   the character that was typed (Escape = 27, Return = 13, Backspace = 8,
 *   Tab = 9, ...).  Keys that do not generate a character (arrows, Home,
 *   End, PgUp, PgDn, Insert, Delete, F1..F12) are reported as character 0
 *   so that gfxlib_waitforevent() never blocks on them.  Modifier keys
 *   (Shift, Ctrl, Alt) alone do not generate an event.
 * - Mouse button presses are reported using the X11 numbering:
 *   1 = left, 2 = middle, 3 = right.  The client coordinates are stored in
 *   the x_click / y_click / button_click variables exported by the Ada
 *   package M_GraphiX.
 * - Clicking the window's close button destroys the window; subsequent
 *   drawing calls become no-ops and gfxlib_waitforevent() /
 *   gfxlib_checkevent_waiting() report "no event" (0).
 *
 * Build notes
 * -----------
 * Compile as C (MSVC, MinGW-w64, or the C compiler used by GNAT) and link
 * the final program with gdi32, e.g. add "-lgdi32" to the linker switches
 * of the GNAT project.  Only Kernel32, User32 and Gdi32 are used, so the
 * program runs on Windows 11 without any additional runtime.
 */

#if !defined(_WIN32)
#error "gfxlib_win11.c can only be compiled for Windows."
#endif

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#ifndef NOMINMAX
#define NOMINMAX
#endif

/* Declare the Windows 7+ API surface (SetProcessDPIAware); everything
   used here is present on Windows 11. */
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif

#include <windows.h>
#include <windowsx.h>           /* GET_X_LPARAM / GET_Y_LPARAM */

#include "gfxlib_win11.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Mouse state exported (pragma Export) by the Ada package M_GraphiX. */
extern int x_click, y_click, button_click;

#define GFXLIB_CLASS_NAME "GfxLibWin11Window"

/* ---------------------------------------------------------------- */
/* Global state                                                     */
/* ---------------------------------------------------------------- */

static HWND      gfxlib_hwnd        = NULL;     /* the window            */
static HDC       gfxlib_window_dc   = NULL;     /* cached window DC      */
static HDC       gfxlib_memdc       = NULL;     /* back buffer DC        */
static HBITMAP   gfxlib_bitmap      = NULL;     /* back buffer bitmap    */
static HBITMAP   gfxlib_old_bitmap  = NULL;     /* bitmap to restore     */
static unsigned char *gfxlib_pixels = NULL;     /* DIB bits, top-down    */

static int       gfxlib_width       = 0;
static int       gfxlib_height      = 0;
static int       gfxlib_ready       = 0;

static COLORREF  gfxlib_fg          = RGB (255, 255, 255);
static COLORREF  gfxlib_bk          = RGB (0, 0, 0);
static COLORREF  gfxlib_clear_color = RGB (0, 0, 0);

static HPEN      gfxlib_pen         = NULL;
static COLORREF  gfxlib_pen_color    = 0xFFFFFFFF; /* color of gfxlib_pen  */
static HFONT     gfxlib_font        = NULL;

/* Invalidated/never-painted area tracking.  Inclusive pixel coordinates. */
static int       gfxlib_dirty_valid = 0;
static int       gfxlib_dirty_x0    = 0;
static int       gfxlib_dirty_y0    = 0;
static int       gfxlib_dirty_x1    = 0;
static int       gfxlib_dirty_y1    = 0;

/* Event that has been taken off the Windows message queue but not yet
   consumed by gfxlib_waitforevent().  This reproduces the XPutBackEvent
   behaviour of the original gfxlib_checkevent_waiting(). */
static int       gfxlib_pending_type   = 0;     /* 0 none, 1 key, 2 mouse */
static char      gfxlib_pending_char   = 0;
static int       gfxlib_pending_x      = 0;
static int       gfxlib_pending_y      = 0;
static int       gfxlib_pending_button = 0;

/* Set when the window is gone or a WM_QUIT was seen, so that the event
   waiting loop can terminate instead of spinning. */
static int       gfxlib_closed      = 0;

/* gfxlib_flushwindow() is called after every pixel; only pump messages a
   few times per second so that drawing stays fast. */
static DWORD     gfxlib_last_pump   = 0;

/* ---------------------------------------------------------------- */
/* Small helpers                                                    */
/* ---------------------------------------------------------------- */

static int
gfxlib_min (int a, int b)
{
  return (a < b) ? a : b;
}

static int
gfxlib_max (int a, int b)
{
  return (a > b) ? a : b;
}

/* Mark an inclusive rectangle as changed.  Coordinates outside the back
   buffer are clipped; completely invisible rectangles are ignored. */
static void
gfxlib_mark_dirty (int x0, int y0, int x1, int y1)
{
  if (x0 > x1)
    {
      int t = x0;
      x0 = x1;
      x1 = t;
    }
  if (y0 > y1)
    {
      int t = y0;
      y0 = y1;
      y1 = t;
    }

  if (x1 < 0 || y1 < 0 || x0 > gfxlib_width - 1 || y0 > gfxlib_height - 1)
    return;

  if (x0 < 0)
    x0 = 0;
  if (y0 < 0)
    y0 = 0;
  if (x1 > gfxlib_width - 1)
    x1 = gfxlib_width - 1;
  if (y1 > gfxlib_height - 1)
    y1 = gfxlib_height - 1;

  if (!gfxlib_dirty_valid)
    {
      gfxlib_dirty_valid = 1;
      gfxlib_dirty_x0 = x0;
      gfxlib_dirty_y0 = y0;
      gfxlib_dirty_x1 = x1;
      gfxlib_dirty_y1 = y1;
    }
  else
    {
      if (x0 < gfxlib_dirty_x0)
        gfxlib_dirty_x0 = x0;
      if (y0 < gfxlib_dirty_y0)
        gfxlib_dirty_y0 = y0;
      if (x1 > gfxlib_dirty_x1)
        gfxlib_dirty_x1 = x1;
      if (y1 > gfxlib_dirty_y1)
        gfxlib_dirty_y1 = y1;
    }
}

/* Fill the whole back buffer with the clear-window color. */
static void
gfxlib_fill_buffer (COLORREF color)
{
  unsigned char b = GetBValue (color);
  unsigned char g = GetGValue (color);
  unsigned char r = GetRValue (color);
  unsigned char *p;
  int i, n;

  if (gfxlib_pixels == NULL)
    return;

  p = gfxlib_pixels;
  n = gfxlib_width * gfxlib_height;

  for (i = 0; i < n; i++)
    {
      p[0] = b;
      p[1] = g;
      p[2] = r;
      p[3] = 0xFF;
      p += 4;
    }
}

/* Re-create the GDI pen after a foreground color change. */
static void
gfxlib_update_pen (void)
{
  HPEN pen, old;

  if (gfxlib_memdc == NULL)
    return;

  pen = CreatePen (PS_SOLID, 0, gfxlib_fg);
  if (pen == NULL)
    return;

  old = (HPEN) SelectObject (gfxlib_memdc, pen);

  if (old == NULL || old == (HPEN) HGDI_ERROR)
    {
      DeleteObject (pen);
      return;
    }

  if (gfxlib_pen != NULL)
    DeleteObject (gfxlib_pen);

  gfxlib_pen = pen;
  gfxlib_pen_color = gfxlib_fg;
}

static void
gfxlib_set_pending_key (unsigned int ch)
{
  if (gfxlib_pending_type != 0)
    return;

  gfxlib_pending_type = 1;
  gfxlib_pending_char = (char) (ch & 0xFF);
}

static void
gfxlib_set_pending_button (int x, int y, int button)
{
  if (gfxlib_pending_type != 0)
    return;

  gfxlib_pending_type   = 2;
  gfxlib_pending_x      = x;
  gfxlib_pending_y      = y;
  gfxlib_pending_button = button;
}

/* ---------------------------------------------------------------- */
/* Window procedure                                                 */
/* ---------------------------------------------------------------- */

static LRESULT CALLBACK
gfxlib_wndproc (HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
  switch (msg)
    {
    case WM_ERASEBKGND:
      /* Everything is covered by the back buffer blit in WM_PAINT. */
      return 1;

    case WM_PAINT:
      {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint (hwnd, &ps);

        if (dc != NULL && gfxlib_memdc != NULL)
          {
            int w = ps.rcPaint.right - ps.rcPaint.left;
            int h = ps.rcPaint.bottom - ps.rcPaint.top;

            if (w > 0 && h > 0)
              BitBlt (dc,
                      ps.rcPaint.left, ps.rcPaint.top, w, h,
                      gfxlib_memdc,
                      ps.rcPaint.left, ps.rcPaint.top,
                      SRCCOPY);
          }

        EndPaint (hwnd, &ps);
      }
      return 0;

    case WM_CLOSE:
      /* Behave like a closed X11 window: the window goes away and the
         library becomes inert.  The Ada program keeps running so that it
         can shut down in an orderly fashion. */
      gfxlib_closed = 1;
      if (gfxlib_window_dc != NULL)
        {
          ReleaseDC (hwnd, gfxlib_window_dc);
          gfxlib_window_dc = NULL;
        }
      DestroyWindow (hwnd);
      return 0;

    case WM_DESTROY:
      if (hwnd == gfxlib_hwnd)
        gfxlib_hwnd = NULL;
      return 0;

    case WM_CHAR:
    case WM_SYSCHAR:
      gfxlib_set_pending_key ((unsigned int) wp);
      return 0;

    case WM_SYSKEYDOWN:
      /* Let the system handle Alt+F4 and Alt+<key> (WM_SYSCHAR). */
      return DefWindowProcA (hwnd, msg, wp, lp);

    case WM_KEYDOWN:
      /* Keys that never produce a WM_CHAR: report character 0 so that
         gfxlib_waitforevent() does not block forever on them. */
      if ((wp >= VK_F1 && wp <= VK_F12)
          || wp == VK_LEFT  || wp == VK_RIGHT
          || wp == VK_UP    || wp == VK_DOWN
          || wp == VK_HOME  || wp == VK_END
          || wp == VK_PRIOR || wp == VK_NEXT
          || wp == VK_INSERT || wp == VK_DELETE)
        {
          gfxlib_set_pending_key (0);
          return 0;
        }
      return DefWindowProcA (hwnd, msg, wp, lp);

    case WM_LBUTTONDOWN:
      gfxlib_set_pending_button (GET_X_LPARAM (lp), GET_Y_LPARAM (lp), 1);
      return 0;

    case WM_MBUTTONDOWN:
      gfxlib_set_pending_button (GET_X_LPARAM (lp), GET_Y_LPARAM (lp), 2);
      return 0;

    case WM_RBUTTONDOWN:
      gfxlib_set_pending_button (GET_X_LPARAM (lp), GET_Y_LPARAM (lp), 3);
      return 0;

    default:
      return DefWindowProcA (hwnd, msg, wp, lp);
    }
}

/* ---------------------------------------------------------------- */
/* Message pump                                                     */
/* ---------------------------------------------------------------- */

/*
 * Dispatch messages.  If wait is non-zero, block until a message arrives
 * (like XNextEvent); otherwise only process what is already queued (like
 * XPending plus a dispatch loop).  Stops as soon as an event has been put
 * into the pending slot, leaving any further input messages queued, which
 * mirrors XPutBackEvent().
 */
static void
gfxlib_pump (int wait)
{
  MSG msg;

  for (;;)
    {
      if (gfxlib_pending_type != 0)
        return;
      if (gfxlib_hwnd == NULL)
        return;

      if (wait)
        {
          BOOL r = GetMessageA (&msg, NULL, 0, 0);

          if (r == 0 || r == (BOOL) -1)
            {
              gfxlib_closed = 1;
              return;
            }
        }
      else
        {
          if (!PeekMessageA (&msg, NULL, 0, 0, PM_REMOVE))
            return;
        }

      if (msg.message == WM_QUIT)
        {
          gfxlib_closed = 1;
          return;
        }

      TranslateMessage (&msg);
      DispatchMessageA (&msg);

      if (gfxlib_pending_type != 0)
        return;
    }
}

/* ---------------------------------------------------------------- */
/* Public interface                                                 */
/* ---------------------------------------------------------------- */

void
gfxlib_openwindow (int width, int height, char *title)
{
  WNDCLASSA wc;
  RECT r;
  HDC screen;
  BITMAPINFO bmi;
  void *bits = NULL;
  DWORD style;
  HINSTANCE hinst;

  if (gfxlib_ready && gfxlib_hwnd != NULL)
    return;

  if (gfxlib_ready)
    gfxlib_closewindow ();      /* previous window was closed via its X button */

  if (width < 1)
    width = 1;
  if (height < 1)
    height = 1;

  /* Make sure client coordinates are real device pixels instead of being
     scaled by the system DPI virtualisation.  Failure is harmless (for
     instance when the manifest already set the awareness). */
  SetProcessDPIAware ();

  hinst = GetModuleHandleA (NULL);

  ZeroMemory (&wc, sizeof wc);
  wc.lpfnWndProc   = gfxlib_wndproc;
  wc.hInstance     = hinst;
  wc.hIcon         = LoadIconA (NULL, IDI_APPLICATION);
  wc.hCursor       = LoadCursorA (NULL, IDC_ARROW);
  wc.hbrBackground = NULL;
  wc.lpszClassName = GFXLIB_CLASS_NAME;

  if (RegisterClassA (&wc) == 0
      && GetLastError () != ERROR_CLASS_ALREADY_EXISTS)
    {
      fprintf (stderr, "GfxLib_OpenWindow: unable to register the window class.\n");
      exit (1);
    }

  /* Same spirit as XCreateSimpleWindow: a plain, fixed-size window whose
     client area is exactly width x height. */
  style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;

  r.left   = 0;
  r.top    = 0;
  r.right  = width;
  r.bottom = height;
  AdjustWindowRect (&r, style, FALSE);

  gfxlib_width  = width;
  gfxlib_height = height;

  gfxlib_hwnd = CreateWindowExA (0,
                                 GFXLIB_CLASS_NAME,
                                 (title != NULL) ? title : "GfxLib",
                                 style,
                                 CW_USEDEFAULT, CW_USEDEFAULT,
                                 r.right - r.left, r.bottom - r.top,
                                 NULL, NULL, hinst, NULL);

  if (gfxlib_hwnd == NULL)
    {
      fprintf (stderr, "GfxLib_OpenWindow: unable to open the graphics window.\n");
      exit (1);
    }

  /* Back buffer: a top-down 32 bpp DIB section.  Its bit layout matches
     COLORREF bytes (B, G, R, X), so pixels can be written directly. */
  screen = GetDC (NULL);

  gfxlib_memdc = CreateCompatibleDC (screen);

  ZeroMemory (&bmi, sizeof bmi);
  bmi.bmiHeader.biSize        = sizeof (BITMAPINFOHEADER);
  bmi.bmiHeader.biWidth       = width;
  bmi.bmiHeader.biHeight      = -height;        /* negative: top-down */
  bmi.bmiHeader.biPlanes      = 1;
  bmi.bmiHeader.biBitCount    = 32;
  bmi.bmiHeader.biCompression = BI_RGB;

  gfxlib_bitmap = CreateDIBSection (screen, &bmi, DIB_RGB_COLORS,
                                    &bits, NULL, 0);

  ReleaseDC (NULL, screen);

  if (gfxlib_memdc == NULL || gfxlib_bitmap == NULL)
    {
      fprintf (stderr, "GfxLib_OpenWindow: unable to create the back buffer.\n");
      exit (1);
    }

  gfxlib_pixels     = (unsigned char *) bits;
  gfxlib_old_bitmap = (HBITMAP) SelectObject (gfxlib_memdc, gfxlib_bitmap);

  gfxlib_font = (HFONT) GetStockObject (DEFAULT_GUI_FONT);
  if (gfxlib_font != NULL)
    SelectObject (gfxlib_memdc, gfxlib_font);

  SetBkMode (gfxlib_memdc, TRANSPARENT);
  /* XDrawString() places the text so that y is the baseline. */
  SetTextAlign (gfxlib_memdc, TA_LEFT | TA_BASELINE);

  /* Initial colors, as in the X11 version. */
  gfxlib_fg          = RGB (255, 255, 255);
  gfxlib_bk          = RGB (0, 0, 0);
  gfxlib_clear_color = RGB (0, 0, 0);

  SetTextColor (gfxlib_memdc, gfxlib_fg);
  SetBkColor (gfxlib_memdc, gfxlib_bk);
  gfxlib_update_pen ();

  gfxlib_fill_buffer (gfxlib_clear_color);

  gfxlib_dirty_valid = 1;
  gfxlib_dirty_x0    = 0;
  gfxlib_dirty_y0    = 0;
  gfxlib_dirty_x1    = width - 1;
  gfxlib_dirty_y1    = height - 1;

  gfxlib_pending_type = 0;
  gfxlib_closed       = 0;
  gfxlib_ready        = 1;
  gfxlib_last_pump    = GetTickCount ();

  ShowWindow (gfxlib_hwnd, SW_SHOW);
  UpdateWindow (gfxlib_hwnd);   /* forces the initial WM_PAINT blit */

  gfxlib_window_dc = GetDC (gfxlib_hwnd);
}

void
gfxlib_closewindow (void)
{
  if (gfxlib_hwnd != NULL)
    {
      HWND hwnd = gfxlib_hwnd;

      if (gfxlib_window_dc != NULL)
        {
          ReleaseDC (hwnd, gfxlib_window_dc);
          gfxlib_window_dc = NULL;
        }

      gfxlib_hwnd = NULL;
      DestroyWindow (hwnd);
      gfxlib_pump (0);          /* dispatch WM_DESTROY and friends */
    }

  if (gfxlib_memdc != NULL)
    {
      if (gfxlib_old_bitmap != NULL)
        SelectObject (gfxlib_memdc, gfxlib_old_bitmap);

      DeleteDC (gfxlib_memdc);
      gfxlib_memdc = NULL;
    }

  if (gfxlib_bitmap != NULL)
    {
      DeleteObject (gfxlib_bitmap);
      gfxlib_bitmap = NULL;
    }

  if (gfxlib_pen != NULL)
    {
      DeleteObject (gfxlib_pen);
      gfxlib_pen = NULL;
    }

  gfxlib_pixels      = NULL;
  gfxlib_old_bitmap  = NULL;
  gfxlib_font        = NULL;
  gfxlib_pen_color   = 0xFFFFFFFF;
  gfxlib_dirty_valid = 0;
  gfxlib_ready       = 0;
}

void
gfxlib_setpixel (int x, int y)
{
  unsigned char *p;

  if (!gfxlib_ready || !gfxlib_memdc)
    return;

  if (x < 0 || y < 0 || x >= gfxlib_width || y >= gfxlib_height)
    return;

  if (gfxlib_pixels != NULL)
    {
      p = gfxlib_pixels + (size_t) y * (size_t) gfxlib_width * 4
                         + (size_t) x * 4;

      p[0] = GetBValue (gfxlib_fg);
      p[1] = GetGValue (gfxlib_fg);
      p[2] = GetRValue (gfxlib_fg);
      p[3] = 0xFF;
    }
  else
    {
      SetPixelV (gfxlib_memdc, x, y, gfxlib_fg);
    }

  gfxlib_mark_dirty (x, y, x, y);
}

void
gfxlib_blit_rgb (int x, int y, int width, int height,
                 const unsigned int *pixels, int source_stride)
{
  int sx0, sy0, sx1, sy1;
  int dx, dy, row;

  if (!gfxlib_ready || gfxlib_memdc == NULL || gfxlib_pixels == NULL
      || pixels == NULL || width <= 0 || height <= 0
      || source_stride < width)
    return;

  sx0 = 0;
  sy0 = 0;
  sx1 = width;
  sy1 = height;
  dx = x;
  dy = y;

  if (dx < 0)
    {
      sx0 = -dx;
      dx = 0;
    }
  if (dy < 0)
    {
      sy0 = -dy;
      dy = 0;
    }
  if (dx + (sx1 - sx0) > gfxlib_width)
    sx1 = sx0 + (gfxlib_width - dx);
  if (dy + (sy1 - sy0) > gfxlib_height)
    sy1 = sy0 + (gfxlib_height - dy);
  if (sx0 >= sx1 || sy0 >= sy1)
    return;

  for (row = 0; row < sy1 - sy0; row++)
    {
      const unsigned int *src
          = pixels + (size_t) (sy0 + row) * (size_t) source_stride
            + (size_t) sx0;
      unsigned char *dst
          = gfxlib_pixels
            + (size_t) (dy + row) * (size_t) gfxlib_width * 4
            + (size_t) dx * 4;

      memcpy (dst, src, (size_t) (sx1 - sx0) * 4);
    }

  gfxlib_mark_dirty (dx, dy, dx + (sx1 - sx0) - 1, dy + (sy1 - sy0) - 1);
}

void
gfxlib_drawline (int x1, int y1, int x2, int y2)
{
  if (!gfxlib_ready || !gfxlib_memdc)
    return;

  if (gfxlib_pen_color != gfxlib_fg)
    gfxlib_update_pen ();

  MoveToEx (gfxlib_memdc, x1, y1, NULL);
  LineTo (gfxlib_memdc, x2, y2);

  gfxlib_mark_dirty (gfxlib_min (x1, x2) - 1,
                     gfxlib_min (y1, y2) - 1,
                     gfxlib_max (x1, x2) + 1,
                     gfxlib_max (y1, y2) + 1);
}

void
gfxlib_drawstring (int x, int y, char *string)
{
  int len;
  SIZE sz;

  if (!gfxlib_ready || !gfxlib_memdc || string == NULL)
    return;

  len = (int) strlen (string);
  if (len <= 0)
    return;

  SetTextColor (gfxlib_memdc, gfxlib_fg);
  TextOutA (gfxlib_memdc, x, y, string, len);

  if (GetTextExtentPoint32A (gfxlib_memdc, string, len, &sz))
    gfxlib_mark_dirty (x, y - (int) sz.cy - 1,
                       x + (int) sz.cx + 1, y + 2);
  else
    gfxlib_mark_dirty (x, y - 16, x + len * 8 + 1, y + 2);
}

void
gfxlib_drawtext (int x, int y, char *string)
{
  /* The X11 version always draws this text in white (it simply sets the
     GC foreground to white and never restores it); keep that behaviour. */
  gfxlib_setcolor (255, 255, 255);
  gfxlib_drawstring (x, y, string);
}

void
gfxlib_setcolor (int red, int green, int blue)
{
  gfxlib_fg = RGB (red & 0xFF, green & 0xFF, blue & 0xFF);

  /* The pen and the text color are created/updated lazily by drawline()
     and drawstring(); pixel plotting only needs gfxlib_fg. */
}

void
gfxlib_setbackcolor (int red, int green, int blue)
{
  gfxlib_bk = RGB (red & 0xFF, green & 0xFF, blue & 0xFF);

  if (gfxlib_memdc != NULL)
    SetBkColor (gfxlib_memdc, gfxlib_bk);
}

void
gfxlib_clearwindow (void)
{
  if (!gfxlib_ready || !gfxlib_memdc)
    return;

  gfxlib_fill_buffer (gfxlib_clear_color);
  gfxlib_mark_dirty (0, 0, gfxlib_width - 1, gfxlib_height - 1);
}

void
gfxlib_setclearwindow_color (int red, int green, int blue)
{
  gfxlib_clear_color = RGB (red & 0xFF, green & 0xFF, blue & 0xFF);
}

int
gfxlib_checkevent_waiting (void)
{
  gfxlib_flushwindow ();

  if (gfxlib_pending_type == 0)
    gfxlib_pump (0);

  return gfxlib_pending_type;
}

char
gfxlib_waitforevent (void)
{
  gfxlib_flushwindow ();

  while (gfxlib_pending_type == 0
         && gfxlib_hwnd != NULL
         && !gfxlib_closed)
    gfxlib_pump (1);

  if (gfxlib_pending_type == 1)
    {
      char c = gfxlib_pending_char;

      gfxlib_pending_type = 0;
      x_click      = -1;
      y_click      = -1;
      button_click = -1;

      return c;
    }

  if (gfxlib_pending_type == 2)
    {
      char button = (char) gfxlib_pending_button;

      gfxlib_pending_type = 0;
      x_click      = gfxlib_pending_x;
      y_click      = gfxlib_pending_y;
      button_click = gfxlib_pending_button;

      return button;
    }

  /* Window closed, nothing to wait for. */
  return 0;
}

int
gfxlib_window_open (void)
{
  return gfxlib_ready && gfxlib_hwnd != NULL && !gfxlib_closed;
}

void
gfxlib_flushwindow (void)
{
  DWORD now;

  if (!gfxlib_ready)
    return;

  /* Keep the window responsive without paying for a message check after
     every single pixel. */
  now = GetTickCount ();
  if ((DWORD) (now - gfxlib_last_pump) >= 10)
    {
      gfxlib_last_pump = now;
      gfxlib_pump (0);
    }

  if (gfxlib_hwnd == NULL || gfxlib_memdc == NULL || !gfxlib_dirty_valid)
    return;

  {
    HDC dc = gfxlib_window_dc;

    if (dc != NULL)
      {
        int w = gfxlib_dirty_x1 - gfxlib_dirty_x0 + 1;
        int h = gfxlib_dirty_y1 - gfxlib_dirty_y0 + 1;

        BitBlt (dc,
                gfxlib_dirty_x0, gfxlib_dirty_y0, w, h,
                gfxlib_memdc,
                gfxlib_dirty_x0, gfxlib_dirty_y0,
                SRCCOPY);

        gfxlib_dirty_valid = 0;
      }
  }
}
