/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026-present Hades
 *
 * What the drivers of ArgyllCMS (spectro/i1d3.c, spyd2.c, spydX.c, spydX2.c, colorhug.c) ask of the rest of it, and no more.
 *
 * ArgyllCMS is about 150000 lines: drivers of forty instruments, files of colour profiles, what starts and stops other
 * programs. The five drivers that a television needs are its own files, built as its author wrote them but for the
 * patches of this package; the functions that they call, some forty, are here, and do what each driver needs of them. So there
 * is nothing in this program that opens a file, looks a meter's calibration up in a home folder, or runs a command.
 *
 * The matrices and the integrals are the same as ArgyllCMS's (tools/regress/hades-meter compares them).
 */
#include "drivers.h"

#include "rspec.h"
#include "i1d3.h"
#include "spyd2.h"
#include "spydX.h"
#include "spydX2.h"
#include "colorhug.h"

#include "observer.h"

#include <errno.h>
#include <math.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ---------------------------------------------------------------------------------------------------------------- log */
/* What the drivers say of each packet is for who writes a driver. Nothing of it is printed: it has the serial number of
   the meter in it. */

static a1log g_noLog;

a1log* new_a1log_d(a1log* log)
{
  return log ? log : &g_noLog;
}

void a1logd(a1log* log, int level, char* format, ...)
{
  (void)log, (void)level, (void)format;
}

void a1logv(a1log* log, int level, char* format, ...)
{
  (void)log, (void)level, (void)format;
}

void a1logw(a1log* log, char* format, ...)
{
  (void)log, (void)format;
}

void a1loge(a1log* log, int code, char* format, ...)
{
  (void)log, (void)code, (void)format;
}

void adump_bytes(a1log* log, char* prefix, unsigned char* data, int base, int size)
{
  (void)log, (void)prefix, (void)data, (void)base, (void)size;
}

void warning(char* format, ...)
{
  (void)format;
}

char* icoms_tohex(unsigned char* data, int size)
{
  (void)data, (void)size;
  return "";
}

/* --------------------------------------------------------------------------------------------------------------- time */

static double now(void)
{
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec + 1e-9 * (double)t.tv_nsec;
}

unsigned int msec_time(void)
{
  return (unsigned int)(long long)(now() * 1e3);
}

double usec_time(void)
{
  return now() * 1e6;
}

void msec_sleep(unsigned int milliseconds)
{
  milliseconds /= SLEEPS_FASTER;
  struct timespec t = {.tv_sec = (time_t)(milliseconds / 1000), .tv_nsec = (long)(milliseconds % 1000) * 1000000};
  while (clock_nanosleep(CLOCK_MONOTONIC, 0, &t, &t) == EINTR)
    ;
}

/* ------------------------------------------------------------------------------------------------------------- numbers */

unsigned int read_ORD8(ORD8* p)
{
  return p[0];
}

unsigned int read_ORD16_be(ORD8* p)
{
  return (unsigned int)p[0] << 8 | p[1];
}

unsigned int read_ORD32_le(ORD8* p)
{
  return (unsigned int)p[3] << 24 | (unsigned int)p[2] << 16 | (unsigned int)p[1] << 8 | p[0];
}

void write_ORD8(ORD8* p, unsigned int value)
{
  p[0] = (ORD8)value;
}

void write_ORD16_be(ORD8* p, unsigned int value)
{
  p[0] = (ORD8)(value >> 8);
  p[1] = (ORD8)value;
}

/* the 32 bits of a float (a NaN and an infinity too: who uses the number looks at it, finite() of hades-meter.c) */
double IEEE754todouble(ORD32 bits)
{
  float value;
  _Static_assert(sizeof value == sizeof bits, "a float has 32 bits");
  memcpy(&value, &bits, sizeof value);
  return (double)value;
}

