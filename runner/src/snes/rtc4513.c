/* Epson RTC-4513. Derived from ares' epsonrtc (ISC); see
 * THIRD_PARTY_ATTRIBUTION.md for the notice and the list of changes. */
#include "rtc4513.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { RTC_MODE, RTC_SEEK, RTC_READ, RTC_WRITE };
enum { MASTER_HZ = 21477272 };

/* ---- calendar ------------------------------------------------------------
 * The digits are plain counters, not checked BCD: a guest can load invalid
 * values and the chip counts on from them. Each step masks to the width of
 * the hardware counter. */

static void tick_year(Rtc4513 *r) {
  if (r->yearlo <= 8 || r->yearlo == 12) { r->yearlo++; return; }
  r->yearlo = !(r->yearlo & 1);
  if (r->yearhi <= 8 || r->yearhi == 12) r->yearhi++;
  else r->yearhi = !(r->yearhi & 1);
}

static void tick_month(Rtc4513 *r) {
  if (r->monthhi == 0 || !(r->monthlo & 2)) {
    if (r->monthlo <= 8 || r->monthlo == 12) {
      r->monthlo++;
    } else {
      r->monthlo = !(r->monthlo & 1);
      r->monthhi ^= 1;
    }
  } else {
    r->monthlo = !(r->monthlo & 1);
    r->monthhi = 0;
    tick_year(r);
  }
}

static void tick_day(Rtc4513 *r) {
  static const uint8_t days_in_month[32] = {
    30, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31, 30, 31, 30,
    31, 30, 31, 30, 31, 30, 31, 30, 31, 30, 31, 30, 31, 30, 31, 30,
  };
  if (!r->calendar) return;
  r->weekday = (uint8_t)((r->weekday + 1 + (r->weekday == 6)) & 7);

  unsigned days = days_in_month[(r->monthhi << 4 | r->monthlo) & 31];
  if (days == 28) {
    if (!(r->yearhi & 1) && !(r->yearlo & 3)) days++;
    if ((r->yearhi & 1) && !((r->yearlo - 2) & 3)) days++;
  }
  const unsigned hi = r->dayhi, lo = r->daylo;
  if ((days == 28 && (hi == 3 || (hi == 2 && lo >= 8))) ||
      (days == 29 && (hi == 3 || (hi == 2 && lo > 8 && lo != 12))) ||
      (days == 30 && (hi == 3 || (hi == 2 && (lo == 10 || lo == 14)))) ||
      (days == 31 && hi == 3 && (lo & 3))) {
    r->daylo = 1;
    r->dayhi = 0;
    tick_month(r);
    return;
  }
  if (lo <= 8 || lo == 12) {
    r->daylo++;
  } else {
    r->daylo = !(lo & 1);
    r->dayhi = (uint8_t)((hi + 1) & 3);
  }
}

static void tick_hour(Rtc4513 *r) {
  const unsigned lo = r->hourlo;
  if (r->atime) { /* 24-hour counting */
    if (r->hourhi < 2) {
      if (lo <= 8 || lo == 12) {
        r->hourlo++;
      } else {
        r->hourlo = !(lo & 1);
        r->hourhi++;
      }
    } else if (lo != 3 && !(lo & 4)) {
      if (lo <= 8 || lo >= 12) {
        r->hourlo = (uint8_t)((lo + 1) & 15);
      } else {
        r->hourlo = !(lo & 1);
        r->hourhi = (uint8_t)((r->hourhi + 1) & 3);
      }
    } else {
      r->hourlo = !(lo & 1);
      r->hourhi = 0;
      tick_day(r);
    }
  } else if (r->hourhi == 0) {
    if (lo <= 8 || lo == 12) {
      r->hourlo++;
    } else {
      r->hourlo = !(lo & 1);
      r->hourhi ^= 1;
    }
  } else {
    if (lo & 1) r->meridian ^= 1;
    if (lo < 2 || lo == 4 || lo == 5 || lo == 8 || lo == 12) {
      r->hourlo++;
    } else {
      r->hourlo = !(lo & 1);
      r->hourhi ^= 1;
    }
    if (!r->meridian && !(r->hourlo & 1)) tick_day(r);
  }
}

