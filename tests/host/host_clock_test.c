/*
 * host_clock_test.c — the desktop host's pacing clock (runner/src/desktop/
 * host_clock.c), checked in isolation.
 *
 * These cases came up from SuperMetroidRecomp with the clock itself. Each one
 * is a bug that shipped: a lag frame that made the next N frames burst, a
 * paused window whose wall-time debt was repaid as a sprint, a loader whose
 * 18 hardware periods were counted a second time as 17 extra iterations.
 */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdbool.h>

#include "host_clock.h"

#ifdef SNES_TEST_REFERENCE_CLOCK
#define COMPLETE(c, start, now, debt, periods) \
  ((void)(start), snes_host_clock_simulation_done(c, now, debt, periods))
#else
#define COMPLETE snes_host_clock_simulation_done_from_start
#endif

static void completed_work_is_not_idle(double work, double present) {
  SnesHostClock c;
  snes_host_clock_reset(&c, 0, SNES_HOST_NTSC_HZ, 60);
  double now=0, idle=0;
  for(unsigned i=0;i<120;++i) {
    if(now<c.next_simulation) {idle+=c.next_simulation-now;now=c.next_simulation;}
    double started=now;now+=work;
    COMPLETE(&c,started,now,false,1);now+=present;
  }
  printf("host work=%.3f present=%.3f: wall=%.6f idle=%.6f fps=%.3f\n",
      work,present,now,idle,120/now);
  assert(idle<1e-9 && fabs(now-120*(work+present))<1e-9);
}

