#ifndef M_MANDELBROT_TIMING_H
#define M_MANDELBROT_TIMING_H

/* High-resolution wall-clock timestamps. */
typedef struct my_time
{
  long long ticks;
} my_time;

void init_timing (void);
my_time get_time (void);
void print_time_passed (my_time st, my_time et);

#endif /* M_MANDELBROT_TIMING_H */
