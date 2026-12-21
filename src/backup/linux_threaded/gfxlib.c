#include "gfxlib.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

Display *gfxlib_display = 0x00000000;
Window gfxlib_window;
GC gfxlib_gc;
Colormap gfxlib_colormap;
int x_click, y_click, button_click;

void
gfxlib_openwindow (int width, int height, char *title)
{
  int BLACK, WHITE;
  XSetWindowAttributes attr;
  XEvent e;

  if (XInitThreads () == 0)
    printf ("Error in XInitThreads\n");

  gfxlib_display = XOpenDisplay (0);
  if (!gfxlib_display)
    {
      fprintf (stderr,
               "GfxLib_OpenWindow: unable to open the graphics window.\n");
      exit (1);
    }

  Visual *visual = DefaultVisual (gfxlib_display, 0);

  if (!(visual && visual->class == TrueColor))
    {
      fprintf (stderr,
               "GfxLib_OpenWindow: unable to open the graphics window.\n");
      exit (1);
    }

  BLACK = BlackPixel (gfxlib_display, DefaultScreen (gfxlib_display));
  WHITE = WhitePixel (gfxlib_display, DefaultScreen (gfxlib_display));

  gfxlib_window
    = XCreateSimpleWindow (gfxlib_display, DefaultRootWindow (gfxlib_display),
                           0, 0, width, height, 0, BLACK, BLACK);

  attr.backing_store = Always;

  XChangeWindowAttributes (gfxlib_display, gfxlib_window, CWBackingStore,
                           &attr);

  XStoreName (gfxlib_display, gfxlib_window, title);

  XSelectInput (gfxlib_display, gfxlib_window,
                StructureNotifyMask | KeyPressMask | ButtonPressMask);

  XMapWindow (gfxlib_display, gfxlib_window);

  gfxlib_gc = XCreateGC (gfxlib_display, gfxlib_window, 0, 0);

  gfxlib_colormap = DefaultColormap (gfxlib_display, 0);

  XSetForeground (gfxlib_display, gfxlib_gc, WHITE);

  // Wait for the MapNotify event

  while (1)
    {
      XNextEvent (gfxlib_display, &e);
      if (e.type == MapNotify)
        break;
    }
}

void
gfxlib_closewindow ()
{
  XDestroyWindow (gfxlib_display, gfxlib_window);
  XFlush (gfxlib_display);
}

void
gfxlib_setpixel (int x, int y)
{
  XDrawPoint (gfxlib_display, gfxlib_window, gfxlib_gc, x, y);
}

void
gfxlib_drawline (int x1, int y1, int x2, int y2)
{
  XDrawLine (gfxlib_display, gfxlib_window, gfxlib_gc, x1, y1, x2, y2);
}

void
gfxlib_drawstring (int x, int y, char *string)
{
  XDrawString (gfxlib_display, gfxlib_window, gfxlib_gc, x, y, string,
               strlen (string));
}

void
gfxlib_drawtext (int x, int y, char *string)
{
  static XColor color;

  color.pixel = ((255 & 0xff) | ((255 & 0xff) << 8) | ((255 & 0xff) << 16));
  XSetForeground (gfxlib_display, gfxlib_gc, color.pixel);
  XDrawString (gfxlib_display, gfxlib_window, gfxlib_gc, x, y, string,
               strlen (string));
}

void
gfxlib_setcolor (int r, int g, int b)
{
  static XColor color;

  color.pixel = ((b & 0xff) | ((g & 0xff) << 8) | ((r & 0xff) << 16));
  XSetForeground (gfxlib_display, gfxlib_gc, color.pixel);
}

void
gfxlib_setbackcolor (int r, int g, int b)
{
  static XColor color;

  color.pixel = ((b & 0xff) | ((g & 0xff) << 8) | ((r & 0xff) << 16));
  XSetBackground (gfxlib_display, gfxlib_gc, color.pixel);
}

void
gfxlib_clearwindow ()
{
  XClearWindow (gfxlib_display, gfxlib_window);
}

void
gfxlib_setclearwindow_color (int r, int g, int b)
{
  static XColor color;

  color.pixel = 0;
  color.red = r << 8;
  color.green = g << 8;
  color.blue = b << 8;
  XAllocColor (gfxlib_display, gfxlib_colormap, &color);

  XSetWindowAttributes attr;
  attr.background_pixel = color.pixel;
  XChangeWindowAttributes (gfxlib_display, gfxlib_window, CWBackPixel, &attr);
}

int
gfxlib_checkevent_waiting ()
{
  static XEvent e;

  while (1)
    {
      if (XCheckMaskEvent (gfxlib_display, -1, &e))
        {
          if (e.type == KeyPress)
            {
              XPutBackEvent (gfxlib_display, &e);
              return 1;
            }
          else if (e.type == ButtonPress)
            {
              XPutBackEvent (gfxlib_display, &e);
              return 2;
            }
          else
            {
              return 0;
            }
        }
      else
        {
          return 0;
        }
    }
}

char
gfxlib_waitforevent ()
{
  static XEvent e;

  while (1)
    {
      XNextEvent (gfxlib_display, &e);

      if (e.type == KeyPress)
        {
          x_click = -1;
          y_click = -1;
          button_click = -1;
          return XLookupKeysym (&e.xkey, 0);
        }
      else if (e.type == ButtonPress)
        {
          x_click = e.xbutton.x;
          y_click = e.xbutton.y;
          button_click = e.xbutton.button;
          return e.xbutton.button;
        }
    }
}

void
gfxlib_flushwindow ()
{
  XFlush (gfxlib_display);
}