static void tick_minute(Rtc4513 *r) {
  if (r->minutelo <= 8 || r->minutelo == 12) { r->minutelo++; return; }
  r->minutelo = 0;
  if (r->minutehi < 5) { r->minutehi++; return; }
  r->minutehi = 0;
  tick_hour(r);
}

static void tick_second(Rtc4513 *r) {
  if (r->secondlo <= 8 || r->secondlo == 12) { r->secondlo++; return; }
  r->secondlo = 0;
  if (r->secondhi < 5) { r->secondhi++; return; }
  r->secondhi = 0;
  tick_minute(r);
}

static void tick_seconds(Rtc4513 *r, uint64_t seconds) {
  for (; seconds >= 86400; seconds -= 86400) tick_day(r);
  for (; seconds >= 3600; seconds -= 3600) tick_hour(r);
  for (; seconds >= 60; seconds -= 60) tick_minute(r);
  for (; seconds; --seconds) tick_second(r);
}

/* ---- periodic events ------------------------------------------------------ */

static void raise_irq(Rtc4513 *r, unsigned period) {
  if (r->stop || r->pause) return;
  if (period == r->irqperiod) r->irqflag = 1;
}

/* The event at a multiple of 256 ticks. */
static void rtc_event(Rtc4513 *r) {
  if (r->roundseconds) {
    r->roundseconds = 0;
    if (r->secondhi >= 3) tick_minute(r);
    r->secondlo = r->secondhi = 0;
  }
  if (!(r->clocks & 0x3fff) && r->irqduty) r->irqflag = 0; /* 1/128 s pulse */
  if (!(r->clocks & 0x7fff)) raise_irq(r, 0);
  if (r->clocks) return;
  if (++r->seconds >= 3600) r->seconds = 0;
  raise_irq(r, 1);
  if (r->seconds % 60 == 0) raise_irq(r, 2);
  if (r->seconds == 0) raise_irq(r, 3);
  if (r->stop || r->pause) return;
  if (r->hold) { r->holdtick = 1; return; }
  r->resync = 1;
  tick_second(r);
}

void rtc4513_advance(Rtc4513 *r, uint64_t master_clocks) {
  /* A caller syncs at least once per register access and per frame-scale gap,
   * so this stays far below overflow; split anything larger regardless. */
  while (master_clocks) {
    uint64_t part = master_clocks > (1ull << 32) ? (1ull << 32) : master_clocks;
    master_clocks -= part;
    uint64_t scaled = part * RTC4513_HZ + r->frac;
    uint64_t ticks = scaled / MASTER_HZ;
    r->frac = scaled % MASTER_HZ;
    if (r->wait && ticks) {
      if (ticks >= r->wait) { r->wait = 0; r->ready = 1; }
      else r->wait = (uint8_t)(r->wait - ticks);
    }
    while (ticks) {
      uint32_t step = 256u - (r->clocks & 255u);
      if (step > ticks) { r->clocks += (uint32_t)ticks; break; }
      ticks -= step;
      r->clocks = (r->clocks + step) & (RTC4513_HZ - 1u);
      rtc_event(r);
    }
  }
}

/* ---- registers ------------------------------------------------------------ */

static uint8_t reg_read(Rtc4513 *r, unsigned adr) {
  const uint8_t resync = (uint8_t)(r->resync << 3);
  switch (adr & 15) {
    default:
    case 0: return r->secondlo;
    case 1: return (uint8_t)(r->secondhi | r->batteryfailure << 3);
    case 2: return r->minutelo;
    case 3: return (uint8_t)(r->minutehi | resync);
    case 4: return r->hourlo;
    case 5: return (uint8_t)(r->hourhi | r->meridian << 2 | resync);
    case 6: return r->daylo;
    case 7: return (uint8_t)(r->dayhi | r->dayram << 2 | resync);
    case 8: return r->monthlo;
    case 9: return (uint8_t)(r->monthhi | r->monthram << 1 | resync);
    case 10: return r->yearlo;
    case 11: return r->yearhi;
    case 12: return (uint8_t)(r->weekday | resync);
    case 13: {
      const uint8_t flag = r->irqflag && !r->irqmask;
      r->irqflag = 0;
      return (uint8_t)(r->hold | r->calendar << 1 | flag << 2 | r->roundseconds << 3);
    }
    case 14: return (uint8_t)(r->irqmask | r->irqduty << 1 | r->irqperiod << 2);
    case 15: return (uint8_t)(r->pause | r->stop << 1 | r->atime << 2 | r->test << 3);
  }
}

