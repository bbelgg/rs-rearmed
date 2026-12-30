// msvcr100's clock and calendar, native (win32_crt.c says how, and by whose rules): 64-bit times from 1970 to the end of
// the year 3000.
//
// The time zone is the CRT's own reading of it, asked once (_tzset, then _get_timezone, _get_daylight): the seam's
// GetTimeZoneInformation gives the host's offset with no rule for summer time (win32_kernel32.c). Where it has one, from
// a TZ variable, the local times are the CRT's.
#include <string.h>
#include <time.h>

#include "rc32_x87.h"
#include "win32_crt.h"
#include "win32_crtown.h"

#define DAY 86400
#define TIME_MAX_ 32535215999ll  // 3000-12-31 23:59:59, the last the CRT takes

typedef struct { int32_t sec, min, hour, mday, mon, year, wday, yday, isdst; } crt_tm;

// The days from 1970-01-01 to the first of March of year y (the year begun in March: the leap day is its last)
static int64_t march(int64_t y) { return y * 365 + y / 4 - y / 100 + y / 400 - 719468; }
static void split(int64_t t, crt_tm *r) {  // t from -DAY on
  int64_t days = t >= 0 ? t / DAY : -1, s = t - days * DAY;
  int64_t y = (days + 719468) * 400 / 146097;  // the March year, or one more
  while (march(y) > days) y--;
  while (march(y + 1) <= days) y++;
  int d = (int)(days - march(y)), m = (5 * d + 2) / 153;  // March is 0
  r->sec = (int32_t)(s % 60);
  r->min = (int32_t)(s / 60 % 60);
  r->hour = (int32_t)(s / 3600);
  r->mday = d - (153 * m + 2) / 5 + 1;
  r->mon = m < 10 ? m + 2 : m - 10;
  y += r->mon < 2;
  r->year = (int32_t)(y - 1900);
  r->wday = (int32_t)((days + 11) % 7);  // (1970-01-01 was a Thursday, 4)
  r->yday = (int32_t)(days - (march(y - 1) + 306));  // (the first of January is 306 days after the first of March)
  r->isdst = 0;
}
// The seconds from 1970 of a date: its month in range, the rest any number
static int64_t join(const crt_tm *r) {
  int64_t y = (int64_t)r->year + 1900 - (r->mon < 2), m = r->mon < 2 ? r->mon + 10 : r->mon - 2;
  return ((march(y) + (153 * m + 2) / 5 + r->mday - 1) * 24 + r->hour) * 3600 + (int64_t)r->min * 60 + r->sec;
}

// The CRT's time zone: the seconds to add to a local time for UTC. 0: it has a rule for summer time
static int zone(rc_ctx *c, int32_t *west) {
  static int known;
  static int32_t secs;
  int k = __atomic_load_n(&known, __ATOMIC_ACQUIRE);
  if (!k) {
    uint32_t base = rc32_image_base("msvcr100.dll"), at = (uint32_t)c->r[4] - 64, v[2] = {0, 1}, a[2] = {at, at + 4};
    uint32_t set = rc32_image_export(base, "_tzset"), tz = rc32_image_export(base, "_get_timezone"),
             day = rc32_image_export(base, "_get_daylight");
    uint32_t esp = (uint32_t)c->r[4];
    if (!set || !tz || !day) return 0;
    c->r[4] = esp - 128;  // (the two answers below the caller's frame, above the calls')
    rc32_call(c, set, 0, 0, 0, 0, 0);
    rc32_call(c, tz, a, 1, 0, 0, 0);
    rc32_call(c, day, a + 1, 1, 0, 0, 0);
    memcpy(v, RC32_H(at), 8);
    c->r[4] = esp;
    secs = (int32_t)v[0];
    __atomic_store_n(&known, k = v[1] ? 2 : 1, __ATOMIC_RELEASE);
  }
  *west = secs;
  return k == 1;
}

// The struct a thread's last _gmtime64 or _localtime64 filled: one for both, as the CRT's is
static uint32_t own_tm(void) {
  static __thread uint32_t at;
  if (!at) at = w32_galloc(sizeof(crt_tm));
  return at;
}
static int into(rc_ctx *c, uint32_t to, int64_t t, uint32_t result) {
  if (!to) return 0;
  crt_tm r;
  split(t, &r);
  memcpy(RC32_H(to), &r, sizeof r);
  return w32_crt_i(c, result);
}
static int64_t time_at(uint32_t g) { int64_t t; memcpy(&t, RC32_H(g), 8); return t; }
static int w_tm0(rc_ctx *c, w32_crt_area *a) { a[0] = (w32_crt_area){A(0), A(0) ? sizeof(crt_tm) : 0}; return 1; }

