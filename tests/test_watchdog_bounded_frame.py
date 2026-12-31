"""The frame watchdog abandons a stuck frame, but not a slow one: a run bounded by
a master-clock deadline ends by itself, and unwinding it crashes the bridge."""
from pathlib import Path
import shutil
import subprocess
import sys

import pytest

ROOT = Path(__file__).resolve().parents[1]

HARNESS = r'''
#include <setjmp.h>
#include <stdio.h>
#include <time.h>
#include "common_cpu_infra.h"
#include "common_rtl.h"
#include "cpu_state.h"
#include "snes/snes.h"
CpuState g_cpu;
bool RtlGuestScopeActive(void) { return false; }
void RtlGuestScopeCheckpoint(void) {}
bool snes_refresh_at_beam(void) { return false; }
uint64_t snes_next_refresh(const Snes *snes, uint64_t after) { (void)snes; return after; }
static clock_t fake;
clock_t clock(void) { return fake; }
static int armed;
int interp_bridge_master_deadline_armed(void) { return armed; }
int snes_frame_counter;
uint8 g_ram[0x20000];
static int run(int bounded) {
  armed = bounded; fake = 0;
  WatchdogFrameStart();
  if (setjmp(g_watchdog_jmp)) return 1;
  fake = 9 * CLOCKS_PER_SEC;
  for (int i = 0; i < 40000; i++) WatchdogCheck();
  return 0;
}
int main(void) {
  snes_frame_counter = 5;
  if (run(1) || g_watchdog_tripped) { puts("a bounded frame was abandoned"); return 1; }
  if (!run(0) || !g_watchdog_tripped) { puts("a stuck frame was not abandoned"); return 1; }
  if (run(1) || g_watchdog_tripped) { puts("the state of the last trip stayed"); return 1; }
  puts("PASS");
  return 0;
}
'''


@pytest.mark.skipif(not sys.platform.startswith('linux'), reason='replaces clock() at link time')
def test_only_unbounded_frames_are_abandoned(tmp_path):
    cc = shutil.which('gcc')
    if cc is None:
        pytest.skip('gcc unavailable')
    src = tmp_path / 'watchdog.c'
    src.write_text(HARNESS)
    exe = tmp_path / 'watchdog'
    subprocess.run([cc, '-std=gnu11', '-O1', '-w', '-Irunner/src', '-Irunner/src/snes',
                    str(src), 'runner/src/common_cpu_infra.c',
                    '-ffunction-sections', '-fdata-sections', '-Wl,--gc-sections',
                    '-lm', '-o', str(exe)],
                   cwd=ROOT, check=True, capture_output=True, text=True)
    run = subprocess.run([str(exe)], capture_output=True, text=True)
    assert run.returncode == 0, run.stdout + run.stderr
