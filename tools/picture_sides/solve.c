/* See solve.h. Method after rages4calm's ws_picture_extend.c. */
#include "solve.h"
#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

enum { W = 2 * kBsCols, kMaxLabels = 100, kSweeps = 6, kPx = 192, kMirror = 0 };
/* Costs are in units of the picture's own typical tile-to-tile change. */
static float kFold = .45f, kFoldCell = .06f, kNoSource = 40.f, kRepeat = .25f, kEdge = 2.5f;

/* The picture followed by its mirror image: W columns. Solving always works
 * on the right side; for the left one the picture is flipped first. */
typedef struct {
  int rows, side, n, unique, labels;
  uint16_t *tile;            /* world cell -> unique tile */
  float *dist;               /* unique x unique */
  uint8_t *bar;              /* world cell barred */
  int8_t dx[kMaxLabels], dy[kMaxLabels];
  int16_t *src;              /* [x][y][label] -> world cell or -1 */
  float *own;                /* [x][y][label] cost of the choice itself */
  uint8_t pick[kBsMaxSide][kBsMaxRows];
} S;

static float D(const S *s, int a, int b) {
  return s->dist[(size_t)s->tile[a] * s->unique + s->tile[b]];
}
/* What putting b after a costs: how far b is from what follows a in the
 * world, and a from what precedes b. */
static float Mix(float n, float p) {
  if (n < 0 && p < 0) return 3;
  if (n < 0) return 1.5f * p;
  if (p < 0) return 1.5f * n;
  return n < p ? n + .5f * p : p + .5f * n;
}
static float Across(const S *s, int a, int b) {
  if (a < 0 || b < 0) return 3;
  int ca = a % W, cb = b % W;
  if (cb == ca + 1 && a / W == b / W) return 0;
  /* What follows the picture's last column is not known. */
  float n = ca != kBsCols - 1 && ca < W - 1 ? D(s, a + 1, b) : -1;
  float p = cb != kBsCols && cb > 0 ? D(s, a, b - 1) : -1;
  return Mix(n, p);
}
static float Down(const S *s, int a, int b) {
  if (a < 0 || b < 0) return 3;
  if (b == a + W) return 0;
  float n = a / W < s->rows - 1 ? D(s, a + W, b) : -1;
  float p = b >= W ? D(s, a, b - W) : -1;
  return Mix(n, p);
}
static int16_t *Src(const S *s, int x, int y) {
  return s->src + ((size_t)x * s->rows + y) * s->labels;
}
static float *Own(const S *s, int x, int y) {
  return s->own + ((size_t)x * s->rows + y) * s->labels;
}

/* Steps worth trying: the best for the whole height and for bands of it. */
static bool Labels(S *s) {
  const int rows = s->rows, maxdy = rows > 6 ? rows - 6 : 0, count = (kBsCols - 1) * (2 * maxdy + 1);
  float *fit = malloc(sizeof(float) * count * rows), *v = malloc(sizeof(float) * count);
  uint8_t *used = calloc(count, 1), *got = calloc(count, 1);
  bool ok = fit && v && used && got;
  s->labels = 1; s->dx[kMirror] = 0; s->dy[kMirror] = 0;
  if (ok) {
    int c = 0;
    for (int dx = 1; dx < kBsCols; dx++)
      for (int dy = -maxdy; dy <= maxdy; dy++, c++) {
        int depth = kBsCols - dx < 3 ? kBsCols - dx : 3;
        for (int y = 0; y < rows; y++) {
          float *f = &fit[(size_t)c * rows + y], m = 0;
          int from = y - dy;
          if (from < 0 || from >= rows) { *f = -1; continue; }
          for (int j = 0; j < depth; j++)
            m += D(s, y * W + kBsCols - 1 - j, from * W + kBsCols - 1 - j - dx);
          *f = m / depth + (dx < 4 ? kRepeat * (4 - dx) / 4 : 0);
        }
      }
    static const struct { int h, step, keep; } B[] = { {0, 1, 20}, {4, 2, 4}, {2, 1, 2}, {1, 1, 2} };
    for (int b = 0; b < 4; b++) {
      int h = B[b].h ? B[b].h : rows;
      for (int y0 = 0; y0 + h <= rows; y0 += B[b].step) {
        for (int i = 0; i < count; i++) {
          v[i] = 0;
          for (int y = y0; y < y0 + h; y++) {
            float f = fit[(size_t)i * rows + y];
            if (f < 0) { if (B[b].h) { v[i] = FLT_MAX; break; } f = 1.5f; }
            v[i] += f;
          }
        }
        memset(used, 0, count);
        for (int k = 0; k < B[b].keep && s->labels < kMaxLabels; k++) {
          int best = -1; float bv = FLT_MAX;
          for (int i = 0; i < count; i++) if (!used[i] && v[i] < bv) { bv = v[i]; best = i; }
          if (best < 0) break;
          used[best] = 1;
          if (got[best]) continue;
          got[best] = 1;
          s->dx[s->labels] = (int8_t)(best / (2 * maxdy + 1) + 1);
          s->dy[s->labels++] = (int8_t)(best % (2 * maxdy + 1) - maxdy);
        }
      }
    }
  }
  free(fit); free(v); free(used); free(got);
  return ok;
}