CRT_FN(_gmtime64, 't', 0) {
  if (!A(0) || time_at(A(0)) < 0 || time_at(A(0)) > TIME_MAX_) return 0;
  return into(c, own_tm(), time_at(A(0)), own_tm());
}
CRT_FN(_gmtime64_s, 'i', w_tm0) {
  if (!A(0) || !A(1) || time_at(A(1)) < 0 || time_at(A(1)) > TIME_MAX_) return 0;
  return into(c, A(0), time_at(A(1)), 0);
}
static int local(rc_ctx *c, uint32_t to, uint32_t at, uint32_t result) {
  int32_t west;
  if (!at || time_at(at) < 0 || time_at(at) > TIME_MAX_ - DAY || !zone(c, &west)) return 0;
  return into(c, to, time_at(at) - west, result);
}
CRT_FN(_localtime64, 't', 0) { return local(c, own_tm(), A(0), own_tm()); }
CRT_FN(_localtime64_s, 'i', w_tm0) { return A(0) && local(c, A(0), A(1), 0); }

// mktime: the struct's date, whatever its fields, as a time; and the struct put right
static int make(rc_ctx *c, int32_t west) {
  if (!A(0)) return 0;
  crt_tm r;
  memcpy(&r, RC32_H(A(0)), sizeof r);
  if (r.year < 70 || r.year > 1090 || r.mon < 0 || r.mon > 11 || r.isdst > 0) return 0;
  int64_t t = join(&r) + west;
  if (t < 0 || t > TIME_MAX_ - DAY) return 0;
  split(t - west, &r);
  memcpy(RC32_H(A(0)), &r, sizeof r);
  return w32_crt_q(c, (uint64_t)t);
}
CRT_FN(_mktime64, 'q', w_tm0) {
  int32_t west;
  return zone(c, &west) && make(c, west);
}
CRT_FN(_mkgmtime64, 'q', w_tm0) { return make(c, 0); }

CRT_FN(_difftime64, 'd', 0) {  // (end, start)
  int64_t e = (int64_t)(A(0) | (uint64_t)A(1) << 32), s = (int64_t)(A(2) | (uint64_t)A(3) << 32);
  if (e < 0 || s < 0) return 0;
  rc87_push(c, (double)(e - s));
  return 1;
}

static int64_t now(int *ms) {
  struct timespec t;
  clock_gettime(CLOCK_REALTIME, &t);
  if (ms) *ms = (int)(t.tv_nsec / 1000000);
  return t.tv_sec;
}
CRT_FN(_time64, 'v', 0) {
  int64_t t = now(0);
  if (A(0)) memcpy(RC32_H(A(0)), &t, 8);
  return w32_crt_q(c, (uint64_t)t);
}
// _ftime64(where), _ftime64_s: the time, its milliseconds, the zone in minutes west, and whether it is summer time there
CRT_FN(_ftime64_s, 'v', 0) {
  int32_t west;
  if (!A(0) || !zone(c, &west)) return 0;
  int ms;
  int64_t t = now(&ms);
  int16_t rest[3] = {(int16_t)ms, (int16_t)(west / 60), 0};
  memcpy(RC32_H(A(0)), &t, 8);
  memcpy(RC32_H(A(0) + 8), rest, 6);
  return w32_crt_i(c, 0);
}
CRT_FN(_ftime64, 'v', 0) { return n__ftime64_s(c); }

