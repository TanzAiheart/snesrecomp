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

void snes_host_clock_turbo_done(SnesHostClock *c, double now,
                                double elapsed_periods) {
  double deadline = c->next_simulation + elapsed_periods / c->simulation_hz;
  double floor_at = now - SNES_HOST_TURBO_DEBT_PERIODS / c->simulation_hz;
  c->next_simulation = fmax(deadline, floor_at);
  ++c->simulation_frames;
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
      m->samples = m->slow_run = 0;   /* a pause or menu, not a cadence */
    } else {
      double ratio = interval / expected_period;
      m->mean = m->samples ? m->mean + 0.1 * (interval - m->mean) : interval;
      m->ratio = m->samples ? m->ratio + 0.1 * (ratio - m->ratio) : ratio;
      m->slow_run = ratio >= SNES_HOST_PACING_SLOW_RATIO ? m->slow_run + 1 : 0;
      ++m->samples;
    }
  }
  m->last = now;
  if (snes_host_lock_monitor_slow(m)) return false;
  return m->samples < 30 || m->ratio >= 0.85;
}

bool snes_host_lock_monitor_slow(const SnesHostLockMonitor *m) {
  return m->slow_run >= SNES_HOST_PACING_SLOW_RUN;
}

double snes_host_pacing_backoff(double previous, double held_for) {
  if (!(previous > 0) || !(held_for < SNES_HOST_PACING_STABLE))
    return SNES_HOST_PACING_RETRY_MIN;
  return fmin(previous * 2, SNES_HOST_PACING_RETRY_MAX);
}

bool snes_host_vsync_near_rate(double refresh_hz, double simulation_hz) {
  return isfinite(refresh_hz) && isfinite(simulation_hz) && refresh_hz > 0 &&
         fabs(refresh_hz - simulation_hz) <= SNES_HOST_VSYNC_NEAR_HZ;
}

void snes_host_vsync_fallback_reset(SnesHostVsyncFallback *f) {
  *f = (SnesHostVsyncFallback){0};
}

bool snes_host_vsync_fallback_update(SnesHostVsyncFallback *f, double now) {
  if (f->until > 0 && now >= f->until) {
    f->until = 0;
    f->retried_at = now;
    snes_host_lock_monitor_reset(&f->monitor);
  }
  return f->until > 0;
}

void snes_host_vsync_fallback_engage(SnesHostVsyncFallback *f, double now) {
  if (f->until > 0) return;
  f->backoff = snes_host_pacing_backoff(
      f->backoff, f->retried_at > 0 ? now - f->retried_at : INFINITY);
  f->until = now + f->backoff;
  ++f->fallbacks;
  snes_host_lock_monitor_reset(&f->monitor);
}

bool snes_host_vsync_fallback_note(SnesHostVsyncFallback *f, double now,
                                   double expected_period) {
  if (f->until > 0) return false;
  snes_host_lock_monitor_note(&f->monitor, now, expected_period);
  if (!snes_host_lock_monitor_slow(&f->monitor)) return false;
  snes_host_vsync_fallback_engage(f, now);
  return true;
}

/* ---- Vsync-aligned presentation: the vblank estimator ------------------- */

static bool valid_period(double p) { return isfinite(p) && p >= 1e-3 && p <= 0.1; }

/* Median of n (<= SNES_HOST_VBLANK_SAMPLES) values; sorts `v` in place. */
static double median(double *v, unsigned n) {
  for (unsigned i = 1; i < n; ++i) {
    double x = v[i];
    unsigned j = i;
    while (j > 0 && v[j - 1] > x) { v[j] = v[j - 1]; --j; }
    v[j] = x;
  }
  return n & 1 ? v[n / 2] : 0.5 * (v[n / 2 - 1] + v[n / 2]);
}

/* Ring position of the i-th oldest sample. */
static unsigned slot(const SnesHostVblankEstimator *e, unsigned i) {
  return (e->head + SNES_HOST_VBLANK_SAMPLES - e->count + i) % SNES_HOST_VBLANK_SAMPLES;
}

