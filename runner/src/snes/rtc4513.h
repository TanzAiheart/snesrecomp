/* Epson RTC-4513 real-time clock, as fitted to the SPC7110 + RTC board.
 *
 * Behaviour and register semantics follow ares (ISC, see
 * THIRD_PARTY_ATTRIBUTION.md): ares/sfc/coprocessor/epsonrtc. */
#ifndef SNES_RTC4513_H
#define SNES_RTC4513_H

#include <stdbool.h>
#include <stdint.h>
#include "saveload.h"

/* Internal tick rate. One guest-visible busy period is 8 ticks. */
#define RTC4513_HZ 2097152u
#define RTC4513_BLOB_SIZE 16

/* Every field is guest state, fixed width, and streamed as one block. */
typedef struct Rtc4513 {
  uint64_t frac;        /* master-clock remainder of the tick conversion */
  uint32_t clocks;      /* 0..RTC4513_HZ-1 within the current second */
  uint32_t seconds;     /* 0..3599, for the minute and hour interrupts */
  uint8_t chipselect, state, mdr, offset, wait, ready, holdtick;
  uint8_t secondlo, secondhi, batteryfailure;
  uint8_t minutelo, minutehi, resync;
  uint8_t hourlo, hourhi, meridian;
  uint8_t daylo, dayhi, dayram;
  uint8_t monthlo, monthhi, monthram;
  uint8_t yearlo, yearhi;
  uint8_t weekday;
  uint8_t hold, calendar, irqflag, roundseconds;
  uint8_t irqmask, irqduty, irqperiod;
  uint8_t pause, stop, atime, test;
  uint8_t reserved[5];
} Rtc4513;

/* Set the clock from host time `now` (a time_t value, shown in local time). */
void rtc4513_set_time(Rtc4513 *r, int64_t now);
/* The bus interface only; the calendar is battery backed. */
void rtc4513_reset(Rtc4513 *r);
void rtc4513_advance(Rtc4513 *r, uint64_t master_clocks);
/* $4840-$4842. */
uint8_t rtc4513_read(Rtc4513 *r, uint16_t adr);
void rtc4513_write(Rtc4513 *r, uint16_t adr, uint8_t val);

/* Battery file contents: 8 bytes of registers and the host time of the save.
 * Loading moves the calendar forward by the time that passed since. */
void rtc4513_store(const Rtc4513 *r, uint8_t out[RTC4513_BLOB_SIZE], int64_t now);
void rtc4513_restore(Rtc4513 *r, const uint8_t in[RTC4513_BLOB_SIZE], int64_t now);

/* Host time, or SNESRECOMP_RTC_EPOCH (seconds since 1970) for a repeatable run. */
int64_t rtc4513_host_time(void);

/* ---- Following real time -------------------------------------------------
 * The board's clock runs on emulated time, so it falls behind whenever the
 * program is paused, slow, rewound or put back by a save state. These bring it
 * back to the host's clock at the distance the program itself set. */
typedef struct Rtc4513Follow {
  bool valid;
  uint32_t guest_writes;  /* the program set the clock: measure again */
  int64_t distance;       /* the calendar minus host time, in seconds */
} Rtc4513Follow;

/* The calendar as seconds since 1970-01-01 of its own time; years 90 to 99 are
 * the 1990s. -1 if the registers hold no date. */
int64_t rtc4513_calendar(const Rtc4513 *r);
/* No access is half done: the calendar can be changed. */
bool rtc4513_idle(const Rtc4513 *r);
/* Moves the calendar forward. False if it is stopped, held or in use. */
bool rtc4513_skip(Rtc4513 *r, uint64_t seconds);
/* Call often, with the host's time. */
void rtc4513_follow(Rtc4513 *r, Rtc4513Follow *f, int64_t now);

/* Force every field into its hardware width after an untrusted load. */
void rtc4513_sanitize(Rtc4513 *r);

#endif