/* The number that a packet to a Spyder carries and its answer repeats: any will do, and two in a row differ */
unsigned int sa_rand32(unsigned int seed)
{
  static unsigned int last = 0x1234;
  if (seed)
    last = seed;
  last = last * 1664525u + 1013904223u;
  return last >> 8;
}

/* ------------------------------------------------------------------------------------------------------------ matrices */

sa_XYZNumber sa_D50 = {0.9642, 1.0000, 0.8249};

void sa_SetUnity3x3(double m[3][3])
{
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j)
      m[i][j] = i == j ? 1.0 : 0.0;
}

void sa_Cpy3x3(double out[3][3], double in[3][3])
{
  memmove(out, in, sizeof(double[3][3]));
}

void sa_MulBy3x3(double out[3], double m[3][3], double in[3])
{
  const double v[3] = {in[0], in[1], in[2]};
  for (int i = 0; i < 3; ++i)
    out[i] = m[i][0] * v[0] + m[i][1] * v[1] + m[i][2] * v[2];
}

void sa_Mul3x3_2(double out[3][3], double a[3][3], double b[3][3])
{
  double t[3][3];
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j)
      t[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j];
  sa_Cpy3x3(out, t);
}

void sa_Transpose3x3(double out[3][3], double in[3][3])
{
  double t[3][3];
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j)
      t[i][j] = in[j][i];
  sa_Cpy3x3(out, t);
}

/* whether it has none (1), as the original says it */
int sa_Inverse3x3(double out[3][3], double in[3][3])
{
  double t[3][3];
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j)
    {
      const int a = (j + 1) % 3, b = (j + 2) % 3, c = (i + 1) % 3, d = (i + 2) % 3;
      t[i][j] = in[a][c] * in[b][d] - in[a][d] * in[b][c];
    }
  const double determinant = in[0][0] * t[0][0] + in[0][1] * t[1][0] + in[0][2] * t[2][0];
  double size = 0.0;
  for (int i = 0; i < 3; ++i)
    size = fmax(size, fabs(in[i][0]) + fabs(in[i][1]) + fabs(in[i][2]));
  /* (against the size of its own numbers: those of a meter are of any size; and a NaN is none either) */
  if (!(fabs(determinant) > 1e-12 * size * size * size))
    return 1;
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j)
      out[i][j] = t[i][j] / determinant;
  return 0;
}

void sa_Clamp3(double out[3], double in[3])
{
  for (int i = 0; i < 3; ++i)
    out[i] = in[i] < 0.0 ? 0.0 : in[i];
}

double** dmatrix(int firstRow, int lastRow, int firstColumn, int lastColumn)
{
  /* (both begin at 0 where a driver asks, and one of them is of its sensors) */
  if (firstRow != 0 || firstColumn != 0 || lastRow < 0 || lastColumn < 0 || lastRow > 4095 || lastColumn > 4095 ||
      (lastRow > 15 && lastColumn > 15))
    abort();
  const size_t rows = (size_t)lastRow + 1, columns = (size_t)lastColumn + 1;
  double** m = malloc(rows * sizeof(double*) + rows * columns * sizeof(double));
  if (!m)
    abort();
  double* values = (double*)(m + rows);
  for (size_t i = 0; i < rows; ++i)
    m[i] = values + i * columns;
  return m;
}

void free_dmatrix(double** m, int firstRow, int lastRow, int firstColumn, int lastColumn)
{
  (void)firstRow, (void)lastRow, (void)firstColumn, (void)lastColumn;
  free(m);
}

void copy_dmatrix_to3x3(double out[3][3], double** m, int firstRow, int lastRow, int firstColumn, int lastColumn)
{
  (void)lastRow, (void)lastColumn;
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j)
      out[i][j] = m[firstRow + i][firstColumn + j];
}