static void push(SnesHostVblankEstimator *e, double t, int64_t k) {
  e->t[e->head] = t;
  e->k[e->head] = k;
  e->head = (e->head + 1) % SNES_HOST_VBLANK_SAMPLES;
  if (e->count < SNES_HOST_VBLANK_SAMPLES) ++e->count;
  e->last_t = t;
  e->last_k = k;
}

/* A new epoch: forget phase and samples, keep the period as the seed. */
static void restart(SnesHostVblankEstimator *e) {
  e->count = e->head = 0;
  e->misfits = 0;
  e->fitted = false;
  e->jitter = 0;
  ++e->epochs;
}

void snes_host_vblank_reset(SnesHostVblankEstimator *e, double hint_period) {
  *e = (SnesHostVblankEstimator){0};
  if (valid_period(hint_period)) e->hint = e->period = hint_period;
}

void snes_host_vblank_set_hint(SnesHostVblankEstimator *e, double hint_period) {
  if (!valid_period(hint_period)) return;
  if (e->hint > 0 && fabs(hint_period / e->hint - 1) <= 0.005) {
    e->hint = hint_period;
    return;
  }
  e->hint = e->period = hint_period;
  restart(e);
}

/* Period and anchor from the window: median pairwise slope, median offset. */
static void refit(SnesHostVblankEstimator *e) {
  double v[SNES_HOST_VBLANK_SAMPLES];
  unsigned half = e->count / 2, n = 0;
  for (unsigned i = 0; i + half < e->count; ++i) {
    unsigned a = slot(e, i), b = slot(e, i + half);
    if (e->k[b] > e->k[a]) v[n++] = (e->t[b] - e->t[a]) / (double)(e->k[b] - e->k[a]);
  }
  if (n) {
    double p = median(v, n);
    /* Small corrections only; a real change of rate starts a new epoch. */
    if (valid_period(p) && fabs(p / e->period - 1) < 0.02) e->period = p;
  }
  for (unsigned i = 0; i < e->count; ++i) {
    unsigned s = slot(e, i);
    v[i] = e->t[s] - (double)e->k[s] * e->period;
  }
  e->anchor = median(v, e->count);
  for (unsigned i = 0; i < e->count; ++i) {
    unsigned s = slot(e, i);
    v[i] = fabs(e->t[s] - (double)e->k[s] * e->period - e->anchor);
  }
  e->jitter = median(v, e->count);
  e->fitted = e->count >= SNES_HOST_VBLANK_FITTED;
}

/* After WARMUP samples of a new epoch: settle the seed period, index them. */
static void seed(SnesHostVblankEstimator *e) {
  double d[SNES_HOST_VBLANK_WARMUP];
  unsigned n = 0;
  for (unsigned i = 1; i < e->count; ++i)
    d[n++] = e->t[slot(e, i)] - e->t[slot(e, i - 1)];
  double interval = median(d, n);
  double p = e->hint > 0 ? e->hint : e->period;
  if (valid_period(p)) {
    /* Returns every refresh, or every N while presents run long: the hint
     * holds. Anything else means the hint is wrong for this display. */
    double ratio = interval / p, whole = floor(ratio + 0.5);
    if (whole < 1 || fabs(ratio - whole) > 0.15) p = interval;
  } else {
    p = interval;
  }
  if (!valid_period(p)) return;
  e->period = p;
  double t0 = e->t[slot(e, 0)];
  int64_t prev = -1;
  for (unsigned i = 0; i < e->count; ++i) {
    unsigned s = slot(e, i);
    int64_t k = llround((e->t[s] - t0) / p);
    if (k <= prev) k = prev + 1;
    e->k[s] = prev = k;
  }
  e->last_k = prev;
  e->anchor = t0;
  refit(e);
}

