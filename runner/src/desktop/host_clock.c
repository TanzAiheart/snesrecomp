/* host_clock.c — see host_clock.h. */
#include "host_clock.h"

#include <math.h>

void snes_host_clock_reset(SnesHostClock *c, double now,
                           double simulation_hz, double presentation_hz) {
  *c = (SnesHostClock){
      .next_simulation = now,
      .next_presentation = now,
      .simulation_hz = isfinite(simulation_hz) && simulation_hz > 0
                           ? simulation_hz : SNES_HOST_NTSC_HZ,
      .presentation_hz = isfinite(presentation_hz) && presentation_hz > 0
                             ? presentation_hz : 60};
}

bool snes_host_clock_simulation_due(const SnesHostClock *c, double now) {
  return now >= c->next_simulation;
}

static void simulation_done(SnesHostClock *c, double now, bool preserve_debt,
                            double elapsed_periods, double restart_at) {
  double deadline = c->next_simulation + elapsed_periods / c->simulation_hz;
  /* Keep ordinary sub-frame scheduling jitter on the original phase. A
   * loader may preserve its backlog so its non-interactive frames refill the
   * guest-driven audio queue; all ordinary gameplay drops stale work. */
  c->next_simulation = preserve_debt || now <= deadline
      ? deadline : restart_at;
  ++c->simulation_frames;
}

void snes_host_clock_simulation_done(SnesHostClock *c, double now,
                                     bool preserve_debt, double elapsed_periods) {
  simulation_done(c, now, preserve_debt, elapsed_periods,
                  now + 1.0 / c->simulation_hz);
}

void snes_host_clock_simulation_done_from_start(SnesHostClock *c,
    double started_at, double now, bool preserve_debt, double elapsed_periods) {
  /* Work already consumed time in this frame. Dropping stale scheduling debt
   * must not add another full period after that work finished. Genuine guest
   * lag periods still count, and a paused/late dispatch starts a fresh phase. */
  simulation_done(c, now, preserve_debt, elapsed_periods,
                  started_at + elapsed_periods / c->simulation_hz);
}

bool snes_host_clock_presentation_due(const SnesHostClock *c, double now) {
  return now >= c->next_presentation;
}

void snes_host_clock_presentation_done(SnesHostClock *c, double now) {
  double period = 1.0 / c->presentation_hz;
  double overdue = fmax(0, now - c->next_presentation);
  uint64_t missed = (uint64_t)floor(overdue / period);
  c->missed_presentations += missed;
  c->next_presentation += (double)(missed + 1) * period;
  ++c->presentations;
}

double snes_host_clock_alpha(const SnesHostClock *c, double now) {
  return fmax(0, fmin(1, 1 - (c->next_simulation - now) * c->simulation_hz));
}

double snes_host_clock_next_deadline(const SnesHostClock *c) {
  return fmin(c->next_simulation, c->next_presentation);
}

bool snes_host_valid_fps(unsigned fps) {
  return fps == 0 || fps == 60 || fps == 90 || fps == 120 || fps == 144 ||
         fps == 165 || fps == 240 || fps == 360;
}

double snes_host_presentation_hz(unsigned fps, double display_refresh) {
  if (!snes_host_valid_fps(fps)) fps = 0;
  if (fps) return fps;
  if (!isfinite(display_refresh) || display_refresh < 1) return 60;
  return fmin(display_refresh, 360);
}

bool snes_host_turbo_speed_valid(unsigned multiplier) {
  return multiplier == 0 || (multiplier >= 2 && multiplier <= SNES_HOST_TURBO_SPEED_MAX);
}

double snes_host_turbo_hz(double simulation_hz, unsigned multiplier) {
  if (multiplier < 2 || multiplier > SNES_HOST_TURBO_SPEED_MAX ||
      !isfinite(simulation_hz) || simulation_hz <= 0)
    return 0;
  return simulation_hz * multiplier;
}

unsigned snes_host_refresh_lock(double refresh_hz, double simulation_hz,
                                double tolerance, unsigned max_refreshes) {
  if (!isfinite(refresh_hz) || !isfinite(simulation_hz) || !isfinite(tolerance) ||
      refresh_hz <= 0 || simulation_hz <= 0 || tolerance < 0)
    return 0;
  double n = floor(refresh_hz / simulation_hz + 0.5);
  if (n < 1 || n > max_refreshes) return 0;
  double locked_hz = refresh_hz / n;
  return fabs(locked_hz / simulation_hz - 1) <= tolerance ? (unsigned)n : 0;
}

void snes_host_lock_monitor_reset(SnesHostLockMonitor *m) {
  *m = (SnesHostLockMonitor){0};
}

bool snes_host_lock_monitor_note(SnesHostLockMonitor *m, double now,
                                 double expected_period) {
  if (!(expected_period > 0)) return true;
  if (m->last > 0) {
    double interval = now - m->last;
    if (interval < 0 || interval > 4 * expected_period) {
      m->samples = 0;                 /* a pause or menu, not a cadence */
    } else {
      m->mean = m->samples ? m->mean + 0.1 * (interval - m->mean) : interval;
      ++m->samples;
    }
  }
  m->last = now;
  return m->samples < 30 || m->mean >= 0.85 * expected_period;
}