/* out = a * b; not 0: they are of sizes that do not fit */
int matrix_mult(double** out, int rows, int columns, double** a, int rowsA, int columnsA, double** b, int rowsB, int columnsB)
{
  if (columnsA != rowsB || rows != rowsA || columns != columnsB || out == a || out == b)
    return 1;
  for (int i = 0; i < rows; ++i)
    for (int j = 0; j < columns; ++j)
    {
      double sum = 0.0;
      for (int k = 0; k < columnsA; ++k)
        sum += a[i][k] * b[k][j];
      out[i][j] = sum;
    }
  return 0;
}

/* out (columns by rows): what gives back x of in * x, as near as it can be where there are more rows than columns, and
   the smallest x where there are fewer. 1: there is none, two of its columns (or rows) say the same. */
int lu_psinvert(double** out, double** in, int rows, int columns)
{
  enum { MOST = 16 };
  const bool tall = rows > columns;
  const int n = tall ? columns : rows, many = tall ? rows : columns;
  if (n < 1 || n > MOST)
    return 1;
#define IN(i, k) (tall ? in[k][i] : in[i][k])
  /* (each of the n by its own size first: a sensor that counts a hundred times more than another is not a better one) */
  double size[MOST], square[MOST][2 * MOST] = {{0.0}};
  for (int i = 0; i < n; ++i)
  {
    double sum = 0.0;
    for (int k = 0; k < many; ++k)
      sum += IN(i, k) * IN(i, k);
    size[i] = sqrt(sum);
    if (!(size[i] > 0.0) || !isfinite(size[i]))
      return 1;
  }
  for (int i = 0; i < n; ++i)
  {
    for (int j = 0; j < n; ++j)
      for (int k = 0; k < many; ++k)
        square[i][j] += IN(i, k) / size[i] * (IN(j, k) / size[j]);
    square[i][n + i] = 1.0;
  }
  /* its inverse, by the largest that is left of each column */
  for (int c = 0; c < n; ++c)
  {
    int top = c;
    for (int i = c + 1; i < n; ++i)
      if (fabs(square[i][c]) > fabs(square[top][c]))
        top = i;
    if (!(fabs(square[top][c]) > 1e-12))
      return 1;
    for (int j = 0; j < 2 * n; ++j)
    {
      const double t = square[c][j];
      square[c][j] = square[top][j];
      square[top][j] = t;
    }
    const double by = square[c][c];
    for (int j = 0; j < 2 * n; ++j)
      square[c][j] /= by;
    for (int i = 0; i < n; ++i)
      if (i != c)
      {
        const double times = square[i][c];
        for (int j = 0; j < 2 * n; ++j)
          square[i][j] -= times * square[c][j];
      }
  }
  for (int i = 0; i < n; ++i)
    for (int k = 0; k < many; ++k)
    {
      double sum = 0.0;
      for (int j = 0; j < n; ++j)
        sum += square[i][n + j] * (IN(j, k) / size[j]);
      *(tall ? &out[i][k] : &out[k][i]) = sum / size[i];
    }
#undef IN
  return 0;
}

/* ------------------------------------------------------------------------------------------------------------- spectra */

double spectrum_at(const xspect* s, double nm)
{
  if (s->spec_n < 2)
    return 0.0;
  const double at = (nm - s->spec_wl_short) * (s->spec_n - 1) / (s->spec_wl_long - s->spec_wl_short);
  if (!(at > 0.0))
    return s->spec[0] / s->norm;
  if (at >= s->spec_n - 1)
    return s->spec[s->spec_n - 1] / s->norm;
  int i = (int)at;
  /* bands of 10 nm, as most spectrometers give them, are too far from each other for a line between two: the cubic
     through the four around it, as the CIE advises for measured light (CIE 15) */
  if (s->spec_wl_long - s->spec_wl_short > 5.01 * (s->spec_n - 1) && s->spec_n >= 4)
  {
    i = i < 1 ? 1 : i > s->spec_n - 3 ? s->spec_n - 3 : i;
    const double t = at - i, *const y = &s->spec[i];
    return (-t * (t - 1.0) * (t - 2.0) / 6.0 * y[-1] + (t + 1.0) * (t - 1.0) * (t - 2.0) / 2.0 * y[0] -
            (t + 1.0) * t * (t - 2.0) / 2.0 * y[1] + (t + 1.0) * t * (t - 1.0) / 6.0 * y[2]) /
           s->norm;
  }
  return (s->spec[i] + (at - i) * (s->spec[i + 1] - s->spec[i])) / s->norm;
}

