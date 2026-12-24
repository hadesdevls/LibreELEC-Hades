/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026-present Hades
 *
 * hades-meter: reads a colour meter that is plugged in, for the player to calibrate the display with it.
 *
 * What comes over USB is what a stranger's device says, so it is not read where the player is. This program has a user
 * of its own that can open the meters it knows and nothing else, no network and no files (hades-meter@.service). It is
 * started by the player's connection (hades-meter.socket), it is that connection's alone, and when it closes it ends.
 * Once the meter is open a seccomp filter leaves it four requests of USB on that one device, and no way to open
 * anything else.
 *
 * With the player, in lines of text; one is answered before the next is read. The answer to anything that could not be
 * done is "error WORD", with a word of ERRORS below.
 *   (first)                 hades-meter 1
 *   codes BYTES             ok                       (before open, at most once: the codes that an i1Display asks for, which
 *                                                     this program does not have, in lines "KIND KIND WORD WORD" as
 *                                                     read_codes() says; "error codes" if they are not)
 *   open                    ok model=WORD black=no|may|must ambient=0|1 lights=0|1 version=TEXT name=TEXT
 *   types                   type NUMBER WORD NAME    (one for each kind of display that it can be told)
 *                           ok NUMBER                (the one that is chosen)
 *   type NUMBER             ok
 *   correction BYTES        ok spectra|matrix NAME   (the bytes of a file follow the line; "error file REASON" if it
 *                                                     is not one)
 *   black                   ok                       (its opening is covered: what it reads now is nothing)
 *   read                    xyz X Y Z MILLISECONDS   (cd/m2; as it reads them, a little under zero in the dark too)
 *   ambient                 lux Y MILLISECONDS
 * Any other line, or one that is too long, ends it.
 */
#include "correction.h"
#include "drivers.h"

#include "i1d3.h"
#include "spyd2.h"
#include "spydX.h"
#include "spydX2.h"
#include "colorhug.h"

#include <errno.h>
#include <malloc.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>
#ifndef HADES_METER_TEST_NO_FILTER /* (the sanitizers of a test need more system calls) */
#include <seccomp.h>
#endif

#define MOST_LINE 160
/* No answer of a meter takes this long, not even in the dark: it does not answer */
#ifndef SECONDS_FOR_AN_ANSWER /* (a test does not wait for so long) */
#define SECONDS_FOR_AN_ANSWER 60
#endif
/* The longest that a Spyder 3, 4 or 5 reads for is 19 seconds, in the dark */
#define SECONDS_TO_END 30

static const struct
{
  const char* word;
  const char* what;
} ERRORS[] = {
    {"none", "no meter is plugged in"},
    {"busy", "another program has it"},
    {"wrong", "it says that it is a meter that it is not, or does not make sense"},
    {"codes", "it asks for a code, and there are none; or what was given are no codes"},
    {"locked", "none of the codes that were given opens it: it only works for the program that it was sold with"},
    {"gone", "it was unplugged"},
    {"silent", "it does not answer"},
    {"black", "it has to be covered first (black)"},
    {"light", "it was not covered"},
    {"position", "what it covers its opening with is in the wrong place"},
    {"bright", "there is more light than it can read"},
    {"misread", "it could not read"},
    {"impossible", "what it read cannot be"},
    {"unsupported", "it cannot do that"},
    {"file", "the correction is not one, or not one of this meter"},
    {"internal", "a fault of this program"},
};

static struct
{
  const struct meter_id* id;
  inst* it;
  inst2_capability can;
  const char* model;
  const char* name;
  char version[16];
  bool blacked;
  bool ambient;
  int first; /* the driver's own kind of display that is the default (its index) */
  int chosen; /* of g_types */
} g_meter;

/* the kinds of display to choose from: the driver's own (index), or a light that is known here */
static struct
{
  const char* word;
  const char* name;
  int index;
  int light; /* -1: the driver's */
} g_types[32];
static int g_typeCount;

static int g_codes; /* how many were given */

/* ------------------------------------------------------------------------------------------------------- the connection */

static void say(const char* format, ...) __attribute__((format(printf, 1, 2)));
static void say(const char* format, ...)
{
  char line[400];
  va_list args;
  va_start(args, format);
  int size = vsnprintf(line, sizeof line - 1, format, args);
  va_end(args);
  if (size < 0)
    _exit(1);
  if (size > (int)sizeof line - 2)
    size = (int)sizeof line - 2;
  line[size++] = '\n';
  for (int at = 0; at < size;)
  {
    const ssize_t more = write(STDIN_FILENO, line + at, (size_t)(size - at));
    if (more <= 0)
      _exit(0); /* the player went away */
    at += (int)more;
  }
}

static void refuse(const char* word)
{
  /* (a word that is not in the list would be one that the player does not know) */
  for (size_t i = 0; i < sizeof ERRORS / sizeof ERRORS[0]; ++i)
    if (strcmp(ERRORS[i].word, word) == 0)
    {
      say("error %s", ERRORS[i].word);
      return;
    }
  say("error internal");
}

static bool bytes(void* out, size_t size)
{
  for (size_t at = 0; at < size;)
  {
    const ssize_t more = read(STDIN_FILENO, (char*)out + at, size - at);
    if (more <= 0)
      return false;
    at += (size_t)more;
  }
  return true;
}

