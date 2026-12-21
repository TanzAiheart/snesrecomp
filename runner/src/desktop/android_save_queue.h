#pragma once
/* Sequenced Android save requests (state save/load, SRAM reload).
 *
 * The UI/JNI thread enqueues, the emulation thread drains in order in
 * snesrecomp_android_commands(). A queue (not a single request slot)
 * means a rapid save -> load, or an SRAM import racing a pause flush,
 * can never silently overwrite the earlier request. Each accepted
 * request carries a monotonically increasing sequence number (starting
 * at 1, never 0) so the UI can poll the completion status for exactly
 * the operation it asked for. The queue itself is not synchronized:
 * the owner (android_host.c) holds a mutex around every call.
 *
 * Slot indices: 0..SNES_SAVESTATE_SLOTS-1 numbered,
 * SNES_SAVESTATE_QUICK_SLOT (12) is Quick, -1 for non-slot operations.
 * Out-of-range slot requests clamp into [0, SNES_SAVESTATE_QUICK_SLOT]
 * so Quick can never collapse onto a numbered slot. */
#include <stdbool.h>
#include "../save_state_slots.h"

enum {
  kAndroidSaveOp_None = 0,
  kAndroidSaveOp_Save = 1,
  kAndroidSaveOp_Load = 2,
  kAndroidSaveOp_ReloadSram = 3,
};
enum {
  kAndroidSaveResult_None = 0,
  kAndroidSaveResult_Ok = 1,
  kAndroidSaveResult_Failed = 2,
};

#define ANDROID_SAVE_QUEUE_CAPACITY 16

typedef struct {
  int op;       /* enum kAndroidSaveOp_* */
  int slot;     /* 0..12, or -1 for ReloadSram */
  int sequence; /* >= 1 */
} AndroidSaveRequest;

typedef struct {
  AndroidSaveRequest requests[ANDROID_SAVE_QUEUE_CAPACITY];
  int head;          /* index of the oldest queued request */
  int count;         /* queued requests, 0..CAPACITY */
  int next_sequence; /* sequence for the next accepted request */
} AndroidSaveQueue;

static inline void android_save_queue_init(AndroidSaveQueue *queue) {
  queue->head = 0;
  queue->count = 0;
  queue->next_sequence = 1;
}

static inline int android_save_clamp_slot(int slot) {
  if (slot < 0) return 0;
  if (slot > SNES_SAVESTATE_QUICK_SLOT) return SNES_SAVESTATE_QUICK_SLOT;
  return slot;
}

/* Enqueue one request. Returns its sequence number, or 0 when the
 * queue is full (the request was NOT accepted; the caller can report
 * that immediately instead of losing it silently). */
static inline int android_save_queue_push(AndroidSaveQueue *queue, int op,
                                          int slot) {
  if (queue->count >= ANDROID_SAVE_QUEUE_CAPACITY) return 0;
  int tail = (queue->head + queue->count) % ANDROID_SAVE_QUEUE_CAPACITY;
  int sequence = queue->next_sequence;
  queue->requests[tail].op = op;
  queue->requests[tail].slot =
      op == kAndroidSaveOp_ReloadSram ? -1 : android_save_clamp_slot(slot);
  queue->requests[tail].sequence = sequence;
  queue->count++;
  queue->next_sequence = sequence == 0x7fffffff ? 1 : sequence + 1;
  return sequence;
}

static inline bool android_save_queue_pop(AndroidSaveQueue *queue,
                                          AndroidSaveRequest *out) {
  if (queue->count <= 0) return false;
  *out = queue->requests[queue->head];
  queue->head = (queue->head + 1) % ANDROID_SAVE_QUEUE_CAPACITY;
  queue->count--;
  return true;
}

static inline bool android_save_queue_has_reload(
    const AndroidSaveQueue *queue) {
  for (int i = 0; i < queue->count; i++) {
    int index = (queue->head + i) % ANDROID_SAVE_QUEUE_CAPACITY;
    if (queue->requests[index].op == kAndroidSaveOp_ReloadSram)
      return true;
  }
  return false;
}

/* A pause flush writes live SRAM over save.srm. When an SRAM import
 * (reload) is queued, the file on disk is the imported image and the
 * live SRAM is still the pre-import one, so flushing would overwrite
 * the import before it is read. Suppress the flush in that case; the
 * queued reload + reset makes live SRAM match the file. */
static inline bool android_save_should_flush_sram(int pause_request,
                                                  bool reload_pending) {
  return pause_request == 1 && !reload_pending;
}
