# Smooth motion: vsync-aligned decoupled presentation

A title can draw pictures between two 60 Hz game frames: it decouples
presentation (`presentation_hz`) and the host calls its `draw_frame` with an
`alpha` between the last two simulated frames. Super Metroid has done this
since the host clock was shared. That path is timer-paced at swap interval 0:
on a fixed 74, 144 or 240 Hz panel the presents tear or land unevenly against
the refreshes, and `alpha` is taken at the moment the present is dispatched,
not the moment it is seen.

This page describes the opt-in that fixes the presentation side. It does not
interpolate anything by itself; what moves between frames is still the
title's `draw_frame`. It is the engine item E3 of the smooth-motion design.
Presentation only: the guest runs the same frames with it on or off.

## Opting in

```c
static double MyPresentationHz(double refresh) { return smooth ? refresh : 0; }
static int MyPresentationVsync(void) { return smooth; }

static const SnesDesktopHostGame kGameHost = {
    ...
    .presentation_hz    = MyPresentationHz,
    .presentation_vsync = MyPresentationVsync,
};
```

`presentation_vsync` is asked only while `presentation_hz` decouples. While it
returns nonzero, and play is paced and real-time, the host:

- presents with **swap interval 1**, one present per display refresh;
- computes `alpha` for the **predicted scanout** of that present: the first
  predicted vblank at least a margin after the present is dispatched;
- runs the next game frame when that scanout reaches the frame's deadline, so
  `alpha` climbs from about 0 to about 1 across each game frame in even steps
  of `refresh period × 60.0988`;
- never queues two presents for one refresh: if the refresh the plan lands on
  already has one, it waits for that refresh to pass. A present that would
  miss its vblank is planned for the one it will actually make, with the
  `alpha` for that one, and the refreshes in between are counted as missed;
- turns on `glFinish` after each OpenGL swap (as the refresh lock does), so a
  swap returns at the flip;
- re-reads the refresh rate in the 0.25 s display check that already follows
  display changes; a change of more than 0.5% restarts the estimate.

The host falls back to today's timer-paced decoupled path, at swap interval 0,
during turbo, `--unpaced`, `DisableFrameDelay`, netplay, capture mode, dummy
or offscreen video, and on the software renderer. `FramePacing = lock` stays
out of force while presentation is decoupled, as before. A title without the
hook, or returning 0, behaves exactly as before; Super Metroid does not set it.

The log says which path is in force:
`presentation: vsync-aligned, one present per refresh (display reports 74.973 Hz)`
or `presentation: timer-paced at swap interval 0 (turbo, unpaced, netplay or this presenter)`.

## Where the scanout time comes from

The display's own vblank timestamp is not good enough: at 240 Hz the DWM value
(`DwmGetCompositionTimingInfo`, the `vblank_seconds` column of FRAME_TIMING)
was often several refreshes stale ([FRAME_PACING.md](FRAME_PACING.md)). The
host phase-locks to its own present-return times instead
(`SnesHostVblankEstimator`, `runner/src/desktop/host_clock.c`):

- **Samples.** A blocking swap with interval 1 returns at a vblank. The
  estimator keeps the last 64 returns with their vblank index; vblank *k* is
  at `anchor + k × period`.
- **Period.** The median of 32 pairwise slopes across the window, accepted
  when within 2% of the current estimate. A real change of rate starts a new
  epoch instead.
- **Phase.** The median of the samples' offsets. Late returns (a scheduling
  hiccup) and missed refreshes (an index that skips) do not move a median.
- **Rejection.** A return more than a quarter refresh from the fit is
  rejected. Six rejections in the last sixteen, a gap over 0.5 s, or a new
  hint more than 0.5% off start a new epoch.
