#include "timing.h"

#include <stdio.h>
#include <windows.h>

static LARGE_INTEGER perf_freq;

void
init_timing (void)
{
  QueryPerformanceFrequency (&perf_freq);
}

/* Read the high resolution performance counter */
my_time
get_time (void)
{
  LARGE_INTEGER now;
  my_time t;

  QueryPerformanceCounter (&now);
  t.ticks = now.QuadPart;
  return t;
}

/* print elapsed time between two time stamp records */
void
print_time_passed (my_time st, my_time et)
{
  long long passed_time;
  unsigned long secs, usecs;

  passed_time = (long long)(((double)(et.ticks - st.ticks) * 1000000.0) / (double)perf_freq.QuadPart);
  secs = (unsigned long)(passed_time / 1000000);
  usecs = (unsigned long)(passed_time % 1000000);
  printf ("Time passed: %lu.%06lu seconds\n", secs, usecs);
  fflush (stdout);
}
