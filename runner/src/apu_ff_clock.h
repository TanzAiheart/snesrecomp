/*
 * apu_ff_clock.h -- normal-tempo audio during CPU fast-forward.
 *
 * The CPU master clock is mapped onto a virtual master clock for the
 * SPC700/DSP timeline. At fast-forward factor F the virtual clock advances
 * at 1/F of the CPU clock, so when the host paces guest frames F times
 * faster than real time the sound sequencer still advances in real time:
 * music keeps its normal tempo and pitch, and sound commands written by
 * the fast CPU are scheduled into the real-time APU timeline in order.
 *
 * Factor changes rebase at the current CPU clock, so the virtual clock is
 * continuous (no jump, no catch-up burst) across 1x <-> 2x <-> 3x. After
 * fast-forward ends the virtual clock keeps its accumulated lag behind
 * the CPU clock and advances 1:1 again; new commands still land promptly
 * because the SPC timeline itself is the lagged one.
 *
 * Pure and header-only so the mapping can be unit-tested off-device.
 * Factor is stored in milli-units (1000 = 1x) to keep the mapping exact
 * integer arithmetic on the port-access hot path.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct RtlApuFfClock {
  uint32_t factor_milli; /* 1000 = 1x; >1000 = CPU fast-forward */
  uint64_t cpu_anchor;
  uint64_t virtual_anchor;
  bool anchored;
  uint64_t resyncs; /* discontinuities rebased (reset/state load) */
} RtlApuFfClock;

static inline void rtl_apu_ff_clock_init(RtlApuFfClock *clock) {
  clock->factor_milli = 1000;
  clock->cpu_anchor = 0;
  clock->virtual_anchor = 0;
  clock->anchored = false;
  clock->resyncs = 0;
}

/* Map a CPU master-clock value onto the virtual APU master clock.
 * A CPU clock behind the anchor means the machine was reset or a state
 * was loaded: rebase to identity rather than mapping into the past. */
static inline uint64_t rtl_apu_ff_virtual_master(RtlApuFfClock *clock,
                                                 uint64_t cpu_master) {
  if (!clock->anchored) {
    clock->cpu_anchor = cpu_master;
    clock->virtual_anchor = cpu_master;
    clock->anchored = true;
    return cpu_master;
  }
  if (cpu_master < clock->cpu_anchor) {
    clock->cpu_anchor = cpu_master;
    clock->virtual_anchor = cpu_master;
    ++clock->resyncs;
    return cpu_master;
  }
  uint64_t delta = cpu_master - clock->cpu_anchor;
  uint32_t factor = clock->factor_milli ? clock->factor_milli : 1000;
  /* delta * 1000 / factor without overflowing: split whole/remainder. */
  uint64_t scaled = (delta / factor) * 1000u +
                    (delta % factor) * 1000u / factor;
  return clock->virtual_anchor + scaled;
}

/* Change the fast-forward factor, rebasing so the virtual clock value at
 * `cpu_master` is unchanged. Factor is clamped to [1x, 8x]. */
static inline void rtl_apu_ff_set_factor(RtlApuFfClock *clock,
                                         uint64_t cpu_master, double factor) {
  if (!(factor >= 1.0)) factor = 1.0;
  if (factor > 8.0) factor = 8.0;
  uint32_t milli = (uint32_t)(factor * 1000.0 + 0.5);
  if (milli == clock->factor_milli && clock->anchored) return;
  uint64_t virtual_now = rtl_apu_ff_virtual_master(clock, cpu_master);
  clock->cpu_anchor = cpu_master;
  clock->virtual_anchor = virtual_now;
  clock->factor_milli = milli;
  clock->anchored = true;
}

static inline double rtl_apu_ff_factor(const RtlApuFfClock *clock) {
  return (double)(clock->factor_milli ? clock->factor_milli : 1000) / 1000.0;
}

static inline bool rtl_apu_ff_active(const RtlApuFfClock *clock) {
  return clock->factor_milli > 1000;
}

/* Guest-time lag of the APU timeline behind the CPU timeline, in master
 * clocks. Grows while fast-forwarding (music desync is inherent to
 * normal-tempo playback), then stays constant at 1x. */
static inline uint64_t rtl_apu_ff_lag_master(RtlApuFfClock *clock,
                                             uint64_t cpu_master) {
  uint64_t virtual_now = rtl_apu_ff_virtual_master(clock, cpu_master);
  return cpu_master > virtual_now ? cpu_master - virtual_now : 0;
}