- **Seeding.** After eight returns of a new epoch, the period is the display's
  reported refresh (SDL's mode for the window's display, else DWM's period)
  when the return intervals are a whole multiple of it, and their median
  otherwise. So a wrong hint is overruled; the hint never sets the phase.
- **Presents that do not wait.** A present that comes back at once and well
  before its scanout was queued, not waited for (SDL's Direct3D 11 renderer
  has a flip queue). The host then waits for the compositor (`DwmFlush`), whose
  return is a vblank sample. Where there is none, the predicted vblank is noted
  instead and presents stay on the predicted grid rather than spinning.
- **Margin.** The time a present needs before its vblank starts at a quarter
  refresh. It grows by half, plus 0.5 ms, when a present lands a refresh
  late, drops by half a refresh when one lands half a refresh early, and
  otherwise shrinks by 5 µs per present, within 0.5 ms (or a quarter refresh,
  if less) and 2.5 refreshes.

The per-present plan (`snes_host_vsync_plan`) is a pure function of the
estimator, the time, the margin and the last planned scanout, so the whole
loop is checked against synthetic displays in `tests/host/host_clock_test.c`.

## Measuring it

`SNESRECOMP_FRAME_TIMING=<csv>` now also writes:

- two columns in the per-frame CSV: `present_alpha` (the first present of
  that frame) and `scanout_seconds` (its predicted scanout; 0 when not
  vsync-aligned);
- `<csv>.presents.csv`, one row per present in every mode: `frame`,
  `dispatch_seconds`, `return_seconds`, `alpha`, `aligned`,
  `scanout_seconds`, the estimator's `vblank_period_seconds` and whether it
  is `fitted`, whether the present `blocked` and whether the host waited for
  the compositor (`flushed`), the `margin_seconds`, and DWM's
  `dwm_vblank_seconds` / `dwm_refresh_seconds` for comparison.

On a working display, successive `scanout_seconds` should be one refresh
apart, `return_seconds − scanout_seconds` should sit near 0, and `alpha` should
rise in even steps within each `frame`.

## Results, 2026-12-19

**Unit test** (`tests/host/host_clock_test.c`, synthetic displays; returns
carry 0.2 ms latency, 0-0.6 ms jitter, a 1.5 ms late return 3% of the time and,
for the estimator cases, a missed refresh 2% of the time):

| Case | Period error | Next vblank error |
| --- | --- | --- |
| 239.76 Hz, hint 240 | −0.019% | +0.003 ms |
| switch to 144 Hz, hint not updated | −0.043% (one new epoch) | −0.095 ms |
| switch to 74.97 Hz, hint updated, 24 returns later | −0.020% | +0.079 ms |
| 240 Hz with a 60 Hz hint | −0.002% | −0.023 ms |
| 144 Hz after a 2 s pause | +0.021% | −0.046 ms |

The full loop (simulation on the host clock, presents blocking at the
synthetic vblank, game frames costing 1.2 ms and 3.6 ms 5% of the time),
10 s each, counted after 2 s:

| Display | Presents / refreshes | Two on one refresh | Planned vblank wrong | Even alpha steps |
| --- | --- | --- | --- | --- |
| 239.76 Hz | 1,887 / 1,918 | 0 | 10 | 1,406 / 1,406 |
| 144 Hz | 1,152 / 1,152 | 0 | 0 | 671 / 671 |
| 74.97 Hz | 600 / 600 | 0 | 0 | 119 / 119 |
| 120 Hz | 960 / 960 | 0 | 0 | 479 / 479 |
| 165 Hz | 1,320 / 1,320 | 0 | 0 | 839 / 839 |
| 60 Hz | 480 / 480 | 0 | 0 | (one present per frame) |
| 144 Hz, phase moves by 0.45 refresh at 5 s | 1,152 / 1,152 | 0 | 0 | 671 / 671 |
| 240 Hz, presents take 5 ms | 945 / 1,919 (every other) | 0 | 16 | 464 / 464 |
| 144 Hz, presents do not block | 1,152 in 8 s (144.0/s) | 0 | - | 671 / 671 |

Every case keeps `alpha` in [0, 1], never decreasing within a game frame, and
runs 602 game frames in 10 s.

**Host, functional only.** The frame pacing test ROM, with a scratch copy of
its port opting in, 900 frames on a hidden desktop (no window on the user's
screen) of a 74.97 Hz display, frames 150 on:

| Run | Presents/s | Planned scanouts 1 refresh apart | α out of [0, 1] / decreasing | Even α steps | Period (DWM) | Return − scanout, median (p1..p99) |
| --- | --- | --- | --- | --- | --- | --- |
| OpenGL | 75.05 | 935 / 935 | 0 / 0 | 186 / 186 | 13.3389 ms (13.3380) | +0.020 ms (−0.35..+1.11) |
| Direct3D 11 | 75.05 | 935 / 935 | 0 / 0 | 186 / 186 | 13.3373 ms (13.3333) | −0.007 ms (−0.46..+1.40) |

A hidden desktop has no real scanout. Presents there do block at the display's
rate, but whether a swap waits by itself or the host has to wait for the
compositor changed from run to run, for both presenters. These runs show the
loop works (one present per refresh, no doubles, correct `alpha`), not that the
picture is smooth on a panel.

**Guest state.** The per-frame WRAM CRC and CPU registers
(`SNESRECOMP_STATE_TRACE`) were byte-identical over 900 frames for
vsync-aligned OpenGL, vsync-aligned Direct3D 11, timer-paced decoupled and
lockstep presentation, and over 300 frames for an unpaced run with the hook on
(which falls back as described). Kirby Super Star and Super Mario World, which
do not opt in, passed the six-mode exactness check against the same engine
without this change (WRAM every frame, exit counters, last-frame state).

## Not verified here

The only display available was 74.97 Hz, and nothing was run on it visibly.
Still to check on real hardware, ideally with the frame pacing kit:

- 120, 144, 165 and 240 Hz panels: `return_seconds − scanout_seconds` near 0,
  one present per refresh, and whether motion actually looks even. At 240 Hz
  the refresh lock showed 3/5-refresh pairs with OpenGL in a DWM-composed
  window; whether interval-1 swaps hold every refresh there is unknown.
- Direct3D 11 with `DwmFlush` on a real composed desktop, exclusive
  fullscreen (where there is no compositor to wait for), and VRR displays
  (where "the refresh" follows the presents).
- Latency: a present waits for the next vblank after it is drawn, as with any
  vsync; plus the one frame any between-frames interpolation costs.
- Mixed refresh rates on two monitors and dragging the window between them.