// strftime(buffer, size, format, struct tm): the conversions that need no locale's order of a date, in the "C" locale's
// English; what doesn't fit, a field out of its range and any other conversion are the CRT's
static int w_strftime(rc_ctx *c, w32_crt_area *a) {
  a[0] = (w32_crt_area){A(0), !A(0) ? 0 : A(1) < 512 ? A(1) : 512};
  return 1;
}
CRT_FN(strftime, 'i', w_strftime) {
  static const char *const day[7] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
  static const char *const month[12] = {"January", "February", "March", "April", "May", "June", "July", "August",
                                        "September", "October", "November", "December"};
  if (!A(0) || !A(1) || !A(2) || !A(3)) return 0;
  crt_tm r;
  memcpy(&r, RC32_H(A(3)), sizeof r);
  if ((uint32_t)r.sec > 59 || (uint32_t)r.min > 59 || (uint32_t)r.hour > 23 || r.mday < 1 || r.mday > 31 ||
      (uint32_t)r.mon > 11 || (uint32_t)r.year > 1100 || (uint32_t)r.wday > 6 || (uint32_t)r.yday > 365) return 0;
  char t[512];
  uint32_t n = 0;
  for (const char *f = w32_crt_s(A(2)); *f; f++) {
    if (n > sizeof t - 32) return 0;
    if (*f != '%') { t[n++] = *f; continue; }
    int v = 0, w = 2;
    const char *name = 0;
    size_t most = 9;
    switch (*++f) {
      case 'a': name = day[r.wday]; most = 3; break;
      case 'A': name = day[r.wday]; break;
      case 'b': name = month[r.mon]; most = 3; break;
      case 'B': name = month[r.mon]; break;
      case 'p': name = r.hour < 12 ? "AM" : "PM"; break;
      case '%': name = "%"; break;
      case 'd': v = r.mday; break;
      case 'H': v = r.hour; break;
      case 'I': v = r.hour % 12 ? r.hour % 12 : 12; break;
      case 'j': v = r.yday + 1; w = 3; break;
      case 'm': v = r.mon + 1; break;
      case 'M': v = r.min; break;
      case 'S': v = r.sec; break;
      case 'w': v = r.wday; w = 1; break;
      case 'y': v = r.year % 100; break;
      case 'Y': v = r.year + 1900; w = 4; break;
      default: return 0;
    }
    if (name) {
      size_t l = strnlen(name, most);
      memcpy(t + n, name, l);
      n += (uint32_t)l;
    } else {
      for (int k = w; k--; v /= 10) t[n + (uint32_t)k] = (char)('0' + v % 10);
      n += (uint32_t)w;
    }
  }
  if (n >= A(1)) return 0;
  memcpy(RC32_H(A(0)), t, n);
  *w32_crt_s(A(0) + n) = 0;
  return w32_crt_i(c, n);
}

w32_crt_fn *const w32_crt_time[] = {CRT_ROW(_gmtime64), CRT_ROW(_gmtime64_s), CRT_ROW(_localtime64),
                                    CRT_ROW(_localtime64_s), CRT_ROW(_mktime64), CRT_ROW(_mkgmtime64),
                                    CRT_ROW(_difftime64), CRT_ROW(_time64), CRT_ROW(_ftime64), CRT_ROW(_ftime64_s),
                                    CRT_ROW(strftime), 0};

