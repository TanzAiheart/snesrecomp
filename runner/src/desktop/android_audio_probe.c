/* How long Android takes from an app's block to the speaker. SDL keeps its
 * AAudio stream to itself, so a second, silent stream opened the same way is
 * timed instead: frames written against the frame the device reports as heard.
 * Runs only while the sound timing readout is on. docs/SOUND_TIMING.md */
#include "sound_timing.h"

#include <aaudio/AAudio.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

enum { kRate = 48000, kBlock = 480, kSdlQueuedBlocks = 2 }; /* as host_main.c opens SDL's */

static _Atomic int s_delay_us = -1, s_path;  /* path: 0 unknown, 1 fast, 2 slow */
static _Atomic bool s_run;
static pthread_t s_thread;
static bool s_started;

static struct {
  void *lib;
  aaudio_result_t (*createStreamBuilder)(AAudioStreamBuilder **);
  void (*setSampleRate)(AAudioStreamBuilder *, int32_t);
  void (*setChannelCount)(AAudioStreamBuilder *, int32_t);
  void (*setFormat)(AAudioStreamBuilder *, aaudio_format_t);
  void (*setPerformanceMode)(AAudioStreamBuilder *, aaudio_performance_mode_t);
  void (*setBufferCapacityInFrames)(AAudioStreamBuilder *, int32_t);
  aaudio_result_t (*openStream)(AAudioStreamBuilder *, AAudioStream **);
  aaudio_result_t (*deleteBuilder)(AAudioStreamBuilder *);
  aaudio_result_t (*requestStart)(AAudioStream *);
  aaudio_result_t (*requestStop)(AAudioStream *);
  aaudio_result_t (*closeStream)(AAudioStream *);
  aaudio_result_t (*write)(AAudioStream *, const void *, int32_t, int64_t);
  aaudio_result_t (*getTimestamp)(AAudioStream *, clockid_t, int64_t *, int64_t *);
  int64_t (*getFramesWritten)(AAudioStream *);
  aaudio_performance_mode_t (*getPerformanceMode)(AAudioStream *);
  int32_t (*getSampleRate)(AAudioStream *);
  int32_t (*getFramesPerBurst)(AAudioStream *);
  int32_t (*getBufferSizeInFrames)(AAudioStream *);
} a;

static bool Load(void) {
  if (a.lib) return true;
  void *lib = dlopen("libaaudio.so", RTLD_NOW);
  if (!lib) return false;
#define SYM(field, name) if (!(*(void **)&a.field = dlsym(lib, name))) { dlclose(lib); return false; }
  SYM(createStreamBuilder, "AAudio_createStreamBuilder")
  SYM(setSampleRate, "AAudioStreamBuilder_setSampleRate")
  SYM(setChannelCount, "AAudioStreamBuilder_setChannelCount")
  SYM(setFormat, "AAudioStreamBuilder_setFormat")
  SYM(setPerformanceMode, "AAudioStreamBuilder_setPerformanceMode")
  SYM(setBufferCapacityInFrames, "AAudioStreamBuilder_setBufferCapacityInFrames")
  SYM(openStream, "AAudioStreamBuilder_openStream")
  SYM(deleteBuilder, "AAudioStreamBuilder_delete")
  SYM(requestStart, "AAudioStream_requestStart")
  SYM(requestStop, "AAudioStream_requestStop")
  SYM(closeStream, "AAudioStream_close")
  SYM(write, "AAudioStream_write")
  SYM(getTimestamp, "AAudioStream_getTimestamp")
  SYM(getFramesWritten, "AAudioStream_getFramesWritten")
  SYM(getPerformanceMode, "AAudioStream_getPerformanceMode")
  SYM(getSampleRate, "AAudioStream_getSampleRate")
  SYM(getFramesPerBurst, "AAudioStream_getFramesPerBurst")
  SYM(getBufferSizeInFrames, "AAudioStream_getBufferSizeInFrames")
#undef SYM
  a.lib = lib;
  return true;
}

static AAudioStream *Open(void) {
  AAudioStreamBuilder *b;
  AAudioStream *s = NULL;
  if (a.createStreamBuilder(&b) != AAUDIO_OK) return NULL;
  a.setSampleRate(b, kRate);
  a.setChannelCount(b, 2);
  a.setFormat(b, AAUDIO_FORMAT_PCM_I16);
  a.setPerformanceMode(b, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
  a.setBufferCapacityInFrames(b, 2 * kBlock);
  if (a.openStream(b, &s) != AAUDIO_OK) s = NULL;
  a.deleteBuilder(b);
  if (s && a.requestStart(s) != AAUDIO_OK) { a.closeStream(s); s = NULL; }
  return s;
}

static void *Run(void *unused) {
  (void)unused;
  static const int16_t silence[2 * kBlock];
  bool failed = false;
  while (atomic_load(&s_run)) {
    AAudioStream *s = Open();
    if (!s) {
      if (!failed) fprintf(stderr, "[sound] Android output: cannot open a stream to time\n");
      failed = true;
      usleep(500000);
      continue;
    }
    const double rate = a.getSampleRate(s);
    const bool fast = a.getPerformanceMode(s) == AAUDIO_PERFORMANCE_MODE_LOW_LATENCY;
    atomic_store(&s_path, fast ? 1 : 2);
    int blocks = 0;
    bool told = false;
    double mean = 0;
    /* Until switched off, or the output changes (write then fails). */
    while (atomic_load(&s_run) && a.write(s, silence, kBlock, 500000000) >= 0) {
      if (++blocks % 10) continue;
      int64_t frame, at;
      struct timespec t;
      if (a.getTimestamp(s, CLOCK_MONOTONIC, &frame, &at) != AAUDIO_OK) {
        if (blocks == 500 && mean == 0)
          fprintf(stderr, "[sound] Android output: the phone does not report its delay\n");
        continue;
      }
      clock_gettime(CLOCK_MONOTONIC, &t);
      const double now = t.tv_sec * 1e9 + t.tv_nsec;
      /* The next frame written is heard once all before it are. */
      const double ms = (double)(a.getFramesWritten(s) - frame) * 1000 / rate - (now - (double)at) / 1e6;
      if (ms < 0 || ms > 3000) continue;
      mean = mean > 0 ? mean + (ms - mean) * 0.1 : ms;
      atomic_store(&s_delay_us, (int)(mean * 1000));
      if (blocks >= 200 && !told) {
        told = true;
        fprintf(stderr, "[sound] Android output: %s path, %.0f Hz, burst %d, buffer %d, %.0f ms to be heard\n",
                fast ? "fast" : "slow", rate, a.getFramesPerBurst(s), a.getBufferSizeInFrames(s), mean);
        fflush(stderr);
      }
    }
    a.requestStop(s);
    a.closeStream(s);
    atomic_store(&s_delay_us, -1);
    atomic_store(&s_path, 0);
  }
  return NULL;
}

void SoundTimingProbe(bool on) {
  if (on == s_started) return;
  if (on) {
    if (!Load()) return;
    atomic_store(&s_run, true);
    s_started = pthread_create(&s_thread, NULL, Run, NULL) == 0;
  } else {
    atomic_store(&s_run, false);
    pthread_join(s_thread, NULL);
    s_started = false;
  }
}

double SoundTimingDeviceDelay(void) {
  const int us = atomic_load(&s_delay_us);
  return us < 0 ? -1 : us / 1000.0 + kSdlQueuedBlocks * kBlock * 1000.0 / kRate;
}
const char *SoundTimingDevicePath(void) {
  const int p = atomic_load(&s_path);
  return p == 1 ? "FAST" : p == 2 ? "SLOW" : "";
}