static void apply_hour_mode(Rtc4513 *r) {
  if (r->atime) r->meridian = 0;
  else r->hourhi &= 1;
}

static uint32_t s_guest_writes;

static void reg_write(Rtc4513 *r, unsigned adr, uint8_t v) {
  s_guest_writes++;
  switch (adr & 15) {
    case 0: r->secondlo = v; break;
    case 1: r->secondhi = v & 7; r->batteryfailure = v >> 3; break;
    case 2: r->minutelo = v; break;
    case 3: r->minutehi = v & 7; break;
    case 4: r->hourlo = v; break;
    case 5:
      r->hourhi = v & 3;
      r->meridian = v >> 2 & 1;
      apply_hour_mode(r);
      break;
    case 6: r->daylo = v; break;
    case 7: r->dayhi = v & 3; r->dayram = v >> 2 & 1; break;
    case 8: r->monthlo = v; break;
    case 9: r->monthhi = v & 1; r->monthram = v >> 1 & 3; break;
    case 10: r->yearlo = v; break;
    case 11: r->yearhi = v; break;
    case 12: r->weekday = v & 7; break;
    case 13: {
      const uint8_t held = r->hold;
      r->hold = v & 1;
      r->calendar = v >> 1 & 1;
      r->roundseconds = v >> 3 & 1;
      /* A second that elapsed while held is counted on release. */
      if (held && !r->hold && r->holdtick) {
        r->holdtick = 0;
        tick_second(r);
      }
      break;
    }
    case 14:
      r->irqmask = v & 1;
      r->irqduty = v >> 1 & 1;
      r->irqperiod = v >> 2 & 3;
      break;
    case 15:
      r->pause = v & 1;
      r->stop = v >> 1 & 1;
      r->atime = v >> 2 & 1;
      r->test = v >> 3 & 1;
      apply_hour_mode(r);
      if (r->pause) r->secondlo = r->secondhi = 0;
      break;
  }
}

static void begin_wait(Rtc4513 *r) { r->ready = 0; r->wait = 8; }

uint8_t rtc4513_read(Rtc4513 *r, uint16_t adr) {
  switch (adr & 3) {
    case 0: return r->chipselect;
    case 1:
      if (r->chipselect != 1 || !r->ready) return 0;
      if (r->state == RTC_WRITE) return r->mdr;
      if (r->state != RTC_READ) return 0;
      begin_wait(r);
      {
        uint8_t v = reg_read(r, r->offset);
        r->offset = (r->offset + 1) & 15;
        return v;
      }
    case 2: return (uint8_t)(r->ready << 7);
    default: return 0;
  }
}

void rtc4513_write(Rtc4513 *r, uint16_t adr, uint8_t val) {
  val &= 15;
  if ((adr & 3) == 0) {
    r->chipselect = val & 3;
    if (r->chipselect != 1) {
      r->state = RTC_MODE;
      r->offset = 0;
      r->resync = r->pause = r->test = 0;
    }
    r->ready = 1;
    r->wait = 0;
    return;
  }
  if ((adr & 3) != 1 || r->chipselect != 1 || !r->ready) return;
  switch (r->state) {
    case RTC_MODE:
      if (val != 0x03 && val != 0x0c) return;
      r->state = RTC_SEEK;
      break;
    case RTC_SEEK:
      r->state = r->mdr == 0x03 ? RTC_WRITE : RTC_READ;
      r->offset = val;
      break;
    case RTC_WRITE:
      reg_write(r, r->offset, val);
      r->offset = (r->offset + 1) & 15;
      break;
    default: return; /* data writes are ignored while reading */
  }
  r->mdr = val;
  begin_wait(r);
}

void rtc4513_reset(Rtc4513 *r) {
  r->frac = 0;
  r->clocks = r->seconds = 0;
  r->chipselect = r->state = r->mdr = r->offset = 0;
  r->wait = r->ready = r->holdtick = 0;
}

/* ---- host time and battery file ------------------------------------------- */

int64_t rtc4513_host_time(void) {
  const char *fixed = getenv("SNESRECOMP_RTC_EPOCH");
  if (fixed && *fixed) {
    char *end;
    long long v = strtoll(fixed, &end, 10);
    if (!*end && v > 0) return (int64_t)v;
  }
  return (int64_t)time(NULL);
}