// --- what these leave to the pair, for our own (win32_crtown.c) -----------------------------------------------------------
// A time before 1970 is one for UTC down to half a day before it, as a zone may put it there; and the end is the year 3000's
// in the Pacific time, for UTC 13 hours after that
#define HALF 43200
#define LOCAL_END (TIME_MAX_ + 28800)
#define UTC_END (LOCAL_END + 46800)
static void split_as(int64_t t, int64_t here, crt_tm *r) {
  split(here, r);
  if (t < 0) r->wday = 4;  // (msvcr100's Thursday lasts a day and a half)
}
static int fills(rc_ctx *c, const char *name, uint32_t to, uint32_t at, int is_local) {  // errno's number, 0 when done
  if (!to) return (int)w32_own_refuse(c, name, W32_EINVAL, W32_EINVAL);
  memset(RC32_H(to), 0xff, sizeof(crt_tm));
  if (!at) return (int)w32_own_refuse(c, name, W32_EINVAL, W32_EINVAL);
  int64_t t = time_at(at);
  int32_t west = 0;
  if (is_local) zone(c, &west);
  if (t < (is_local ? 0 : -HALF) || t > (is_local ? LOCAL_END : UTC_END)) return w32_crt_errno(c, W32_EINVAL), W32_EINVAL;
  crt_tm r;
  split_as(t, t - west, &r);
  memcpy(RC32_H(to), &r, sizeof r);
  return 0;
}
W32_LEFT(_gmtime64) { w32_own_back(c, fills(c, "_gmtime64", own_tm(), A(0), 0) ? 0 : own_tm()); }
W32_LEFT(_gmtime64_s) { w32_own_back(c, (uint32_t)fills(c, "_gmtime64_s", A(0), A(1), 0)); }
W32_LEFT(_localtime64) { w32_own_back(c, fills(c, "_localtime64", own_tm(), A(0), 1) ? 0 : own_tm()); }
W32_LEFT(_localtime64_s) { w32_own_back(c, (uint32_t)fills(c, "_localtime64_s", A(0), A(1), 1)); }
static void makes(rc_ctx *c, const char *name, int is_local) {
  int64_t t = -1;
  int32_t west = 0;
  if (is_local) zone(c, &west);
  if (!A(0)) {
    w32_own_refuse(c, name, W32_EINVAL, 0);
  } else {
    crt_tm r;
    memcpy(&r, RC32_H(A(0)), sizeof r);
#define A_YEAR(y) ((y) >= 69 && (y) <= 1101)
    int good = A_YEAR(r.year);
    if (good && (uint32_t)r.mon > 11) {  // (the month put right is written, whatever comes of the rest)
      int m = r.mon % 12;
      r.year += r.mon / 12 - (m < 0), r.mon = m < 0 ? m + 12 : m;
      w32_wr32(A(0) + 16, (uint32_t)r.mon);
      good = A_YEAR(r.year);
    }
    if (good) {
      t = join(&r) + west;
      good = t >= (is_local ? 0 : -HALF) && t <= (is_local ? LOCAL_END : UTC_END);
    }
    if (!good) {
      t = -1;
      w32_crt_errno(c, W32_EINVAL);
    } else {
      split_as(t, t - west, &r);
      memcpy(RC32_H(A(0)), &r, sizeof r);
    }
  }
  c->r[2] = (uint32_t)((uint64_t)t >> 32);
  w32_own_back(c, (uint32_t)t);
}
W32_LEFT(_mktime64) { makes(c, "_mktime64", 1); }
W32_LEFT(_mkgmtime64) { makes(c, "_mkgmtime64", 0); }
W32_LEFT(_difftime64) {
  w32_crt_errno(c, W32_EINVAL);
  rc87_push(c, 0);
  w32_crt_ret(c);
}
W32_LEFT_REFUSES(_ftime64, W32_EINVAL, 0)
W32_LEFT_REFUSES(_ftime64_s, W32_EINVAL, W32_EINVAL)

