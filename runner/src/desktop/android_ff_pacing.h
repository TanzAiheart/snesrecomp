/*
 * android_ff_pacing.h — Android fast-forward present throttling decision.
 *
 * Pure, header-only and dependency-free so it can be unit-tested off-device
 * (see the pacing harness described in the Gameplay fix report).
 *
 * Policy: emulation runs every simulated frame; only Draw/present is
 * throttled, to at most the panel refresh rate. At speed 1x (or below)
 * every present is due, exactly as before this header existed. Above 1x
 * presents are due at min(refresh_hz, sim_hz * speed): never faster than
 * the panel can show, and never faster than frames are produced (a 50 Hz
 * game at 2x on a 120 Hz panel presents at 100 Hz, not 120 Hz).
 *
 * The caller owns one double of schedule state: the monotonic time the
 * next present is due, or 0 when unset. The first present after the
 * schedule is unset (startup, or returning from 1x) is always due.
 */
#pragma once

#include <stdbool.h>

/* Seconds between presents at this speed, or 0 when unthrottled (1x).
 * A non-positive refresh falls back to 60 Hz (DisplayRefresh() already
 * does this for a missing window, but SDL can report 0 for a mode). */
static inline double snesrecomp_android_ff_present_interval(
    double refresh_hz, double sim_hz, int speed) {
  if (speed <= 1) return 0.0;
  if (refresh_hz <= 0.0) refresh_hz = 60.0;
  double produced_hz = sim_hz > 0.0 ? sim_hz * (double)speed : refresh_hz;
  double rate_hz = refresh_hz < produced_hz ? refresh_hz : produced_hz;
  return rate_hz > 0.0 ? 1.0 / rate_hz : 0.0;
}

/*
 * Decide whether a present is due at monotonic time `now`, advancing
 * *next_present (the caller's schedule state, 0 = unset) when it is.
 *
 * No drift, no burst: a due present advances the schedule by exactly one
 * interval from its previous value, keeping phase when the caller is
 * only slightly late. If the caller is a whole interval or more behind
 * (a heavy present, a stall), the lag is clamped by re-anchoring the
 * schedule to now + interval instead of firing catch-up presents.
 * Symmetrically, a schedule more than one interval in the future can
 * only come from a refresh/speed change or a clock jump, so the present
 * is due immediately rather than waiting out the stale interval.
 */
static inline bool snesrecomp_android_ff_present_due(
    double now, double *next_present, double refresh_hz, double sim_hz,
    int speed) {
  double interval =
      snesrecomp_android_ff_present_interval(refresh_hz, sim_hz, speed);
  if (interval <= 0.0) {
    *next_present = 0.0; /* 1x: unthrottled, and FF re-entry starts due */
    return true;
  }
  if (*next_present <= 0.0) {
    *next_present = now + interval;
    return true;
  }
  /* 0.5 ms tolerance: the decision runs after emulation/raster, so at
   * an exact multiple (120 Hz panel, 2x 60 Hz) jitter would otherwise
   * skip the odd present. The schedule still advances by a full
   * interval, so the long-run rate cannot exceed the cap. */
  if (now + 0.0005 < *next_present) {
    if (*next_present - now <= interval) return false;
    *next_present = now + interval; /* stale future schedule: due now */
    return true;
  }
  *next_present += interval;
  if (*next_present <= now) *next_present = now + interval; /* clamp lag */
  return true;
}