static void Column(S *s, int x, bool right, const float *down) {
  const int n = s->labels, rows = s->rows;
  float best[kMaxLabels], next[kMaxLabels];
  static uint8_t back[kBsMaxRows][kMaxLabels];
  for (int y = 0; y < rows; y++) {
    const int16_t *here = Src(s, x, y);
    const float *base = Own(s, x, y);
    int l0 = x ? Src(s, x - 1, y)[s->pick[x - 1][y]] : y * W + kBsCols - 1;
    int r0 = right && x + 1 < s->side ? Src(s, x + 1, y)[s->pick[x + 1][y]] : -2;
    float own[kMaxLabels];
    for (int l = 0; l < n; l++) {
      own[l] = base[l] + (x ? 1 : kEdge) * Across(s, l0, here[l]);
      if (r0 != -2) own[l] += Across(s, here[l], r0);
    }
    if (!y) { memcpy(best, own, sizeof best); continue; }
    const float *c = down + ((size_t)x * rows + y) * n * n;
    for (int l = 0; l < n; l++) { next[l] = FLT_MAX; back[y][l] = 0; }
    for (int f = 0; f < n; f++, c += n)
      for (int l = 0; l < n; l++) {
        float q = best[f] + c[l];
        if (q < next[l]) { next[l] = q; back[y][l] = (uint8_t)f; }
      }
    for (int l = 0; l < n; l++) best[l] = next[l] + own[l];
  }
  int l = 0;
  for (int i = 1; i < n; i++) if (best[i] < best[l]) l = i;
  for (int y = rows - 1; y >= 0; y--) { s->pick[x][y] = (uint8_t)l; if (y) l = back[y][l]; }
}

static float Total(const S *s) {
  float t = 0;
  for (int x = 0; x < s->side; x++)
    for (int y = 0; y < s->rows; y++) {
      int l = s->pick[x][y], h = Src(s, x, y)[l];
      t += Own(s, x, y)[l] + (x ? 1 : kEdge) * Across(s, x ? Src(s, x - 1, y)[s->pick[x - 1][y]] : y * W + kBsCols - 1, h);
      if (y) t += Down(s, Src(s, x, y - 1)[s->pick[x][y - 1]], h);
    }
  return t;
}

static bool Side(S *s, uint16_t *out, bool flipped) {
  if (!Labels(s)) return false;
  const int n = s->labels, rows = s->rows;
  const size_t cells = (size_t)s->side * rows;
  s->src = malloc(cells * n * sizeof(*s->src));
  s->own = malloc(cells * n * sizeof(*s->own));
  float *down = malloc(cells * n * n * sizeof(float));
  bool ok = s->src && s->own && down;
  if (ok) {
    for (int x = 0; x < s->side; x++)
      for (int y = 0; y < rows; y++)
        for (int l = 0; l < n; l++) {
          int from = -1; float c = 0;
          if (l == kMirror) {
            from = y * W + kBsCols + x;
            c = kFoldCell + (x ? 0 : kFold);
          } else {
            int k = x / s->dx[l] + 1, r = y - s->dy[l] * k;
            if (r >= 0 && r < rows) from = r * W + kBsCols + x - s->dx[l] * k;
            if (s->dx[l] < 4) c = kRepeat * (4 - s->dx[l]) / 4;
          }
          if (from >= 0 && s->bar[from]) from = -1;
          Src(s, x, y)[l] = (int16_t)from;
          Own(s, x, y)[l] = from < 0 ? kNoSource : c;
        }
    for (int x = 0; x < s->side; x++)
      for (int y = 1; y < rows; y++) {
        const int16_t *a = Src(s, x, y - 1), *h = Src(s, x, y);
        float *c = down + ((size_t)x * rows + y) * n * n;
        for (int f = 0; f < n; f++) for (int l = 0; l < n; l++) *c++ = Down(s, a[f], h[l]);
      }
    /* Several starts (each side column by column, or all one step), keep the
     * cheapest: the column solver alone can stop at a poor answer. */
    uint8_t keep[kBsMaxSide][kBsMaxRows]; float bt = FLT_MAX;
    for (int start = -1; start < 6 && start < n; start++) {
      if (start < 0) for (int x = 0; x < s->side; x++) Column(s, x, false, down);
      else memset(s->pick, start, sizeof s->pick);
      for (int w = 0; w < kSweeps; w++) {
        uint8_t was[kBsMaxSide][kBsMaxRows]; memcpy(was, s->pick, sizeof was);
        for (int x = 0; x < s->side; x++) Column(s, x, true, down);
        if (!memcmp(was, s->pick, sizeof was)) break;
      }
      float t = Total(s);
      if (t < bt) { bt = t; memcpy(keep, s->pick, sizeof keep); }
    }
    for (int x = 0; x < s->side; x++)
      for (int y = 0; y < rows; y++) {
        int h = Src(s, x, y)[keep[x][y]];
        if (h < 0) h = y * W + kBsCols + x;
        int c = h % W; bool f = c >= kBsCols;
        if (f) c = W - 1 - c;
        if (flipped) c = kBsCols - 1 - c;   /* solved flipped, shown flipped back */
        out[y * s->side + (flipped ? s->side - 1 - x : x)] =
            (uint16_t)((h / W * kBsCols + c) | (f ? BS_FLIP : 0));
      }
  }
  free(s->src); free(s->own); free(down);
  return ok;
}