void rtc4513_set_time(Rtc4513 *r, int64_t now) {
  time_t t = (time_t)now;
  const struct tm *tm = localtime(&t);
  if (!tm) return;
  const unsigned second = tm->tm_sec > 59 ? 59u : (unsigned)tm->tm_sec;
  unsigned hour = (unsigned)tm->tm_hour;
  r->secondlo = second % 10;
  r->secondhi = second / 10;
  r->minutelo = tm->tm_min % 10;
  r->minutehi = tm->tm_min / 10;
  r->meridian = 0;
  if (!r->atime) {
    r->meridian = hour >= 12;
    hour %= 12;
    if (!hour) hour = 12;
  }
  r->hourlo = hour % 10;
  r->hourhi = hour / 10;
  r->daylo = tm->tm_mday % 10;
  r->dayhi = tm->tm_mday / 10;
  r->monthlo = (tm->tm_mon + 1) % 10;
  r->monthhi = (tm->tm_mon + 1) / 10;
  r->yearlo = tm->tm_year % 10;
  r->yearhi = tm->tm_year / 10 % 10;
  r->weekday = (uint8_t)tm->tm_wday;
  r->resync = 1; /* tells the program that the time changed */
}

void rtc4513_store(const Rtc4513 *r, uint8_t out[RTC4513_BLOB_SIZE], int64_t now) {
  const uint8_t resync = (uint8_t)(r->resync << 7);
  out[0] = (uint8_t)(r->secondlo | r->secondhi << 4 | r->batteryfailure << 7);
  out[1] = (uint8_t)(r->minutelo | r->minutehi << 4 | resync);
  out[2] = (uint8_t)(r->hourlo | r->hourhi << 4 | r->meridian << 6 | resync);
  out[3] = (uint8_t)(r->daylo | r->dayhi << 4 | r->dayram << 6 | resync);
  out[4] = (uint8_t)(r->monthlo | r->monthhi << 4 | r->monthram << 5 | resync);
  out[5] = (uint8_t)(r->yearlo | r->yearhi << 4);
  out[6] = (uint8_t)(r->weekday | r->resync << 3 | r->hold << 4 |
                     r->calendar << 5 | r->irqflag << 6 | r->roundseconds << 7);
  out[7] = (uint8_t)(r->irqmask | r->irqduty << 1 | r->irqperiod << 2 |
                     r->pause << 4 | r->stop << 5 | r->atime << 6 | r->test << 7);
  for (int i = 0; i < 8; ++i) out[8 + i] = (uint8_t)((uint64_t)now >> (i * 8));
}

void rtc4513_restore(Rtc4513 *r, const uint8_t in[RTC4513_BLOB_SIZE], int64_t now) {
  r->secondlo = in[0] & 15; r->secondhi = in[0] >> 4 & 7; r->batteryfailure = in[0] >> 7;
  r->minutelo = in[1] & 15; r->minutehi = in[1] >> 4 & 7; r->resync = in[1] >> 7;
  r->hourlo = in[2] & 15; r->hourhi = in[2] >> 4 & 3; r->meridian = in[2] >> 6 & 1;
  r->daylo = in[3] & 15; r->dayhi = in[3] >> 4 & 3; r->dayram = in[3] >> 6 & 1;
  r->monthlo = in[4] & 15; r->monthhi = in[4] >> 4 & 1; r->monthram = in[4] >> 5 & 3;
  r->yearlo = in[5] & 15; r->yearhi = in[5] >> 4;
  r->weekday = in[6] & 7; r->hold = in[6] >> 4 & 1; r->calendar = in[6] >> 5 & 1;
  r->irqflag = in[6] >> 6 & 1; r->roundseconds = in[6] >> 7;
  r->irqmask = in[7] & 1; r->irqduty = in[7] >> 1 & 1; r->irqperiod = in[7] >> 2 & 3;
  r->pause = in[7] >> 4 & 1; r->stop = in[7] >> 5 & 1;
  r->atime = in[7] >> 6 & 1; r->test = in[7] >> 7;

  uint64_t stamp = 0;
  for (int i = 0; i < 8; ++i) stamp |= (uint64_t)in[8 + i] << (i * 8);
  if (!stamp || stamp == UINT64_MAX) { rtc4513_set_time(r, now); return; }
  if (now <= (int64_t)stamp) return;
  /* A clock left stopped keeps its time without power. Tengai Makyou Zero's
   * cartridge check stops it, asks for a power cycle and compares. */
  if (r->stop || r->pause) return;
  if (r->hold) { r->holdtick = 1; return; }
  uint64_t gap = (uint64_t)now - stamp;
  /* The year counter has two digits, so a century repeats; this also bounds
   * the loop for a damaged timestamp. */
  if (gap > 36525ull * 86400u) { rtc4513_set_time(r, now); return; }
  tick_seconds(r, gap);
}