/* a line without its end; false: there is no more. One that is no line ends the program. */
static bool line_of(char out[MOST_LINE])
{
  for (int n = 0; n < MOST_LINE; ++n)
  {
    if (!bytes(out + n, 1))
      return false;
    if (out[n] == '\n')
    {
      out[n] = 0;
      return true;
    }
    if (out[n] < 0x20 || out[n] > 0x7e)
      break;
  }
  _exit(1);
}

/* Whether it is one that has to end what it is reading: a Spyder 3, 4 or 5 cannot be told to stop, and what it answers to
   a reading that nobody waited for would be taken for the next one, some twenty seconds later in the dark. */
static bool has_to_end(void)
{
  const struct meter_id* id = __atomic_load_n(&g_meter.id, __ATOMIC_ACQUIRE);
  return id && id->controlled;
}

/* The player closing its end while the meter is reading, and a meter that keeps the driver waiting for ever: nobody else
   would see either. */
static long long g_deadline; /* ms of the clock; 0: nothing is being asked of the meter */

static long long clock_ms(void)
{
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void* watch(void* unused)
{
  (void)unused;
  for (;;)
  {
    struct pollfd one = {.fd = STDIN_FILENO, .events = POLLRDHUP};
    const bool left = poll(&one, 1, 500) > 0 && one.revents;
    const long long deadline = __atomic_load_n(&g_deadline, __ATOMIC_RELAXED);
    if (left && !(deadline && has_to_end()))
      _exit(0);
    if (left)
      msec_sleep(100);
    if (deadline && clock_ms() > deadline)
    {
      refuse("silent");
      _exit(0);
    }
  }
}

static void waiting(bool on)
{
  __atomic_store_n(&g_deadline, on ? clock_ms() + SECONDS_FOR_AN_ANSWER * 1000 : 0, __ATOMIC_RELAXED);
}

/* ------------------------------------------------------------------------------------------------------- shut in */

static bool shut_in(void)
{
#ifndef HADES_METER_TEST_NO_FILTER
  static const int ALLOWED[] = {
      SCMP_SYS(read), SCMP_SYS(write), SCMP_SYS(close), SCMP_SYS(poll), SCMP_SYS(ppoll), SCMP_SYS(clock_gettime),
      SCMP_SYS(clock_nanosleep), SCMP_SYS(gettimeofday), SCMP_SYS(time), SCMP_SYS(futex), SCMP_SYS(munmap), SCMP_SYS(mremap),
      SCMP_SYS(brk), SCMP_SYS(madvise), SCMP_SYS(getrandom), SCMP_SYS(rt_sigreturn), SCMP_SYS(rt_sigprocmask),
      SCMP_SYS(rt_sigaction), SCMP_SYS(restart_syscall), SCMP_SYS(rseq), SCMP_SYS(set_robust_list), SCMP_SYS(sched_yield), SCMP_SYS(exit),
      SCMP_SYS(exit_group),
  };
  scmp_filter_ctx filter = seccomp_init(SCMP_ACT_KILL_PROCESS);
  bool good = filter != NULL;
  for (size_t i = 0; good && i < sizeof ALLOWED / sizeof ALLOWED[0]; ++i)
    good = seccomp_rule_add(filter, SCMP_ACT_ALLOW, ALLOWED[i], 0) == 0;
  /* memory, never of a file nor to run */
  good = good && seccomp_rule_add(filter, SCMP_ACT_ALLOW, SCMP_SYS(mmap), 2, SCMP_A2(SCMP_CMP_MASKED_EQ, PROT_EXEC, 0),
                                  SCMP_A3(SCMP_CMP_MASKED_EQ, MAP_ANONYMOUS, MAP_ANONYMOUS)) == 0;
  good = good && seccomp_rule_add(filter, SCMP_ACT_ALLOW, SCMP_SYS(mprotect), 1,
                                  SCMP_A2(SCMP_CMP_MASKED_EQ, PROT_EXEC, 0)) == 0;
  /* a thread, never a process (the C library asks with clone3() first, whose flags no filter can see) */
  good = good && seccomp_rule_add(filter, SCMP_ACT_ERRNO(ENOSYS), SCMP_SYS(clone3), 0) == 0;
  good = good && seccomp_rule_add(filter, SCMP_ACT_ALLOW, SCMP_SYS(clone), 1,
                                  SCMP_A0(SCMP_CMP_MASKED_EQ, CLONE_THREAD | CLONE_VM, CLONE_THREAD | CLONE_VM)) == 0;
  /* the meter */
  for (int i = 0; good && i < USB_REQUESTS_COUNT; ++i)
    good = seccomp_rule_add(filter, SCMP_ACT_ALLOW, SCMP_SYS(ioctl), 1, SCMP_A1(SCMP_CMP_EQ, USB_REQUESTS[i], 0)) == 0;
  good = good && seccomp_load(filter) == 0;
  if (filter)
    seccomp_release(filter);
  return good;
#else
  return true;
#endif
}

/* ----------------------------------------------------------------------------------------------------------- the meter */

/* Whether it is still there: a request that every device answers, after the time that the kernel takes to see that a
   cable was pulled out */
static bool there(void)
{
  unsigned char status[2];
  msec_sleep(300);
  usb_control(0x80, 0, 0, 0, status, 2, 1000);
  return !usb_gone();
}

/* What a result of the driver is, in a word of ERRORS (NULL: it is good). */
static const char* word_of(inst_code code)
{
  const bool i1 = g_meter.id->driver == METER_I1D3;
  const bool spyder = has_to_end();
  const bool hug = g_meter.id->driver == METER_COLORHUG || g_meter.id->driver == METER_COLORHUG2;
  const unsigned int why = code & inst_imask;
  if (usb_gone())
    return "gone";
  switch (code & inst_mask)
  {
    case inst_ok:
    case inst_notify:
    case inst_warning:
      return NULL;
    case inst_coms_fail:
      return there() ? "silent" : "gone";
    case inst_unknown_model:
    case inst_unexpected_reply:
    case inst_wrong_setup: /* (a Spyder that answers about another kind of display) */
    case inst_other_error: /* (one that the driver has no name for) */
      return "wrong";
    case inst_hardware_fail:
      /* (a ColorHug that nobody has written a matrix to for that kind of display) */
      return hug && why == COLORHUG_NO_CALIBRATION ? "unsupported" : "wrong";
    case inst_protocol_error:
      if (!there())
        return "gone";
      if (hug && why == COLORHUG_OVERFLOW_SENSOR)
        return "bright";
      if (i1 && (why == I1D3_UNKNOWN_UNLOCK || why == I1D3_UNLOCK_FAIL))
        return g_codes ? "locked" : "codes";
      return "wrong";
    case inst_misread:
      return (i1 && why == I1D3_TOOBRIGHT) || (spyder && why == SPYD2_TOOBRIGHT) ? "bright" : "misread";
    case inst_wrong_config:
      return "position";
    case inst_needs_cal:
      return "black";
    case inst_unsupported:
      return "unsupported";
    default:
      /* (no matrix can be worked out of the numbers of its memory) */
      return (i1 && (why == I1D3_INT_MATINV_FAIL || why == I1D3_TOO_FEW_CALIBSAMP)) || (spyder && why == SPYD2_CAL_FAIL) ? "wrong"
                                                                                                                         : "internal";
  }
}

/* Whether what it reads of nothing is to be measured, for it to be subtracted. (The Spyder of 2024 does it by itself for
   the kinds of display that it measures by itself.) */
static enum { BLACK_NO, BLACK_MAY, BLACK_MUST } black(void)
{
  if (g_meter.id->driver == METER_SPYDX)
    return BLACK_MUST;
  if (g_meter.id->driver == METER_SPYDX2 || g_meter.id->driver == METER_SPYD2024)
    return ((const spydX2*)g_meter.it)->usehl ? BLACK_NO : BLACK_MAY;
  return BLACK_NO;
}

/* The numbers that it says of itself, as a version: letters, digits and points */
static void version(const char* text)
{
  size_t n = 0;
  for (; *text && n + 1 < sizeof g_meter.version; ++text)
    if ((*text >= '0' && *text <= '9') || (*text >= 'a' && *text <= 'z') || (*text >= 'A' && *text <= 'Z') || *text == '.')
      g_meter.version[n++] = *text;
  g_meter.version[n] = 0;
}

static void who(void)
{
  char text[32] = "";
  switch (g_meter.id->driver)
  {
    case METER_I1D3:
    {
      static const char* const MAKES[] = {
          [i1d3_disppro] = "i1Display Pro, ColorChecker Display",
          [i1d3_munkdisp] = "ColorMunki Display",
          [i1d3_dpp_oem] = "i1Display Pro Plus, ColorChecker Display Plus",
          [i1d3_nec_ssp] = "NEC SpectraSensor Pro",
          [i1d3_quato_sh3] = "Quato Silver Haze 3",
          [i1d3_hp_dreamc] = "HP DreamColor",
          [i1d3_wacom_dc] = "Wacom Color Manager",
          [i1d3_tpa_1] = "Toshiba TPA-1",
          [i1d3_barco] = "Barco",
          [i1d3_crysta] = "PhotoCrysta",
          [i1d3_viewsonic_xri1] = "ViewSonic CS-XRi1",
      };
      const i1d3* p = (const i1d3*)g_meter.it;
      const i1d3_dtype make = p->stype == i1d3_unk ? p->btype : p->stype;
      g_meter.model = p->btype == i1d3_munkdisp ? "colormunki" : "i1d3";
      g_meter.name = (size_t)make < sizeof MAKES / sizeof MAKES[0] && MAKES[make] ? MAKES[make] : MAKES[i1d3_disppro];
      snprintf(text, sizeof text, "%.12s", p->firm_ver);
      break;
    }
    case METER_SPYD3:
    case METER_SPYD4:
    case METER_SPYD5:
      g_meter.model = g_meter.id->driver == METER_SPYD3 ? "spyder3" : g_meter.id->driver == METER_SPYD4 ? "spyder4" : "spyder5";
      g_meter.name = g_meter.id->driver == METER_SPYD3 ? "Spyder3" : g_meter.id->driver == METER_SPYD4 ? "Spyder4" : "Spyder5";
      snprintf(text, sizeof text, "%u.%u", ((const spyd2*)g_meter.it)->hwver, ((const spyd2*)g_meter.it)->fbits);
      break;
    case METER_SPYDX:
      g_meter.model = "spyderx";
      g_meter.name = "SpyderX";
      snprintf(text, sizeof text, "%u.%02u", ((const spydX*)g_meter.it)->hwvn[0], ((const spydX*)g_meter.it)->hwvn[1]);
      break;
    case METER_SPYDX2:
    case METER_SPYD2024:
      g_meter.model = g_meter.id->driver == METER_SPYDX2 ? "spyderx2" : "spyder2024";
      g_meter.name = g_meter.id->driver == METER_SPYDX2 ? "SpyderX2" : "Spyder, SpyderPro";
      snprintf(text, sizeof text, "%u.%02u", ((const spydX2*)g_meter.it)->hwvn[0], ((const spydX2*)g_meter.it)->hwvn[1]);
      break;
    case METER_COLORHUG:
    case METER_COLORHUG2:
    {
      const colorhug* p = (const colorhug*)g_meter.it;
      g_meter.model = g_meter.id->driver == METER_COLORHUG ? "colorhug" : "colorhug2";
      g_meter.name = g_meter.id->driver == METER_COLORHUG ? "ColorHug" : "ColorHug2";
      snprintf(text, sizeof text, "%u.%u.%u", (unsigned int)p->maj & 0xffff, (unsigned int)p->min & 0xffff, (unsigned int)p->uro & 0xffff);
      break;
    }
  }
  version(text);
}

/* the word of a kind of display of a driver, by what it says of it (NULL: not one to measure a display with) */
static const char* kind(const char* description)
{
  static const char* const WORDS[][2] = {
      {"Non-Refresh display", "any"}, /* i1Display Pro: for any, by its filters alone. Spyder 3: the one that it has */
      {"Generic Non-Refresh Display", "any"}, /* Spyder 4 and 5 */
      {"General", "lcd-ccfl"},
      {"LCD, CCFL Backlight", "lcd-ccfl"},
      {"Standard LED", "lcd"},
      {"LCD, White LED Backlight", "lcd"},
      {"Wide Gamut LED", "lcd-wide"},
      {"GB LED", "lcd-gb"},
      {"High Brightness", "lcd-bright"},
      {"Mini-LED", "mini-led"},
      {"OLED", "oled"},
      {"Projector", "lamp"},
  };
  for (size_t i = 0; i < sizeof WORDS / sizeof WORDS[0]; ++i)
    if (strcmp(description, WORDS[i][0]) == 0)
      return WORDS[i][1];
  return NULL;
}

static bool list_types(void)
{
  int count = 0;
  inst_disptypesel* list = NULL;
  g_typeCount = 0;
  g_meter.first = -1;
  if (g_meter.it->get_disptypesel(g_meter.it, &count, &list, 1, 0) != inst_ok)
    return false;
  for (int i = 0; i < count && g_typeCount < (int)(sizeof g_types / sizeof g_types[0]); ++i)
  {
    const char* word = kind(list[i].desc);
    if (!word)
      continue;
    if (list[i].flags & inst_dtflags_default)
      g_meter.first = i, g_meter.chosen = g_typeCount;
    g_types[g_typeCount].word = word;
    g_types[g_typeCount].name = list[i].desc;
    g_types[g_typeCount].index = i;
    g_types[g_typeCount++].light = -1;
  }
  if (g_meter.first < 0)
    return false;
  if (g_meter.can & inst2_ccss)
    for (int i = 0; i < KNOWN_LIGHTS_COUNT && g_typeCount < (int)(sizeof g_types / sizeof g_types[0]); ++i)
    {
      g_types[g_typeCount].word = KNOWN_LIGHTS[i].word;
      g_types[g_typeCount].name = KNOWN_LIGHTS[i].name;
      g_types[g_typeCount].index = g_meter.first;
      g_types[g_typeCount++].light = i;
    }
  return true;
}

/* What a Spyder 3, 4 or 5 makes of the X, Y and Z that it saw first, by a matrix that its maker measured for how far it is
   from a straight line: whether that is near what it should be. (cd/m2: what is not straight depends on how much there is) */
static bool stays(const double first[3], const double true_one[3])
{
  const spyd2* p = (const spyd2*)g_meter.it;
  const double x = first[0], y = first[1], z = first[2];
  const double powers[9] = {x, y, z, x * y, x * z, y * z, x * x, y * y, z * z};
  for (int i = 0; i < 3; ++i)
  {
    double said = 0.0;
    for (int j = 0; j < 9; ++j)
      said += p->cal_B[1][i][j] * powers[j];
    if (!(fabs(said - true_one[i]) < 60.0))
      return false;
  }
  return true;
}

/* The same of a Spyder 3, whose memory has no sum and does not say how its sensors see, only what to make of them: that
   something comes out of them for each of X, Y and Z, that nothing is near nothing, and that a white stays where it is. */
static bool spyder3_sees(void)
{
  static const double NOTHING[3] = {0.0, 0.0, 0.0}, WHITE[3] = {95.0, 100.0, 109.0};
  const spyd2* p = (const spyd2*)g_meter.it;
  double dark[3];
  for (int i = 0; i < 3; ++i)
  {
    double most = 0.0;
    for (int j = 0; j < 9; ++j)
    {
      if (!isfinite(p->cal_A[1][i][j]) || fabs(p->cal_A[1][i][j]) > 1e3)
        return false;
      if (j > 1) /* (the first one is what there is without light, and there is no second sensor) */
        most = fmax(most, p->cal_A[1][i][j]);
    }
    if (!(most > 0.0))
      return false;
    dark[i] = p->cal_A[1][i][0];
  }
  return stays(dark, NOTHING) && stays(WHITE, WHITE);
}

/* The same of a Spyder 4 or 5, whose seven sensors are read from its memory too, and the matrix that they make. */
static bool spyder_sees(void)
{
  const spyd2* p = (const spyd2*)g_meter.it;
  for (int j = 0; j < 7; ++j)
    for (int i = 0; i < p->sens[j].spec_n; ++i)
      if (!isfinite(p->sens[j].spec[i]) || fabs(p->sens[j].spec[i]) > 1e9)
        return false;
  for (int k = 0; k < KNOWN_LIGHTS_COUNT; ++k)
  {
    xspect light[KNOWN_LIGHT_SPECTRA];
    known_light_spectra(k, 0, light);
    double white[3], first[3] = {0.0};
    spectrum_to_xyz(&light[3], NULL, white);
    const double scale = 100.0 / white[1];
    for (int j = 0; j < 7; ++j)
    {
      const double seen = scale * spectrum_through(&light[3], &p->sens[j]);
      for (int i = 0; i < 3; ++i)
        first[i] += p->cal_A[1][i][j + 2] * seen;
    }
    for (int i = 0; i < 3; ++i)
      white[i] *= scale;
    if (!stays(first, white))
      return false;
  }
  return true;
}

/* Whether what an i1Display says of itself is a meter: how it sees each wavelength is read from its memory, whose own sum
   some of them have wrong, and every reading is worked out from it. Its sensors must see light, and the white of any kind
   of display must come out of them near what it is. */
static bool sees(void)
{
  if (g_meter.id->driver == METER_SPYD3)
    return spyder3_sees();
  if (has_to_end())
    return spyder_sees();
  if (g_meter.id->driver != METER_I1D3)
    return true;
  i1d3* p = (i1d3*)g_meter.it;
  for (int j = 0; j < 3; ++j)
    for (int i = 0; i < p->sens[j].spec_n; ++i)
      if (!isfinite(p->sens[j].spec[i]) || !isfinite(p->ambi[j].spec[i]) || fabs(p->sens[j].spec[i]) > 1e9)
        return false;
  for (int j = 0; j < 3; ++j)
    if (!(p->black[j] >= 0.0 && p->black[j] < 100.0)) /* (Hz: some hundredths of one) */
      return false;
  for (int k = 0; k < KNOWN_LIGHTS_COUNT; ++k)
  {
    xspect light[KNOWN_LIGHT_SPECTRA];
    double white[3], seen[3], said[3];
    known_light_spectra(k, 0, light);
    spectrum_to_xyz(&light[3], NULL, white);
    spectrum_to_xyz(&light[3], p->sens, seen);
    const double y = white[1];
    for (int i = 0; i < 3; ++i)
    {
      said[i] = p->emis_cal[i][0] * seen[0] + p->emis_cal[i][1] * seen[1] + p->emis_cal[i][2] * seen[2];
      said[i] /= 0.683002; /* (the sensors' own are not lumens) */
      if (!(fabs(said[i] - white[i]) < 0.35 * y))
        return false;
    }
  }
  return true;
}

/* The codes that an i1Display asks for before it does anything else. They come from the player, that has them from the
   package of ArgyllCMS if its owner said so. Nothing of them is written anywhere, and they are forgotten once it is open. */
#define MOST_CODES 20
#define MOST_CODES_BYTES 1024

/* a word of the line up to a character, which goes too; false: it is not there */
static bool upto(const char** at, char end, char* out, size_t size)
{
  size_t n = 0;
  while (**at && **at != end && n + 1 < size)
    out[n++] = *(*at)++;
  out[n] = 0;
  if (**at != end || n == 0)
    return false;
  ++*at;
  return true;
}

static bool code_kind(const char* word, i1d3_dtype* out)
{
  static const struct
  {
    const char* word;
    i1d3_dtype kind;
  } KINDS[] = {
      {"disppro", i1d3_disppro},   {"munkdisp", i1d3_munkdisp}, {"dpp_oem", i1d3_dpp_oem},     {"nec_ssp", i1d3_nec_ssp},
      {"quato_sh3", i1d3_quato_sh3}, {"hp_dreamc", i1d3_hp_dreamc}, {"wacom_dc", i1d3_wacom_dc}, {"tpa_1", i1d3_tpa_1},
      {"barco", i1d3_barco},       {"crysta", i1d3_crysta},     {"viewsonic_xri1", i1d3_viewsonic_xri1}, {"unk", i1d3_unk},
  };
  for (size_t i = 0; i < sizeof KINDS / sizeof KINDS[0]; ++i)
    if (strcmp(KINDS[i].word, word) == 0)
    {
      *out = KINDS[i].kind;
      return true;
    }
  return false;
}

/* a half of one: eight digits, not all of them zeros */
static bool code_half(const char* text, unsigned int* out)
{
  *out = 0;
  for (int i = 0; i < 8; ++i)
  {
    const char c = text[i];
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
      return false;
    *out = *out << 4 | (unsigned int)(c <= '9' ? c - '0' : c - 'a' + 10);
  }
  return text[8] == 0 && *out != 0;
}

/* How many there are in a text (0: it is not one). In each line, what the meter is once it opens with it (its kind, and
   the maker that it is sold by, as code_kind() has them) and the two halves of the code, in eight hexadecimal digits */
static int read_codes(const char* text, i1d3_code out[MOST_CODES])
{
  int count = 0;
  char base[16], maker[16], first[9], second[9];
  for (; *text; ++count)
    if (count == MOST_CODES || !upto(&text, ' ', base, sizeof base) || !upto(&text, ' ', maker, sizeof maker) ||
        !upto(&text, ' ', first, sizeof first) || !upto(&text, '\n', second, sizeof second) ||
        !code_kind(base, &out[count].btype) || !code_kind(maker, &out[count].stype) ||
        (out[count].btype != i1d3_disppro && out[count].btype != i1d3_munkdisp) ||
        !code_half(first, &out[count].key[0]) || !code_half(second, &out[count].key[1]))
      return 0;
  return count;
}

static void command_codes(const char* text)
{
  char* end;
  const long size = strtol(text, &end, 10);
  if (end == text || *end || size <= 0 || size > MOST_CODES_BYTES || g_codes || g_meter.it)
    _exit(1); /* (what follows would be taken for lines) */
  char data[MOST_CODES_BYTES + 1];
  i1d3_code codes[MOST_CODES];
  if (!bytes(data, (size_t)size))
    _exit(1);
  data[size] = 0;
  g_codes = strlen(data) == (size_t)size ? read_codes(data, codes) : 0;
  const bool good = g_codes > 0 && i1d3_set_codes(codes, g_codes) == 0;
  explicit_bzero(data, sizeof data);
  explicit_bzero(codes, sizeof codes);
  good ? say("ok") : refuse("codes");
}

static const char* choose(int which);

static void command_open(void)
{
  if (g_meter.it)
    _exit(1); /* once: another meter is another connection's */
  const struct meter_id* id = NULL;
  enum usb_opened how;
  /* (the program of the connection before may still be ending what its meter was reading: has_to_end()) */
  const long long until = clock_ms() + SECONDS_TO_END * 1000 / SLEEPS_FASTER;
  while ((how = usb_open(&id)) == USB_BUSY && id && id->controlled && clock_ms() < until)
    msec_sleep(250);
  switch (how)
  {
    case USB_OPENED:
      break;
    case USB_BUSY:
      return refuse("busy");
    case USB_WRONG:
      return refuse("wrong");
    default:
      return refuse("none");
  }
  if (!shut_in())
  {
    refuse("internal");
    _exit(1);
  }

  /* (whatever goes wrong from here on, this program is done: the device is open, and it can open no other) */
  __atomic_store_n(&g_meter.id, id, __ATOMIC_RELEASE);
  const char* wrong = NULL;
  g_meter.it = driver_new(id);
  if (!g_meter.it)
    wrong = "internal";
  if (!wrong)
    wrong = word_of(g_meter.it->init_coms(g_meter.it, baud_nc, fc_nc, 5.0));
  if (!wrong)
    wrong = word_of(g_meter.it->init_inst(g_meter.it));
  i1d3_set_codes(NULL, 0);
  if (!wrong && !sees())
    wrong = "wrong";
  if (!wrong)
    wrong = word_of(g_meter.it->get_set_opt(g_meter.it, inst_opt_trig_prog));
  if (!wrong)
    wrong = word_of(g_meter.it->set_mode(g_meter.it, inst_mode_emis_spot));
  if (wrong)
  {
    refuse(wrong);
    _exit(0);
  }
  inst_mode modes = inst_mode_none;
  g_meter.it->capabilities(g_meter.it, &modes, &g_meter.can, NULL);
  /* (a Spyder 5 Express has no sensor for the room, and says it as any other: what it would read is that it is dark) */
  g_meter.ambient = IMODETST(modes, inst_mode_emis_ambient) && !has_to_end();
  who();
  if (!list_types())
  {
    refuse("internal");
    _exit(1);
  }
  if ((wrong = choose(g_meter.chosen)))
  {
    refuse(wrong);
    _exit(0);
  }
  static const char* const BLACKS[] = {[BLACK_NO] = "no", [BLACK_MAY] = "may", [BLACK_MUST] = "must"};
  say("ok model=%s black=%s ambient=%d lights=%d version=%s name=%s", g_meter.model, BLACKS[black()], g_meter.ambient,
      (g_meter.can & inst2_ccss) != 0, g_meter.version[0] ? g_meter.version : "?", g_meter.name);
}

static void command_types(void)
{
  for (int i = 0; i < g_typeCount; ++i)
    say("type %d %s %s", i, g_types[i].word, g_types[i].name);
  say("ok %d", g_meter.chosen);
}

/* As much light in each of them as in the others: one with lines and one without have not the same area */
static bool level(xspect* light, int count, double sum)
{
  double most = 0.0;
  for (int k = 0; k < count; ++k)
  {
    double xyz[3];
    spectrum_to_xyz(&light[k], NULL, xyz);
    most = fmax(most, xyz[0] + xyz[1] + xyz[2]);
  }
  for (int k = 0; k < count && most > 0.0; ++k)
    for (int i = 0; i < light[k].spec_n; ++i)
      light[k].spec[i] *= sum / most;
  return most > 0.0;
}

/* A Spyder 4 or 5 has seven sensors, and three lights of one display say nothing of what to do with the other four:
   fitted to them alone, a laser 4 nm from where it was expected would be read as another colour, and a display that is
   not of the kind that somebody chose as anything at all. So it is given several displays of that kind, and those of
   every other kind for a tenth; all of them for the same when nobody says which it is.
   light: the one of KNOWN_LIGHTS, or -1. file: the spectra of a file, in the place of that kind. */
static const char* spyder_choose(int light, const xspect* file, int count)
{
  enum { EACH = KNOWN_LIGHT_MOVES * KNOWN_LIGHT_SPECTRA };
  xspect* spectra = malloc((size_t)(KNOWN_LIGHTS_COUNT * EACH + count) * sizeof *spectra);
  if (!spectra)
    return "internal";
  const bool told = light >= 0 || count;
  int at = 0;
  for (int i = 0; i < KNOWN_LIGHTS_COUNT; ++i)
    for (int move = 0; move < KNOWN_LIGHT_MOVES; ++move)
    {
      const int first = at;
      known_light_spectra(i, move, &spectra[at]);
      for (at += 3; at > first;)
        level(&spectra[--at], 1, told && i != light ? 0.1 : 1.0);
      at += KNOWN_LIGHT_SPECTRA;
      for (int nm = 0; nm < spectra[first].spec_n; ++nm)
        spectra[at - 1].spec[nm] = spectra[first].spec[nm] + spectra[first + 1].spec[nm] + spectra[first + 2].spec[nm];
    }
  if (count)
  {
    /* (three of them for as much as the many of a kind) */
    memcpy(&spectra[at], file, (size_t)count * sizeof *spectra);
    level(&spectra[at], count, 3.0 * sqrt((double)EACH / count));
  }
  const char* wrong = word_of(g_meter.it->col_cal_spec_set(g_meter.it, disptech_unknown, spectra, at + count));
  free(spectra);
  return wrong;
}

static const char* choose(int which)
{
  const char* wrong = word_of(g_meter.it->set_disptype(g_meter.it, g_types[which].index));
  if (!wrong && has_to_end() && (g_meter.can & inst2_ccss))
    wrong = spyder_choose(g_types[which].light, NULL, 0);
  else if (!wrong && g_types[which].light >= 0)
  {
    xspect spectra[KNOWN_LIGHT_SPECTRA];
    known_light_spectra(g_types[which].light, 0, spectra);
    wrong = word_of(g_meter.it->col_cal_spec_set(g_meter.it, disptech_unknown, spectra, KNOWN_LIGHT_SPECTRA));
  }
  if (!wrong)
    g_meter.chosen = which;
  return wrong;
}

static void command_type(const char* text)
{
  char* end;
  const long which = strtol(text, &end, 10);
  if (end == text || *end || which < 0 || which >= g_typeCount)
    return refuse("unsupported");
  const char* wrong = choose((int)which);
  wrong ? refuse(wrong) : say("ok");
}

/* Whether a matrix says that it is of this meter: one of another make is worse than none */
static bool of_this_meter(const char* instrument)
{
  switch (g_meter.id->driver)
  {
    case METER_I1D3:
      return strstr(instrument, "i1 DisplayPro") || strstr(instrument, "i1 Display Pro") || strstr(instrument, "ColorMunki Display") ||
             strstr(instrument, "i1Display3") || strstr(instrument, "i1d3");
    case METER_SPYD3:
      return strstr(instrument, "Spyder3") != NULL;
    case METER_SPYD4:
      return strstr(instrument, "Spyder4") != NULL;
    case METER_SPYD5:
      return strstr(instrument, "Spyder5") != NULL;
    case METER_SPYDX:
      return strstr(instrument, "SpyderX") && !strstr(instrument, "SpyderX2");
    case METER_SPYDX2:
      return strstr(instrument, "SpyderX2") != NULL;
    case METER_SPYD2024:
      return strstr(instrument, "Spyder 2024") || strstr(instrument, "Spyder2024");
    case METER_COLORHUG:
      return strstr(instrument, "ColorHug") && !strstr(instrument, "ColorHug2");
    case METER_COLORHUG2:
      return strstr(instrument, "ColorHug2") != NULL;
  }
  return false;
}

static const char* correct(struct correction* c, const char** why)
{
  if (!c->matrix)
  {
    if (!(g_meter.can & inst2_ccss))
    {
      *why = "it has spectra, and this meter does not say how it sees them: it takes a matrix (.ccmx)";
      return "file";
    }
    const char* wrong = word_of(g_meter.it->set_disptype(g_meter.it, g_meter.first));
    if (!wrong && has_to_end())
      return spyder_choose(-1, c->spectra, c->count);
    return wrong ? wrong : word_of(g_meter.it->col_cal_spec_set(g_meter.it, disptech_unknown, c->spectra, c->count));
  }
  if (!(g_meter.can & inst2_ccmx))
    return "unsupported";
  if (!of_this_meter(c->instrument))
  {
    *why = "it was made for another meter";
    return "file";
  }
  int count = 0;
  inst_disptypesel* list = NULL;
  const char* wrong = word_of(g_meter.it->get_disptypesel(g_meter.it, &count, &list, 1, 0));
  if (wrong)
    return wrong;
  int over = -1;
  for (int i = 0; i < count && over < 0; ++i)
    if (list[i].cbid == (c->base ? c->base : 1)) /* (1 is what every one of them is made over, unless it says another) */
      over = i;
  if (over < 0)
  {
    *why = "it was made over a kind of display that this meter has not got";
    return "file";
  }
  wrong = word_of(g_meter.it->set_disptype(g_meter.it, over));
  return wrong ? wrong : word_of(g_meter.it->col_cor_mat(g_meter.it, disptech_unknown, list[over].cbid, c->m));
}

static void command_correction(const char* text)
{
  char* end;
  const long size = strtol(text, &end, 10);
  if (end == text || *end || size <= 0 || size > CORRECTION_MOST_BYTES)
    _exit(1); /* (what follows would be taken for lines) */
  unsigned char* data = malloc((size_t)size);
  if (!data || !bytes(data, (size_t)size))
    _exit(1);
  struct correction c;
  const char* why = "";
  const char* wrong = correction_read(data, (size_t)size, &c, &why) ? NULL : "file";
  free(data);
  if (!wrong)
  {
    wrong = correct(&c, &why);
    if (wrong)
      choose(g_meter.chosen); /* as it was */
  }
  if (!wrong)
    say("ok %s %s", c.matrix ? "matrix" : "spectra", c.name);
  else if (strcmp(wrong, "file") == 0)
    say("error file %s", why);
  else
    refuse(wrong);
  correction_free(&c);
}

/* Whether three numbers can be the light of a display: finite, no more than any display gives, and, where there is
   enough of it to say, a colour that there is */
static bool possible(const double xyz[3])
{
  for (int i = 0; i < 3; ++i)
    if (!isfinite(xyz[i]) || xyz[i] < -5.0 || xyz[i] > 100000.0)
      return false;
  if (xyz[1] > 20000.0)
    return false;
  const double sum = xyz[0] + xyz[1] + xyz[2];
  if (sum < 3.0)
    return true; /* (in the dark its noise is of any colour) */
  /* (a meter without the correction of a display puts a laser's colour a little outside of the ones there are,
     up to 0.09 away) */
  const double x = xyz[0] / sum, y = xyz[1] / sum;
  return xyz[1] > 0.0 && x > -0.06 && y > -0.06 && x < 0.85 && y < 0.95 && x + y < 1.10;
}

static const char* measure(double xyz[3], long long* took)
{
  const char* wrong = NULL;
  for (int again = 0; again < 2; ++again)
  {
    ipatch value;
    memset(&value, 0, sizeof value);
    const long long start = clock_ms();
    wrong = word_of(g_meter.it->read_sample(g_meter.it, "HADES", &value, instNoClamp));
    *took = clock_ms() - start;
    memcpy(xyz, value.XYZ, sizeof value.XYZ);
    if (wrong && strcmp(wrong, "misread") == 0)
      continue; /* once more */
    if (!wrong && (!value.XYZ_v || !possible(xyz)))
      wrong = "impossible";
    break;
  }
  return wrong;
}

static void command_read(void)
{
  double xyz[3];
  long long took;
  if (black() == BLACK_MUST && !g_meter.blacked)
    return refuse("black");
  const char* wrong = measure(xyz, &took);
  wrong ? refuse(wrong) : say("xyz %.7g %.7g %.7g %lld", xyz[0], xyz[1], xyz[2], took);
}

/* The Spyders read a little more than nothing with their opening covered. How much is subtracted from each reading; so
   it must not be the light of a display, nor that of the room. */
static void command_black(void)
{
  if (black() == BLACK_NO)
    return refuse("unsupported");
  /* how it was, to go back to it: a wrong black makes every reading wrong */
  spydX* const x = g_meter.id->driver == METER_SPYDX ? (spydX*)g_meter.it : NULL;
  spydX2* const x2 = x ? NULL : (spydX2*)g_meter.it;
  int before[8] = {0};
  _Static_assert(sizeof x->bcal <= sizeof before && sizeof x2->bcal <= sizeof before, "room for what is subtracted");
  x ? memcpy(before, x->bcal, sizeof x->bcal) : memcpy(before, x2->bcal, sizeof x2->bcal);
  x ? memset(x->bcal, 0, sizeof x->bcal) : memset(x2->bcal, 0, sizeof x2->bcal);

  double xyz[3];
  long long took;
  const char* wrong = measure(xyz, &took);
  if (!wrong && (fabs(xyz[1]) > 0.5 || fabs(xyz[0]) > 1.0 || fabs(xyz[2]) > 1.0))
    wrong = "light";
  inst_cal_type what = inst_calt_emis_offset;
  inst_cal_cond where = inst_calc_man_em_dark;
  inst_calc_id_type unused = inst_calc_id_none;
  char id[CALIDLEN] = "";
  if (!wrong)
    wrong = word_of(g_meter.it->calibrate(g_meter.it, &what, &where, &unused, id));
  if (wrong)
  {
    x ? memcpy(x->bcal, before, sizeof x->bcal) : memcpy(x2->bcal, before, sizeof x2->bcal);
    return refuse(wrong);
  }
  g_meter.blacked = true;
  say("ok");
}

static void command_ambient(void)
{
  if (!g_meter.ambient)
    return refuse("unsupported");
  double xyz[3] = {0};
  long long took = 0;
  const char* wrong = word_of(g_meter.it->set_mode(g_meter.it, inst_mode_emis_ambient));
  if (!wrong)
    wrong = measure(xyz, &took);
  const char* back = word_of(g_meter.it->set_mode(g_meter.it, inst_mode_emis_spot));
  if (!wrong)
    wrong = back;
  wrong ? refuse(wrong) : say("lux %.7g %lld", fmax(xyz[1], 0.0), took);
}

int main(void)
{
  prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
  prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);
  signal(SIGPIPE, SIG_IGN);
  mallopt(M_ARENA_MAX, 1); /* (the second thread would ask how many processors there are, in a file) */

  pthread_t watcher;
  if (pthread_create(&watcher, NULL, watch, NULL) != 0)
    return 1;
  say("hades-meter 1");

  char line[MOST_LINE];
  while (line_of(line))
  {
    waiting(true);
    if (strcmp(line, "open") == 0)
      command_open();
    else if (strncmp(line, "codes ", 6) == 0)
      command_codes(line + 6);
    else if (!g_meter.it)
      _exit(1); /* nothing else means anything before */
    else if (strcmp(line, "types") == 0)
      command_types();
    else if (strncmp(line, "type ", 5) == 0)
      command_type(line + 5);
    else if (strncmp(line, "correction ", 11) == 0)
      command_correction(line + 11);
    else if (strcmp(line, "black") == 0)
      command_black();
    else if (strcmp(line, "read") == 0)
      command_read();
    else if (strcmp(line, "ambient") == 0)
      command_ambient();
    else
      _exit(1);
    waiting(false);
  }
  /* (not exit(): the drivers' own thread is still there, and nothing is left to be written) */
  _exit(0);
}
