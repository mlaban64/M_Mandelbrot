#include "palette.h"

#include "app_config.h"

#include <math.h>
#include <stdlib.h>

int RGB[PAL_RES][3]; /* color palette */

/* Initialize color palette as random colors */
void
initialize_palette_random_01 (void)
{
  int i;

  for (i = 0; i < PAL_RES; i++)
    {
      RGB[i][0] = rand () % PAL_RES;
      RGB[i][1] = rand () % PAL_RES;
      RGB[i][2] = rand () % PAL_RES;
    }
}

/* Initialize color palette as random colors, variant with every even palette
   being black */
void
initialize_palette_random_02 (void)
{
  int i;

  for (i = 0; i < PAL_RES; i++)
    {
      RGB[i][0] = rand () % PAL_RES;
      RGB[i][1] = rand () % PAL_RES;
      RGB[i][2] = rand () % PAL_RES;
    }
  for (i = 0; i < PAL_RES; i += 2)
    {
      RGB[i][0] = 0;
      RGB[i][1] = 0;
      RGB[i][2] = 0;
    }
}

/* Initialize color palette as random colors, variant */
void
initialize_palette_random_03 (void)
{
  int i;

  /* Base (first) color is random */
  RGB[0][0] = rand () % PAL_RES;
  RGB[0][1] = rand () % PAL_RES;
  RGB[0][2] = rand () % PAL_RES;

  for (i = 1; i < PAL_RES; i++)
    {
      /* Copy previous color and add a small random value to each channel */
      RGB[i][0] = (RGB[i - 1][0] + (rand () % 32)) % PAL_RES;
      RGB[i][1] = (RGB[i - 1][1] + (rand () % 32)) % PAL_RES;
      RGB[i][2] = (RGB[i - 1][2] + (rand () % 32)) % PAL_RES;
    }
}

/* Initialize color palette as grey values */
void
initialize_palette_grey (void)
{
  int i;

  for (i = 0; i < PAL_RES; i++)
    {
      RGB[i][0] = RGB[i][1] = RGB[i][2] = (int)(256.0 * ((float)i / PAL_RES));
    }
}

/* Initialize color palette as flowing values */
void
initialize_palette_01 (void)
{
  int i;

  for (i = 0; i < PAL_RES; i++)
    {
      RGB[i][0] = (PAL_RES - i) % 256;
      RGB[i][1] = 63 + (4 * i % 192);
      RGB[i][2] = (i * 3 + (PAL_RES / 8)) % 256;
    }
}

/* Initialize color palette as flowing values */
void
initialize_palette_02 (void)
{
  int i;

  for (i = 0; i < PAL_RES; i++)
    {
      RGB[i][0] = abs (PAL_RES - 2 * i) % 256;
      RGB[i][1] = (i * 3 + 15) % 256;
      RGB[i][2] = 63 + (4 * i % 192);
    }
}

/* Initialize color palette as flowing values */
void
initialize_palette_03 (void)
{
  int i;

  for (i = 0; i < PAL_RES; i++)
    {
      RGB[i][0] = abs ((int)(sin (i * 2.0 * MY_PI / PAL_RES) * 255.0 + 0.5)) % 256;
      RGB[i][1] = abs ((int)(cos (i * 2.0 * MY_PI / PAL_RES) * 255.0 + 0.5)) % 256;
      RGB[i][2] = abs ((int)(cos (i * 1.0 * MY_PI / PAL_RES) * 255.0 + 0.5)) % 256;
    }
}

/* Initialize color palette as flowing values */
void
initialize_palette_04 (void)
{
  int i;

  for (i = 0; i < PAL_RES; i++)
    {
      RGB[i][0] = (int)(256 * (0.5 + 0.5 * sin (i * 4.0 * MY_PI / PAL_RES))) % 256;
      RGB[i][1] = (int)(256 * (0.5 + 0.5 * sin (i * 2.0 * MY_PI / PAL_RES))) % 256;
      RGB[i][2] = (int)(256 * (0.5 + 0.5 * sin (i * 3.0 * MY_PI / PAL_RES))) % 256;
    }
}