void snes_host_vblank_note(SnesHostVblankEstimator *e, double t) {
  if (!isfinite(t)) return;
  ++e->samples;
  if (e->count && (t <= e->last_t || t - e->last_t > 0.5)) restart(e);
  if (!e->count) {
    if (!valid_period(e->period)) e->period = valid_period(e->hint) ? e->hint : 1.0 / 60;
    push(e, t, 0);
    e->anchor = t;
    return;
  }
  if (e->count < SNES_HOST_VBLANK_WARMUP) {
    /* Provisional indexes; seed() redoes them once the period is settled. */
    push(e, t, e->last_k + 1);
    if (e->count == SNES_HOST_VBLANK_WARMUP) seed(e);
    return;
  }
  double p = e->period;
  int64_t k = llround((t - e->anchor) / p);
  double residual = t - (e->anchor + (double)k * p);
  bool misfit = k <= e->last_k || fabs(residual) > 0.25 * p;
  e->misfits = (e->misfits << 1 | misfit) & 0xffff;
  if (misfit) {
    /* A second return within one refresh, or far off the fit. Six of the
     * last sixteen: the display is no longer the one fitted. */
    ++e->rejected;
    unsigned recent = 0;
    for (unsigned bits = e->misfits; bits; bits &= bits - 1) ++recent;
    if (recent >= 6) {
      restart(e);
      push(e, t, 0);
      e->anchor = t;
    }
    return;
  }
  push(e, t, k);
  refit(e);
}

bool snes_host_vblank_fitted(const SnesHostVblankEstimator *e) { return e->fitted; }

double snes_host_vblank_period(const SnesHostVblankEstimator *e) {
  if (valid_period(e->period)) return e->period;
  return valid_period(e->hint) ? e->hint : 0;
}

double snes_host_vblank_next(const SnesHostVblankEstimator *e, double at) {
  double p = snes_host_vblank_period(e);
  if (!(p > 0) || !e->count) return at;
  /* Before the fit: a grid through the last return at the seed period. */
  double base = e->count >= SNES_HOST_VBLANK_WARMUP ? e->anchor : e->last_t;
  double n = ceil((at - base) / p - 1e-9);
  return base + n * p;
}

SnesHostVsyncPlan snes_host_vsync_plan(const SnesHostVblankEstimator *e, double now,
                                       double margin, double last_scanout) {
  SnesHostVsyncPlan plan = {.scanout = snes_host_vblank_next(e, now + margin),
                            .wait_until = now, .present = true};
  double p = snes_host_vblank_period(e);
  if (!(p > 0) || !(last_scanout > 0)) return plan;
  if (plan.scanout < last_scanout + 0.5 * p) {
    /* That refresh already has its present. Wake when it is scanned out,
     * as a blocking present would have, and present for the next one. */
    plan.scanout = snes_host_vblank_next(e, last_scanout + 0.5 * p);
    plan.wait_until = plan.scanout - p;
    plan.present = false;
    return plan;
  }
  if (margin < p && now < plan.scanout - p) {
    /* Dispatched now, a quick present could still make the vblank before
     * the one planned, and show this alpha a refresh early. Wait for it. */
    plan.wait_until = plan.scanout - p;
    plan.present = false;
    return plan;
  }
  double gap = floor((plan.scanout - last_scanout) / p + 0.5);
  plan.skipped = gap > 1 ? (unsigned)(gap - 1) : 0;
  return plan;
}

bool snes_host_vsync_presented(SnesHostVblankEstimator *e, double dispatched_at,
                               double scanout, double returned_at) {
  double p = snes_host_vblank_period(e);
  bool blocked = !(p > 0) || returned_at - dispatched_at >= 0.25 * p ||
                 returned_at >= scanout - 0.25 * p;
  snes_host_vblank_note(e, blocked ? returned_at : scanout);
  return blocked;
}

double snes_host_vsync_margin(double margin, double period, double scanout,
                              double returned_at) {
  if (!(period > 0)) return margin;
  double lo = fmin(0.0005, 0.25 * period), hi = 2.5 * period;
  if (!(margin > 0)) margin = 0.25 * period;
  else if (returned_at > scanout + 0.5 * period) margin = margin * 1.5 + 0.0005;
  else if (returned_at < scanout - 0.5 * period) margin -= 0.5 * period;  /* early */
  else margin -= 0.000005;   /* 1 ms back down over 200 presents */
  return fmax(lo, fmin(hi, margin));
}