double value_xspect(xspect* s, double nm)
{
  return spectrum_at(s, nm);
}

/* the sum every nm; through the c-th of the standard observer where there is no sensitivity */
static double through(const xspect* spectrum, const xspect* sensitivity, int c)
{
  const double first = sensitivity ? sensitivity->spec_wl_short : OBSERVER_FIRST;
  const double last = sensitivity ? sensitivity->spec_wl_long : OBSERVER_FIRST + OBSERVER_COUNT - 1;
  double sum = 0.0;
  /* (the light beyond the bands of its spectrum is not taken for that of the last one: nothing says there is any) */
  for (double nm = ceil(fmax(first, spectrum->spec_wl_short)); nm <= fmin(last, spectrum->spec_wl_long) + 1e-9; nm += 1.0)
    sum += spectrum_at(spectrum, nm) * (sensitivity ? spectrum_at(sensitivity, nm) : OBSERVER[c][(int)(nm - OBSERVER_FIRST + 0.5)]);
  return sum;
}

double spectrum_through(const xspect* spectrum, const xspect* sensitivity)
{
  return through(spectrum, sensitivity, 0);
}

void spectrum_to_xyz(const xspect* spectrum, const xspect* sensitivities, double out[3])
{
  for (int c = 0; c < 3; ++c)
    out[c] = 0.683002 * through(spectrum, sensitivities ? &sensitivities[c] : NULL, c);
}

struct converter
{
  xsp2cie base; /* first: the driver has a pointer to this */
  const xspect* sensitivities; /* the three of a meter; NULL: the standard observer */
};

static void convert(xsp2cie* p, double* out, xspect* in)
{
  spectrum_to_xyz(in, ((struct converter*)p)->sensitivities, out);
  sa_Clamp3(out, out);
}

static void delete_converter(xsp2cie* p)
{
  free(p);
}

/* (for the matrix of a Spyder 4 or 5 over a flat spectrum) */
int standardObserver(xspect* spectra[3], icxObserverType observer)
{
  static xspect copies[3];
  if (observer != icxOT_default && observer != icxOT_CIE_1931_2)
    return 1;
  for (int c = 0; c < 3; ++c)
  {
    XSPECT_SET_INFO(&copies[c], OBSERVER_COUNT, OBSERVER_FIRST, OBSERVER_FIRST + OBSERVER_COUNT - 1, 1.0);
    memcpy(copies[c].spec, OBSERVER[c], sizeof OBSERVER[c]);
    spectra[c] = &copies[c];
  }
  return 0;
}

xsp2cie* new_xsp2cie(icxIllumeType illuminant,
                     double temperature,
                     xspect* customIlluminant,
                     icxObserverType observer,
                     xspect customObserver[3],
                     icColorSpaceSignature space,
                     icxClamping clamp)
{
  (void)illuminant, (void)temperature, (void)customIlluminant, (void)clamp;
  if ((observer != icxOT_default && observer != icxOT_CIE_1931_2 && observer != icxOT_custom) || space != icSigXYZData)
    return NULL;
  struct converter* p = calloc(1, sizeof *p);
  if (!p)
    return NULL;
  p->base.convert = convert;
  p->base.del = delete_converter;
  p->sensitivities = observer == icxOT_custom ? customObserver : NULL;
  xspect* standard[3];
  if (!p->sensitivities && standardObserver(standard, observer) != 0)
  {
    free(p);
    return NULL;
  }
  for (int c = 0; c < 3; ++c) /* (a driver looks at it) */
    p->base.observer[c] = p->sensitivities ? customObserver[c] : *standard[c];
  return &p->base;
}