int main(void) {
  /* Slow CPU work and serial guest/presentation work must run at their real
   * capacity; re-anchoring after completion adds an artificial idle period. */
  completed_work_is_not_idle(0.018,0);
  completed_work_is_not_idle(0.011,0.008);
  const double sim = SNES_HOST_NTSC_HZ;
  const unsigned rates[] = {60, 90, 120, 144, 165, 240, 360};
  for (unsigned r = 0; r < sizeof(rates) / sizeof(rates[0]); ++r) {
    SnesHostClock clock;
    snes_host_clock_reset(&clock, 0, sim, rates[r]);
    for (int ms = 0; ms <= 10000; ++ms) {
      double now = ms / 1000.0;
      while (snes_host_clock_simulation_due(&clock, now))
        snes_host_clock_simulation_done(&clock, now, false, 1);
      if (snes_host_clock_presentation_due(&clock, now))
        snes_host_clock_presentation_done(&clock, now);
      double alpha = snes_host_clock_alpha(&clock, now);
      assert(alpha >= 0 && alpha <= 1);
    }
    /* Ten seconds of NTSC frames, whatever the presentation rate. */
    assert(clock.simulation_frames == 601);
    assert(clock.presentations >= rates[r] * 10 - 1 &&
           clock.presentations <= rates[r] * 10 + 1);
  }

  /* Realtime play must discard stalled wall-time debt: five seconds without
   * a simulated frame is one frame, not three hundred. */
  SnesHostClock stalled;
  snes_host_clock_reset(&stalled, 0, sim, 144);
  snes_host_clock_presentation_done(&stalled, 5);
  assert(stalled.simulation_frames == 0 && snes_host_clock_simulation_due(&stalled, 5));
  while (snes_host_clock_simulation_due(&stalled, 5))
    snes_host_clock_simulation_done(&stalled, 5, false, 1);
  assert(stalled.simulation_frames == 1);
  SnesHostClock dispatch;
  snes_host_clock_reset(&dispatch,0,sim,144);
  COMPLETE(&dispatch,5,5,false,1);
  assert(dispatch.simulation_frames==1 && !snes_host_clock_simulation_due(&dispatch,5));
  /* Dropping a late dispatch cannot throw away genuine multi-period guest
   * work; preserve-debt loading still retains its original clock phase. */
  snes_host_clock_reset(&dispatch,0,sim,144);
  COMPLETE(&dispatch,5,5.1,false,18);
  assert(fabs(dispatch.next_simulation-(5+18/sim))<1e-9);
  snes_host_clock_reset(&dispatch,0,sim,144);
  COMPLETE(&dispatch,5,5.1,true,18);
  assert(fabs(dispatch.next_simulation-18/sim)<1e-9);

  /* A title may ask to PRESERVE the debt (a loading phase that refills a
   * guest-driven audio queue) -- then the backlog is repaid in full. */
  SnesHostClock loading;
  snes_host_clock_reset(&loading, 0, sim, 144);
  while (snes_host_clock_simulation_due(&loading, 5))
    snes_host_clock_simulation_done(&loading, 5, true, 1);
  assert(loading.simulation_frames == 301);

  /* A frame that spanned 18 hardware periods already generated their audio.
   * Waiting those periods must not trigger 17 extra game iterations. */
  SnesHostClock extended;
  snes_host_clock_reset(&extended, 0, sim, 165);
  snes_host_clock_simulation_done(&extended, 0.23, true, 18);
  assert(fabs(extended.next_simulation - 18 / sim) < 1e-9);
  assert(!snes_host_clock_simulation_due(&extended, 0.29));
  snes_host_clock_simulation_done(&extended, 18 / sim, false, 1);
  assert(fabs(extended.next_simulation - 19 / sim) < 1e-9);

  /* A PAL title passes its own rate; nothing in the clock is NTSC. */
  SnesHostClock pal;
  snes_host_clock_reset(&pal, 0, 50.0, 50.0);
  for (int ms = 0; ms <= 1000; ++ms) {
    double now = ms / 1000.0;
    while (snes_host_clock_simulation_due(&pal, now))
      snes_host_clock_simulation_done(&pal, now, false, 1);
  }
  assert(pal.simulation_frames >= 50 && pal.simulation_frames <= 51); /* 1.0 vs 50 x 0.02 in floating point */

  /* Presentation-rate policy: an explicit supported fps wins, otherwise the
   * display's refresh, clamped; garbage falls back to 60. */
  assert(snes_host_valid_fps(0) && snes_host_valid_fps(144) && !snes_host_valid_fps(100));
  assert(snes_host_presentation_hz(0, 165) == 165);
  assert(snes_host_presentation_hz(0, 1000) == 360);
  assert(snes_host_presentation_hz(0, NAN) == 60);
  assert(snes_host_presentation_hz(120, 165) == 120);
  assert(snes_host_presentation_hz(100, 165) == 165);

  /* Refresh lock: a whole number of refreshes per frame when refresh/N is
   * within 0.4% of the game's rate, nothing otherwise. */
  {
    const double tol = SNES_HOST_REFRESH_LOCK_TOLERANCE;
    const unsigned max = SNES_HOST_REFRESH_LOCK_MAX;
    static const struct { double hz; unsigned want; } kLock[] = {
      {60, 1}, {60000.0 / 1001, 1}, {120, 2}, {120000.0 / 1001, 2},
      {180, 3}, {240, 4}, {240000.0 / 1001, 4}, {360, 6},
      /* No whole multiple: these keep the timer (and FrameBlend). */
      {74.97, 0}, {75, 0}, {90, 0}, {100, 0}, {144, 0}, {165, 0},
      {50, 0}, {30, 0}, {59.5, 0}, {61, 0},
    };
    for (size_t i = 0; i < sizeof(kLock) / sizeof(kLock[0]); ++i) {
      unsigned got = snes_host_refresh_lock(kLock[i].hz, sim, tol, max);
      if (got != kLock[i].want)
        printf("refresh lock %.4f Hz: got %u, want %u\n", kLock[i].hz, got, kLock[i].want);
      assert(got == kLock[i].want);
    }
    /* 600 Hz would be 10 refreshes: past the cap. A PAL title locks to 50. */
    assert(snes_host_refresh_lock(600, sim, tol, max) == 0);
    assert(snes_host_refresh_lock(100, 50.0, tol, max) == 2);
    assert(snes_host_refresh_lock(NAN, sim, tol, max) == 0);
    assert(snes_host_refresh_lock(60, 0, tol, max) == 0);
    assert(snes_host_refresh_lock(0, sim, tol, max) == 0);

    /* Capped turbo: k times the guest rate; 0/1/out of range = uncapped. */
    assert(snes_host_turbo_speed_valid(0) && snes_host_turbo_speed_valid(2) &&
           snes_host_turbo_speed_valid(4) && snes_host_turbo_speed_valid(16));
    assert(!snes_host_turbo_speed_valid(1) && !snes_host_turbo_speed_valid(17));
    assert(snes_host_turbo_hz(sim, 0) == 0 && snes_host_turbo_hz(sim, 1) == 0);
    assert(snes_host_turbo_hz(sim, 17) == 0 && snes_host_turbo_hz(0, 2) == 0);
    assert(snes_host_turbo_hz(NAN, 2) == 0);
    assert(fabs(snes_host_turbo_hz(sim, 2) - 2 * sim) < 1e-9);
    assert(fabs(snes_host_turbo_hz(50.0, 4) - 200.0) < 1e-9);
    {
      /* A clock reset to the capped rate, with frames that take no time,
       * runs exactly k frames per guest period: 2x for 10 s is 1,202 frames
       * at NTSC. Slow frames drop their debt as usual (no catch-up burst). */
      SnesHostClock fast;
      const double hz = snes_host_turbo_hz(sim, 2);
      snes_host_clock_reset(&fast, 0, hz, 60);
      double t = 0;
      unsigned frames = 0;
      while (t < 10.0) {
        if (!snes_host_clock_simulation_due(&fast, t)) { t = fast.next_simulation; continue; }
        snes_host_clock_simulation_done_from_start(&fast, t, t, false, 1);
        ++frames;
      }
      assert(frames >= 1201 && frames <= 1203);
    }

    /* The floor: a locked clock whose presents block once per refresh never
     * waits on its own timer, and one whose presents do not block runs at
     * most 5% fast instead of bursting. */
    const double locked = 60.0, period = 1 / locked;
    SnesHostClock lock;
    snes_host_clock_reset(&lock, 0, locked * SNES_HOST_REFRESH_LOCK_FLOOR, locked);
    double now = 0, waited = 0;
    for (int i = 0; i < 600; ++i) {
      if (!snes_host_clock_simulation_due(&lock, now)) { waited += lock.next_simulation - now; now = lock.next_simulation; }
      double started = now;
      now = (floor(now / period + 1e-9) + 1) * period;  /* present returns at the next vblank */
      snes_host_clock_simulation_done_from_start(&lock, started, now, false, 1);
    }
    assert(waited == 0);
    snes_host_clock_reset(&lock, 0, locked * SNES_HOST_REFRESH_LOCK_FLOOR, locked);
    now = 0;
    for (int i = 0; i < 600; ++i) {
      if (!snes_host_clock_simulation_due(&lock, now)) now = lock.next_simulation;
      double started = now;
      now += 0.002;                                     /* presents return at once */
      snes_host_clock_simulation_done_from_start(&lock, started, now, false, 1);
    }
    assert(599 / (now - 0.002) <= locked * SNES_HOST_REFRESH_LOCK_FLOOR * 1.0001);

    /* The cadence monitor: blocking presents pass, non-blocking ones fail
     * after 30 samples, and a pause restarts the measurement. */
    SnesHostLockMonitor m;
    snes_host_lock_monitor_reset(&m);
    bool ok = true;
    for (int i = 0; i <= 120 && ok; ++i)
      ok = snes_host_lock_monitor_note(&m, i * period + (i % 3) * 0.0004, period);
    assert(ok);
    snes_host_lock_monitor_reset(&m);
    int failed_at = -1;
    for (int i = 0; i <= 120; ++i)
      if (!snes_host_lock_monitor_note(&m, i * 0.004, period)) { failed_at = i; break; }
    assert(failed_at >= 30 && failed_at <= 32);
    snes_host_lock_monitor_reset(&m);
    for (int i = 0; i <= 20; ++i) assert(snes_host_lock_monitor_note(&m, i * 0.004, period));
    assert(snes_host_lock_monitor_note(&m, 1.0, period));   /* a pause: start over */
    for (int i = 1; i <= 25; ++i) assert(snes_host_lock_monitor_note(&m, 1.0 + i * 0.004, period));
  }

  puts("host_clock: all checks passed");
  return 0;
}