/* ---- following real time --------------------------------------------------- */

int64_t rtc4513_calendar(const Rtc4513 *r) {
  const int year = r->yearhi * 10 + r->yearlo, month = r->monthhi * 10 + r->monthlo;
  const int day = r->dayhi * 10 + r->daylo;
  int hour = r->hourhi * 10 + r->hourlo;
  if (year > 99 || month < 1 || month > 12 || day < 1 || day > 31 || hour > 23) return -1;
  if (!r->atime) hour = hour % 12 + (r->meridian ? 12 : 0);
  /* Days from the civil date, with the year starting in March. */
  const int y = year + (year >= 90 ? 1900 : 2000) - (month <= 2);
  const int era = y / 400, of_era = y - era * 400;
  const int of_year = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
  const int64_t days = (int64_t)era * 146097 + of_era * 365 + of_era / 4 - of_era / 100 +
                       of_year - 719468;
  return days * 86400 + hour * 3600 + (r->minutehi * 10 + r->minutelo) * 60 +
         r->secondhi * 10 + r->secondlo;
}

bool rtc4513_idle(const Rtc4513 *r) {
  return r->chipselect != 1 && r->calendar && !r->hold && !r->stop && !r->pause;
}

bool rtc4513_skip(Rtc4513 *r, uint64_t seconds) {
  if (!rtc4513_idle(r) || seconds > 36525ull * 86400u) return false;
  tick_seconds(r, seconds);
  r->resync = 1;
  return true;
}

void rtc4513_follow(Rtc4513 *r, Rtc4513Follow *f, int64_t now) {
  enum { kSlack = 2, kStep = 60 };
  if (!rtc4513_idle(r)) {
    /* A stopped or held clock is the program's doing; one in use is not. */
    if (r->hold || r->stop || r->pause || !r->calendar) f->valid = false;
    return;
  }
  const int64_t calendar = rtc4513_calendar(r);
  if (calendar < 0) { f->valid = false; return; }
  const int64_t behind = f->distance + now - calendar;
  if (!f->valid || f->guest_writes != s_guest_writes || behind < -kStep) {
    /* Far ahead: a save state from a later date, or the host's clock was put
     * back. A program that keeps dates must not see time go backwards. */
    f->valid = true;
    f->guest_writes = s_guest_writes;
    f->distance = calendar - now;
  } else if (behind >= kSlack) {
    if (!rtc4513_skip(r, (uint64_t)behind)) f->valid = false;
  } else if (behind <= -kSlack) {
    r->clocks = 0;   /* fast forward: wait for real time to catch up */
  }
}

void rtc4513_sanitize(Rtc4513 *r) {
  r->frac %= MASTER_HZ;
  r->clocks &= RTC4513_HZ - 1u;
  r->seconds %= 3600u;
  r->chipselect &= 3; r->state &= 3; r->mdr &= 15; r->offset &= 15;
  if (r->wait > 8) r->wait = 8;
  r->secondlo &= 15; r->secondhi &= 7; r->minutelo &= 15; r->minutehi &= 7;
  r->hourlo &= 15; r->hourhi &= 3; r->daylo &= 15; r->dayhi &= 3;
  r->monthlo &= 15; r->monthhi &= 1; r->monthram &= 3;
  r->yearlo &= 15; r->yearhi &= 15; r->weekday &= 7; r->irqperiod &= 3;
  uint8_t *flags[] = {&r->ready, &r->holdtick, &r->batteryfailure, &r->resync,
                      &r->meridian, &r->dayram, &r->hold, &r->calendar,
                      &r->irqflag, &r->roundseconds, &r->irqmask, &r->irqduty,
                      &r->pause, &r->stop, &r->atime, &r->test};
  for (size_t i = 0; i < sizeof flags / sizeof *flags; ++i) *flags[i] &= 1;
}