/* ------------------------------------------------------------------------------------------------ the kinds of display */

/* The entries of the driver, and one that says that there are no more. Those of files are not here: hades-meter.c gives
   the driver what the player sends it. */
inst_code inst_creat_disptype_list(inst* p, int* count, inst_disptypesel** list, inst_disptypesel* fixed, int ccss, int ccmx)
{
  (void)p, (void)ccss, (void)ccmx;
  int n = 0;
  while (!(fixed[n].flags & inst_dtflags_end))
    ++n;
  free(*list);
  *count = 0;
  *list = calloc((size_t)n + 1, sizeof **list);
  if (!*list)
    return inst_internal_error;
  memcpy(*list, fixed, ((size_t)n + 1) * sizeof **list);
  *count = n;
  return inst_ok;
}

void inst_del_disptype_list(inst_disptypesel* list, int count)
{
  (void)count;
  free(list);
}

inst_code inst_get_set_opt_def(inst* p, inst_opt_type option, va_list args)
{
  (void)p, (void)option, (void)args;
  return inst_unsupported;
}

char* inst_name(instType type)
{
  (void)type;
  return "";
}

disptech_info* disptech_get_id(disptech id)
{
  static disptech_info one = {.strid = "", .desc = "", .sel = ""};
  one.dtech = id;
  one.refr = id == disptech_crt || id == disptech_plasma;
  return &one;
}

/* ---------------------------------------------------------------------------------------------------- files: there are none */

int calf_open(calf* x, a1log* log, char* name, int write)
{
  (void)x, (void)log, (void)name, (void)write;
  return 1;
}
void calf_rewind(calf* x)
{
  (void)x;
}
int calf_touch(a1log* log, char* name)
{
  (void)log, (void)name;
  return 1;
}
int calf_done(calf* x)
{
  (void)x;
  return 1;
}
void calf_wints(calf* x, int* data, int count)
{
  (void)x, (void)data, (void)count;
}
void calf_wstrz(calf* x, char* data)
{
  (void)x, (void)data;
}
void calf_wtime_ts(calf* x, time_t* data, int count)
{
  (void)x, (void)data, (void)count;
}
void calf_rints(calf* x, int* data, int count)
{
  (void)x;
  memset(data, 0, (size_t)count * sizeof *data);
}
void calf_rints2(calf* x, int* data, int count)
{
  calf_rints(x, data, count);
}
void calf_rstrz2(calf* x, char** data)
{
  (void)x;
  *data = NULL;
}
void calf_rtime_ts(calf* x, time_t* data, int count)
{
  (void)x;
  memset(data, 0, (size_t)count * sizeof *data);
}
int xdg_bds(xdg_error* error,
            char*** paths,
            xdg_storage_type kind,
            xdg_op_type operation,
            xdg_scope scope,
            xdg_options options,
            char* name)
{
  (void)error, (void)paths, (void)kind, (void)operation, (void)scope, (void)options, (void)name;
  return 0;
}
void xdg_free(char** paths, int count)
{
  (void)paths, (void)count;
}

/* ------------------------------------------------------------------------------------------------------------- a thread */

static void* run(void* p)
{
  athread* t = p;
  t->result = t->function(t->context);
  return NULL;
}

static int wait_for(athread* t)
{
  if (!t->joined)
    pthread_join(t->thid, NULL);
  t->joined = 1;
  return t->result;
}

static void delete_thread(athread* t)
{
  if (!t)
    return;
  wait_for(t);
  free(t);
}

athread* new_athread_reusable(int (*function)(void*), void* context, int reusable)
{
  if (reusable)
    return NULL;
  athread* t = calloc(1, sizeof *t);
  if (!t)
    return NULL;
  t->function = function;
  t->context = context;
  t->wait = wait_for;
  t->del = delete_thread;
  if (pthread_create(&t->thid, NULL, run, t) != 0)
  {
    free(t);
    return NULL;
  }
  return t;
}

