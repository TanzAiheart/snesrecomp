/* Android save-request queue: sequencing, Quick-slot clamping, and the
 * SRAM-import pause-flush suppression rule. Pure header logic; build:
 *   cc -std=c11 -Irunner/src tests/host/android_save_queue_test.c -o /tmp/q
 */
#include <assert.h>
#include <stdio.h>
#include "desktop/android_save_queue.h"

int main(void) {
  AndroidSaveQueue queue;
  AndroidSaveRequest request;
  android_save_queue_init(&queue);

  /* Quick (12) survives clamping; out-of-range values clamp to the
   * numbered/Quick range instead of collapsing Quick onto slot 9. */
  assert(android_save_clamp_slot(-3) == 0);
  assert(android_save_clamp_slot(0) == 0);
  assert(android_save_clamp_slot(11) == 11);
  assert(android_save_clamp_slot(12) == SNES_SAVESTATE_QUICK_SLOT);
  assert(android_save_clamp_slot(99) == SNES_SAVESTATE_QUICK_SLOT);

  /* A rapid save -> load keeps both, in order, with distinct
   * sequences (the old single request slot lost the save). */
  int save_seq = android_save_queue_push(&queue, kAndroidSaveOp_Save, 12);
  int load_seq = android_save_queue_push(&queue, kAndroidSaveOp_Load, 12);
  assert(save_seq >= 1 && load_seq == save_seq + 1);
  assert(queue.count == 2);
  assert(android_save_queue_pop(&queue, &request));
  assert(request.op == kAndroidSaveOp_Save && request.slot == 12);
  assert(request.sequence == save_seq);
  assert(android_save_queue_pop(&queue, &request));
  assert(request.op == kAndroidSaveOp_Load && request.slot == 12);
  assert(request.sequence == load_seq);
  assert(!android_save_queue_pop(&queue, &request));

  /* SRAM import ordering: while a reload is queued, a pause flush
   * must not overwrite the imported save.srm with pre-import SRAM.
   * Without a reload, the pause flush still runs. */
  assert(android_save_should_flush_sram(1, false));
  assert(!android_save_should_flush_sram(1, true));
  assert(!android_save_should_flush_sram(0, false));
  assert(!android_save_queue_has_reload(&queue));
  int reload_seq =
      android_save_queue_push(&queue, kAndroidSaveOp_ReloadSram, 7);
  assert(reload_seq > load_seq);
  assert(android_save_queue_has_reload(&queue));
  assert(!android_save_should_flush_sram(
      1, android_save_queue_has_reload(&queue)));
  assert(android_save_queue_pop(&queue, &request));
  assert(request.op == kAndroidSaveOp_ReloadSram && request.slot == -1);
  assert(request.sequence == reload_seq);
  assert(!android_save_queue_has_reload(&queue));
  assert(android_save_should_flush_sram(
      1, android_save_queue_has_reload(&queue)));

  /* A full queue refuses new requests (sequence 0) instead of
   * overwriting queued ones. */
  for (int i = 0; i < ANDROID_SAVE_QUEUE_CAPACITY; i++)
    assert(android_save_queue_push(&queue, kAndroidSaveOp_Save, i % 13) > 0);
  assert(android_save_queue_push(&queue, kAndroidSaveOp_Load, 0) == 0);
  assert(queue.count == ANDROID_SAVE_QUEUE_CAPACITY);
  int previous = 0;
  while (android_save_queue_pop(&queue, &request)) {
    assert(request.sequence > previous);
    previous = request.sequence;
  }

  puts("android save queue sequencing/clamp/import-ordering passed");
  return 0;
}