// strftime, all of it
typedef struct { char *t; uint32_t n, room; int over; } text;
static void add(text *x, const char *s, size_t n) {  // as much as there is room for, the last 0's place too
  if (x->over) return;
  if (n >= x->room - x->n) x->over = 1, n = x->room - x->n;
  memcpy(x->t + x->n, s, n), x->n += (uint32_t)n;
}
static void add_number(text *x, int v, int w, int bare) {  // bare: '#', without the zeros before it
  char t[16];
  int k = 16;
  if (bare) {  // (the last ones that there is room for)
    for (uint32_t left = x->room - x->n; left > 1; left--)
      if (t[--k] = (char)('0' + v % 10), !(v /= 10)) break;
    memcpy(x->t + x->n, t + k, (size_t)(16 - k)), x->n += (uint32_t)(16 - k);
    return;
  }
  do t[--k] = (char)('0' + v % 10), v /= 10, w--;
  while (v || w > 0);
  if (16u - (unsigned)k >= x->room - x->n) x->over = 1;  // a whole number or nothing
  else add(x, t + k, (size_t)(16 - k));
}
// one conversion: 1, or 0 when it is none or its field is out of its range
static int convert(rc_ctx *c, text *x, char f, int bare, const crt_tm *r) {
  static const char *const day[7] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
  static const char *const month[12] = {"January", "February", "March", "April", "May", "June", "July", "August",
                                        "September", "October", "November", "December"};
  if (x->over) return 1;
#define IN(v, lo, hi) if ((v) < (lo) || (v) > (hi)) return 0
#define EACH(s) do { for (const char *q = s; *q; q++) if (*q == '%' ? !convert(c, x, *++q, bare, r) : (add(x, q, 1), 0)) return 0; } while (0)
  switch (f) {
    case 'a': IN(r->wday, 0, 6); add(x, day[r->wday], 3); break;
    case 'A': IN(r->wday, 0, 6); add(x, day[r->wday], strlen(day[r->wday])); break;
    case 'b': IN(r->mon, 0, 11); add(x, month[r->mon], 3); break;
    case 'B': IN(r->mon, 0, 11); add(x, month[r->mon], strlen(month[r->mon])); break;
    case 'p': IN(r->hour, 0, 23); add(x, r->hour < 12 ? "AM" : "PM", 2); break;
    case '%': add(x, "%", 1); break;
    case 'd': IN(r->mday, 1, 31); add_number(x, r->mday, 2, bare); break;
    case 'H': IN(r->hour, 0, 23); add_number(x, r->hour, 2, bare); break;
    case 'I': IN(r->hour, 0, 23); add_number(x, r->hour % 12 ? r->hour % 12 : 12, 2, bare); break;
    case 'j': IN(r->yday, 0, 365); add_number(x, r->yday + 1, 3, bare); break;
    case 'm': IN(r->mon, 0, 11); add_number(x, r->mon + 1, 2, bare); break;
    case 'M': IN(r->min, 0, 59); add_number(x, r->min, 2, bare); break;
    case 'S': IN(r->sec, 0, 59); add_number(x, r->sec, 2, bare); break;
    case 'w': IN(r->wday, 0, 6); add_number(x, r->wday, 1, bare); break;
    case 'U': case 'W': {  // the week of the year, from its first Sunday or Monday on
      IN(r->wday, 0, 6);
      IN(r->yday, 0, 365);
      int d = f == 'U' ? r->wday : (r->wday + 6) % 7;
      add_number(x, (r->yday + 7 - d) / 7, 2, bare);
      break;
    }
    case 'y': IN(r->year, 0, 0x7fffffff); add_number(x, r->year % 100, 2, bare); break;
    case 'Y': IN(r->year, -1900, 8099); add_number(x, r->year + 1900, 4, bare); break;
    case 'x':
      if (bare) {
        bare = 0;
        EACH("%A, %B %d, %Y");
      } else {
        EACH("%m/%d/%y");
      }
      break;
    case 'X': bare = 0; EACH("%H:%M:%S"); break;
    case 'c':
      if (!convert(c, x, 'x', bare, r)) return 0;
      add(x, " ", 1);
      return convert(c, x, 'X', bare, r);
    case 'z': case 'Z': {  // the zone's name, which has none for the summer (win32_kernel32.c)
      if (r->isdst) break;
      uint32_t esp = (uint32_t)c->r[4], at = (esp - 192) & ~15u;
      char t[100];
      c->r[4] = at - 16;
      w32_own_api(c, "kernel32.dll!GetTimeZoneInformation", 1, at);
      c->r[4] = esp;
      w32_wstr(at + 4, t, sizeof t);
      add(x, t, strlen(t));
      break;
    }
    default: return 0;
  }
  return 1;
}
W32_LEFT(strftime) {
  uint32_t to = A(0), size = A(1), good = 1;
  if (!to || !size) return w32_own_back(c, w32_own_refuse(c, "strftime", W32_EINVAL, 0));
  *w32_crt_s(to) = 0;
  if (!A(2)) return w32_own_back(c, w32_own_refuse(c, "strftime", W32_EINVAL, 0));
  text x = {w32_crt_s(to), 0, size, 0};
  crt_tm r;
  if (A(3)) memcpy(&r, RC32_H(A(3)), sizeof r);
  for (const char *f = w32_crt_s(A(2)); *f && good && !x.over; f++) {
    if (*f != '%') {
      add(&x, f, 1);
      continue;
    }
    int bare = f[1] == '#';
    f += 1 + bare;
    good = A(3) && convert(c, &x, *f, bare, &r);
  }
  if (good || A(3)) x.t[good && !x.over ? x.n : 0] = 0;
  int e = good ? W32_ERANGE : W32_EINVAL;
  w32_own_back(c, good && !x.over ? x.n : good ? (w32_crt_errno(c, e), 0) : w32_own_refuse(c, "strftime", e, 0));
}
const w32_own_row w32_own_time[] = {
    W32_LEFT_ROW(_gmtime64) W32_LEFT_ROW(_gmtime64_s) W32_LEFT_ROW(_localtime64) W32_LEFT_ROW(_localtime64_s)
    W32_LEFT_ROW(_mktime64) W32_LEFT_ROW(_mkgmtime64) W32_LEFT_ROW(_difftime64) W32_LEFT_ROW(_ftime64) W32_LEFT_ROW(_ftime64_s)
    W32_LEFT_ROW(strftime) {0, 0, 0}};