bool picture_sides_solve(const uint8_t *rgb, int rows, int side,
                             const uint8_t *barred, uint16_t *left, uint16_t *right) {
  if (rows < 2 || rows > kBsMaxRows || side < 1 || side > kBsMaxSide) return false;
  S s; memset(&s, 0, sizeof s);
  s.rows = rows; s.side = side;
  const int cells = rows * kBsCols;
  uint8_t *px = malloc((size_t)cells * 2 * kPx);
  uint16_t *id = malloc(sizeof(uint16_t) * cells * 2);   /* [cell*2 + flip] */
  s.tile = malloc(sizeof(uint16_t) * rows * W);
  s.bar = malloc(rows * W);
  bool ok = px && id && s.tile && s.bar;
  for (int i = 0; ok && i < cells * 2; i++) {
    uint8_t *t = px + (size_t)s.unique * kPx;
    const uint8_t *from = rgb + ((size_t)(i / 2 / kBsCols) * 8 * 256 + (i / 2 % kBsCols) * 8) * 3;
    for (int y = 0; y < 8; y++)
      for (int x = 0; x < 8; x++)
        memcpy(t + (y * 8 + x) * 3, from + (y * 256 + (i & 1 ? 7 - x : x)) * 3, 3);
    int u = 0;
    while (u < s.unique && memcmp(px + (size_t)u * kPx, t, kPx)) u++;
    if (u == s.unique) s.unique++;
    id[i] = (uint16_t)u;
  }
  if (ok) s.dist = malloc(sizeof(float) * s.unique * s.unique);
  ok = ok && s.dist;
  if (ok) {
    for (int a = 0; a < s.unique; a++)
      for (int b = a; b < s.unique; b++) {
        const uint8_t *p = px + (size_t)a * kPx, *q = px + (size_t)b * kPx; int32_t sum = 0;
        for (int i = 0; i < kPx; i++) sum += (p[i] - q[i]) * (p[i] - q[i]);
        s.dist[(size_t)a * s.unique + b] = s.dist[(size_t)b * s.unique + a] = sqrtf((float)sum / kPx);
      }
    float sum = 0; int n = 0;
    for (int y = 0; y < rows; y++)
      for (int x = 0; x + 1 < kBsCols; x++) {
        float d = s.dist[(size_t)id[(y * kBsCols + x) * 2] * s.unique + id[(y * kBsCols + x + 1) * 2]];
        if (d > 0) { sum += d; n++; }
      }
    ok = n > 0;
    float k = ok ? n / sum : 0;
    for (int i = 0; i < s.unique * s.unique; i++) s.dist[i] *= k;
  }
  for (int f = 0; ok && f < 2; f++) {
    for (int y = 0; y < rows; y++)
      for (int c = 0; c < W; c++) {
        int o = c < kBsCols ? c : W - 1 - c, fl = c >= kBsCols;
        if (f) { o = kBsCols - 1 - o; fl = !fl; }
        s.tile[y * W + c] = id[(y * kBsCols + o) * 2 + fl];
        s.bar[y * W + c] = barred ? barred[y * kBsCols + o] : 0;
      }
    ok = Side(&s, f ? left : right, f != 0);
  }
  free(px); free(id); free(s.tile); free(s.bar); free(s.dist);
  return ok;
}

/* solve <rows> <side> <fold> [x0 y0 x1 y1 ...barred cells] < rgb > cells */
#include <stdio.h>
int main(int argc, char **argv) {
  static uint8_t rgb[256 * 256 * 3], bar[kBsMaxRows * kBsCols];
  static uint16_t l[kBsMaxRows * kBsMaxSide], r[kBsMaxRows * kBsMaxSide];
  if (argc < 4) return 2;
  int rows = atoi(argv[1]), side = atoi(argv[2]);
  if (rows < 2 || rows > kBsMaxRows || side < 1 || side > kBsMaxSide) return 2;
  kFold = (float)atof(argv[3]);
  for (int i = 4; i + 3 < argc; i += 4)
    for (int y = atoi(argv[i + 1]); y <= atoi(argv[i + 3]); y++)
      for (int x = atoi(argv[i]); x <= atoi(argv[i + 2]); x++) bar[y * kBsCols + x] = 1;
  size_t want = (size_t)rows * 8 * 256 * 3;
  if (fread(rgb, 1, want, stdin) != want) return 1;
  if (!picture_sides_solve(rgb, rows, side, bar, l, r)) return 1;
  for (int y = 0; y < rows; y++) {
    for (int i = 0; i < side; i++) printf("%d ", l[y * side + i]);
    for (int i = 0; i < side; i++) printf("%d ", r[y * side + i]);
    putchar('\n');
  }
  return 0;
}
