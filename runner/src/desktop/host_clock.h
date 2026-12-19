#pragma once

/*
 * host_clock.h — the desktop host's simulation/presentation pacing clock.
 *
 * Two independent deadlines: when the next guest frame is due, and when the
 * next presented frame is due. They coincide for an ordinary host (present
 * every simulated frame). A host with a custom presenter may present at the
 * display's refresh rate while simulating at the guest's, interpolating
 * between simulated frames; `alpha` is the interpolation weight.
 *
 * Debt policy: an ordinary slow frame drops its wall-time debt (the next
 * deadline is re-anchored to now) so the guest never bursts forward to catch
 * up. A game may ask to PRESERVE the debt for phases where bursting is the
 * right thing -- Super Metroid's door transitions, whose non-interactive
 * frames refill the guest-driven audio queue -- through the host descriptor's
 * keep_pacing_debt hook.
 *
 * Moved up from SuperMetroidRecomp's sm_video.c, where it was called SmClock
 * and hardwired to that title's frame rate. Nothing in it was Super Metroid.
 */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* NTSC SNES field rate: 21.477272 MHz / (262 * 1364). */
#define SNES_HOST_NTSC_HZ 60.098811862

typedef struct SnesHostClock {
  double next_simulation, next_presentation;
  double simulation_hz, presentation_hz;
  uint64_t simulation_frames, presentations, missed_presentations;
} SnesHostClock;

void   snes_host_clock_reset(SnesHostClock *c, double now,
                             double simulation_hz, double presentation_hz);
bool   snes_host_clock_simulation_due(const SnesHostClock *c, double now);
/* `elapsed_periods` is how many guest frame periods the simulated frame
 * actually spanned (RtlLastFramePeriods()); a lag frame spans more than one. */
void   snes_host_clock_simulation_done(SnesHostClock *c, double now,
                                       bool preserve_debt, double elapsed_periods);
/* Whole-frame owner: pass the actual dispatch and completion timestamps.
 * A late restart is measured from dispatch, so completed work counts toward
 * the period instead of creating another idle wait. The completion-only API
 * above retains its existing policy for legacy callers without dispatch time. */
void snes_host_clock_simulation_done_from_start(SnesHostClock *c,
    double started_at, double now, bool preserve_debt, double elapsed_periods);
bool   snes_host_clock_presentation_due(const SnesHostClock *c, double now);
void   snes_host_clock_presentation_done(SnesHostClock *c, double now);
double snes_host_clock_alpha(const SnesHostClock *c, double now);
double snes_host_clock_next_deadline(const SnesHostClock *c);

/* Which presentation rate to run at: an explicit fps if it is one the clock
 * supports, else the display's refresh, clamped to a sane range. 0 = display. */
bool   snes_host_valid_fps(unsigned fps);
double snes_host_presentation_hz(unsigned fps, double display_refresh);

/* ---- Capped fast-forward ([General] TurboSpeed) ---------------------------
 *
 * Turbo runs the guest as fast as the host can by default. A cap paces the
 * held-Turbo clock at `multiplier` times the guest's own rate instead
 * (2x = 120.2 Hz for NTSC). */
#define SNES_HOST_TURBO_SPEED_MAX 16
/* True for the speeds TurboSpeed accepts: 0 (uncapped) or 2..16. */
bool   snes_host_turbo_speed_valid(unsigned multiplier);
/* The rate held turbo is paced at: simulation_hz * multiplier, or 0 for
 * "as fast as possible" (multiplier 0, 1, out of range, or a bad rate). */
double snes_host_turbo_hz(double simulation_hz, unsigned multiplier);

/* ---- Refresh lock ([Graphics] FramePacing = lock) ------------------------
 *
 * A fixed-rate display shows each presented frame for a whole number of
 * refreshes. 60.0988 Hz content on a 60 Hz panel is close enough that vsync
 * back-pressure absorbs the difference; on 120/180/240 Hz the timer-paced
 * frame lands on 2 refreshes almost always and on 1 or 3 once every ~10 s, a
 * visible hitch. The lock instead holds every guest frame for exactly N
 * refreshes (swap interval N) and lets the game run at refresh/N, at most
 * `tolerance` (relative) away from its own rate. The audio consumer is told
 * the new production rate (RtlAudioSetPaceScale) so it neither starves nor
 * overflows. */
#define SNES_HOST_REFRESH_LOCK_TOLERANCE 0.004  /* 0.4%: inside the audio servo */
#define SNES_HOST_REFRESH_LOCK_MAX 8
/* The timer still runs while locked, this much faster than refresh/N, as a
 * floor: presents that block on the display always reach it late, so it
 * never waits; presents that do not block (vsync forced off in the driver,
 * an occluded window) cannot run the game more than 5% fast. */
#define SNES_HOST_REFRESH_LOCK_FLOOR 1.05

/* Refreshes per guest frame (1..max_refreshes) for which refresh_hz / N is
 * within `tolerance` of simulation_hz, or 0 when no whole number is. */
unsigned snes_host_refresh_lock(double refresh_hz, double simulation_hz,
                                double tolerance, unsigned max_refreshes);

/* Watches the present cadence while locked. A present that blocks on the
 * display returns about once per expected period; if the mean interval runs
 * well short of that, the driver is not waiting and the lock is not real. */
typedef struct SnesHostLockMonitor {
  double last, mean;
  unsigned samples;
} SnesHostLockMonitor;
void snes_host_lock_monitor_reset(SnesHostLockMonitor *m);
/* Note one completed present. Returns false once the lock has evidently
 * failed (30+ presents with a mean interval under 85% of expected). A gap
 * of more than four periods (a pause, a menu) restarts the measurement. */
bool snes_host_lock_monitor_note(SnesHostLockMonitor *m, double now,
                                 double expected_period);

#ifdef __cplusplus
}
#endif
