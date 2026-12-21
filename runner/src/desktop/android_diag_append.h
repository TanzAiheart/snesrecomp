/* Diagnostics text appends that never truncate silently.
 *
 * Every append keeps the buffer NUL-terminated and returns the new
 * used length (always <= buf_size - 1). When text does not fit, the
 * tail is replaced with an explicit "[diagnostics truncated]"
 * marker so a saved/shared dump can never look complete when a
 * section (long shader parameter list, rumble events) was cut.
 * Pure header logic; unit-tested in tests/host/android_diag_test.c. */
#pragma once

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define ANDROID_DIAG_TRUNCATED_MARKER "[diagnostics truncated]\n"

/* Force the truncation marker into the last bytes of the buffer,
 * overwriting whatever partial line was there. Returns the new used
 * length. A buffer too small for the marker keeps what fits of it. */
static inline int android_diag_mark_truncated(char *buf, int buf_size) {
  const char *marker = ANDROID_DIAG_TRUNCATED_MARKER;
  int marker_len = (int)strlen(marker);
  if (!buf || buf_size <= 0) return 0;
  if (buf_size - 1 <= marker_len) {
    memcpy(buf, marker, (size_t)(buf_size - 1));
    buf[buf_size - 1] = 0;
    return buf_size - 1;
  }
  int at = buf_size - 1 - marker_len;
  /* Start the marker on its own line when there is room for the
   * newline; the byte before it may be mid-line partial text. */
  if (at > 0 && buf[at - 1] != '\n') {
    buf[at - 1] = '\n';
  }
  memcpy(buf + at, marker, (size_t)marker_len);
  buf[buf_size - 1] = 0;
  return buf_size - 1;
}

/* Append formatted text at buf[used]. On overflow the marker above
 * replaces the tail instead of leaving a silently cut line. */
static inline int android_diag_appendf(char *buf, int buf_size, int used,
                                       const char *fmt, ...) {
  if (!buf || buf_size <= 0) return 0;
  if (used < 0) used = 0;
  if (used >= buf_size - 1) return android_diag_mark_truncated(buf, buf_size);
  va_list ap;
  va_start(ap, fmt);
  int wrote = vsnprintf(buf + used, (size_t)(buf_size - used), fmt, ap);
  va_end(ap);
  if (wrote < 0) {
    buf[used] = 0;
    return used;
  }
  if (wrote >= buf_size - used)
    return android_diag_mark_truncated(buf, buf_size);
  return used + wrote;
}

/* Append a plain string (e.g. a snapshotted section). */
static inline int android_diag_append(char *buf, int buf_size, int used,
                                      const char *text) {
  if (!text) text = "";
  return android_diag_appendf(buf, buf_size, used, "%s", text);
}
