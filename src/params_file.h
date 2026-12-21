#ifndef M_MANDELBROT_PARAMS_FILE_H
#define M_MANDELBROT_PARAMS_FILE_H

#define PARAMS_FILENAME "params.txt"
#define DEFAULT_PARAMFILE "param.txt"

/* Write the current view, precision, iteration count, image dimensions and
   palette to filename.  Returns 1 on success and 0 on failure. */
int save_parameters (const char *filename);

/* Read a parameter file written by save_parameters().  Returns 1 on success
   and 0 on failure.  init_coordinates() must have been called first. */
int read_parameters (const char *filename);

#endif /* M_MANDELBROT_PARAMS_FILE_H */