/* --------------------------------------------------------------------------------------------------------- the USB port */

static int error_of(int value, bool in)
{
  return value == -ETIMEDOUT ? ICOM_TO : in ? ICOM_USBR : ICOM_USBW;
}

static int transfer(int endpoint, unsigned char* data, int size, int* done, double seconds)
{
  const bool in = (endpoint & 0x80) != 0;
  const int count = usb_transfer(endpoint, data, size, (int)(seconds * 1000.0 + 0.5));
  if (done)
    *done = count > 0 ? count : 0;
  if (count < 0)
    return error_of(count, in);
  return count == size ? ICOM_OK : ICOM_SHORT;
}

static int port_read(icoms* p, usb_cancelt* cancel, int endpoint, unsigned char* data, int size, int* done, double seconds)
{
  (void)p, (void)cancel;
  return transfer(endpoint, data, size, done, seconds);
}

static int port_write(icoms* p, usb_cancelt* cancel, int endpoint, unsigned char* data, int size, int* done, double seconds)
{
  (void)p, (void)cancel;
  return transfer(endpoint, data, size, done, seconds);
}

static int port_control(
    icoms* p, int type, int request, int value, int index, unsigned char* data, int size, int* done, double seconds)
{
  (void)p;
  const int count = usb_control(type, request, value, index, data, size, (int)(seconds * 1000.0 + 0.5));
  if (done)
    *done = count > 0 ? count : 0;
  if (count < 0)
    return error_of(count, (type & 0x80) != 0);
  return count == size ? ICOM_OK : ICOM_SHORT;
}

static int port_clear(icoms* p, int endpoint)
{
  (void)p;
  const int result = usb_clear_halt(endpoint);
  return result < 0 ? error_of(result, (endpoint & 0x80) != 0) : ICOM_OK;
}

static int port_set(icoms* p, int configuration, int write, int read, icomuflags flags, int retries, char** programs)
{
  (void)configuration, (void)write, (void)read, (void)retries, (void)programs;
  /* it is open already (usb.h), as the kernel has configured it; and a program that has the meter is left alone */
  if (!p->is_open && !(flags & icomuf_no_open_clear))
  {
    usb_clear_halt(0x81);
    if (usb_packet(0x01, NULL))
      usb_clear_halt(0x01);
  }
  p->is_open = 1;
  return ICOM_OK;
}

static icom_type port_type(icoms* p)
{
  (void)p;
  return icomt_usb;
}

static void port_delete(icoms* p)
{
  (void)p;
}

inst* driver_new(const struct meter_id* id)
{
  static icoms port;
  memset(&port, 0, sizeof port);
  port.log = &g_noLog;
  port.vid = id->vendor;
  port.pid = id->product;
  port.port_type = port_type;
  port.set_usb_port = port_set;
  port.usb_control = port_control;
  port.usb_read = port_read;
  port.usb_write = port_write;
  port.usb_resetep = port_clear;
  port.del = port_delete;
  switch (id->driver)
  {
    case METER_I1D3:
      return (inst*)new_i1d3(&port, instI1Disp3);
    case METER_SPYD3:
      return (inst*)new_spyd2(&port, instSpyder3);
    case METER_SPYD4:
      return (inst*)new_spyd2(&port, instSpyder4);
    case METER_SPYD5:
      return (inst*)new_spyd2(&port, instSpyder5);
    case METER_SPYDX:
      return (inst*)new_spydX(&port, instSpyderX);
    case METER_SPYDX2:
      return (inst*)new_spydX2(&port, instSpyderX2);
    case METER_SPYD2024:
      return (inst*)new_spydX2(&port, instSpyder2024);
    case METER_COLORHUG:
      return (inst*)new_colorhug(&port, instColorHug);
    case METER_COLORHUG2:
      return (inst*)new_colorhug(&port, instColorHug2);
  }
  return NULL;
}
