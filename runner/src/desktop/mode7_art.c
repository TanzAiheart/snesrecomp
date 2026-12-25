#include "mode7_art.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * The file, little endian (written by the port, docs/GPU_HD_MODE7.md):
 *   "SNESM7A1", u32 sets, u32 tiles, u32 figures, u32 0
 *   sets:    u64 FNV-1a of the 256 characters, u32 patterns, u32 palettes,
 *            u8 used[256] (1: a colour that tells the palettes apart),
 *            u16 colours[palettes][256], u8 patterns[patterns][12] (3x3 tile
 *            numbers in rows, then 3 zeros), u32 tile[palettes][patterns],
 *            u32 fallback[palettes][256] (for a tile in an unknown place);
 *            tile numbers count from 1, 0 = none
 *   tiles:   u8[64][4]
 *   figures: u16 w, h; u16 from[h][w], to[h][w]: BGR555, 0x8000 = no sprite
 *   then, optional: text[menu], text[shader] ending in 0, "M7X1", u32 menu,
 *   u32 shader. The menu is for the app (MenuPack.java); an app that does
 *   not know these ignores them.
 */
enum { kCells = 128, kKey = 12, kMaxFigure = 64 };

typedef struct ArtSet {
  uint64_t characters;
  uint32_t patterns, palettes;
  const uint8_t *used, *keys;
  const uint16_t *colors;
  const uint32_t *tiles, *fallback;
  uint32_t *slots, slot_mask;       /* pattern + 1 by hash */
} ArtSet;
typedef struct ArtFigure { unsigned w, h, first; const uint16_t *from, *to; } ArtFigure;

struct SnesMode7Art {
  const char *shader;               /* in `file`, or NULL */
  uint8_t *file;
  ArtSet *sets;
  ArtFigure *figures;
  const uint8_t *tiles;
  uint32_t set_count, tile_count, figure_count;
  /* The last map: which set, which palette, each cell's pattern + 1. */
  bool known;
  int set, palette;
  uint16_t vram[kCells * kCells];
  uint32_t pattern[kCells * kCells], cells[kCells * kCells];
};

static uint32_t KeyHash(const uint8_t *k) {
  uint32_t h = 2166136261u;
  for (int i = 0; i < 9; i++) h = (h ^ k[i]) * 16777619u;
  return h ^ h >> 15;
}

typedef struct Reader { const uint8_t *p; size_t left; bool ok; } Reader;
static const void *Take(Reader *r, uint64_t count, size_t size) {
  const void *at = r->p;
  if (!r->ok || count > r->left / size) { r->ok = false; return NULL; }
  r->p += count * size; r->left -= (size_t)count * size;
  return at;
}
static uint32_t TakeU32(Reader *r) {
  uint32_t v = 0; const void *p = Take(r, 1, 4);
  if (p) memcpy(&v, p, 4);
  return v;
}

static bool ReadSet(Reader *r, ArtSet *s, uint32_t tile_count) {
  const void *hash = Take(r, 1, 8);
  if (hash) memcpy(&s->characters, hash, 8);
  s->patterns = TakeU32(r); s->palettes = TakeU32(r);
  if (!r->ok || !s->patterns || !s->palettes || s->patterns > 1u << 20 || s->palettes > 4096) return false;
  s->used = Take(r, 256, 1);
  s->colors = Take(r, (uint64_t)s->palettes * 256, 2);
  s->keys = Take(r, s->patterns, kKey);
  s->tiles = Take(r, (uint64_t)s->palettes * s->patterns, 4);
  s->fallback = Take(r, (uint64_t)s->palettes * 256, 4);
  if (!r->ok) return false;
  for (uint64_t i = 0, n = (uint64_t)s->palettes * s->patterns; i < n; i++)
    if (s->tiles[i] > tile_count) return false;
  for (uint32_t i = 0; i < s->palettes * 256; i++)
    if (s->fallback[i] > tile_count) return false;
  uint32_t size = 1024;
  while (size < s->patterns * 2) size *= 2;
  s->slot_mask = size - 1;
  s->slots = calloc(size, sizeof(*s->slots));
  if (!s->slots) return false;
  for (uint32_t i = 0; i < s->patterns; i++) {
    uint32_t at = KeyHash(s->keys + i * kKey) & s->slot_mask;
    while (s->slots[at]) at = (at + 1) & s->slot_mask;
    s->slots[at] = i + 1;
  }
  return true;
}

static uint8_t *ReadFile(const char *path, size_t *size) {
  FILE *f = path && *path ? fopen(path, "rb") : NULL;
  if (!f) return NULL;
  uint8_t *data = NULL;
  long n = fseek(f, 0, SEEK_END) == 0 ? ftell(f) : -1;
  if (n > 0 && n < 256l << 20 && fseek(f, 0, SEEK_SET) == 0) {
    data = malloc((size_t)n);
    if (data && fread(data, 1, (size_t)n, f) != (size_t)n) { free(data); data = NULL; }
    *size = (size_t)n;
  }
  fclose(f);
  return data;
}

SnesMode7Art *SnesMode7ArtLoad(const char *path) {
  size_t size = 0;
  uint8_t *file = ReadFile(path, &size);
  if (!file) { fprintf(stderr, "[mode7-art] cannot read the art file\n"); return NULL; }
  SnesMode7Art *art = calloc(1, sizeof(*art));
  if (!art) { free(file); return NULL; }
  art->file = file;
  Reader r = {file, size, true};
  const void *magic = Take(&r, 8, 1);
  bool ok = magic && !memcmp(magic, "SNESM7A1", 8);
  art->set_count = TakeU32(&r); art->tile_count = TakeU32(&r); art->figure_count = TakeU32(&r);
  (void)TakeU32(&r);
  ok = ok && r.ok && art->set_count && art->set_count <= 64 && art->figure_count <= 65536;
  if (ok) {
    art->sets = calloc(art->set_count, sizeof(*art->sets));
    art->figures = calloc(art->figure_count + 1, sizeof(*art->figures));
    ok = art->sets && art->figures;
  }
  for (uint32_t i = 0; ok && i < art->set_count; i++) ok = ReadSet(&r, &art->sets[i], art->tile_count);
  if (ok) { art->tiles = Take(&r, art->tile_count, 256); ok = r.ok; }
  for (uint32_t i = 0; ok && i < art->figure_count; i++) {
    ArtFigure *f = &art->figures[i];
    const uint16_t *wh = Take(&r, 2, 2);
    ok = wh && wh[0] && wh[1] && wh[0] <= kMaxFigure && wh[1] <= kMaxFigure;
    if (!ok) break;
    f->w = wh[0]; f->h = wh[1];
    f->from = Take(&r, f->w * f->h, 2); f->to = Take(&r, f->w * f->h, 2);
    ok = r.ok;
    while (ok && f->first < f->w && (f->from[f->first] & 0x8000)) f->first++;
    ok = ok && f->first < f->w;     /* the top row has a dot */
  }
  if (ok && size >= 12 && !memcmp(file + size - 12, "M7X1", 4)) {
    uint32_t menu, shader;
    memcpy(&menu, file + size - 8, 4); memcpy(&shader, file + size - 4, 4);
    ok = shader && (uint64_t)menu + shader + 12 <= size && !file[size - 13];
    if (ok) art->shader = (const char *)file + size - 12 - shader;
  }
  if (!ok) {
    fprintf(stderr, "[mode7-art] not an art file, or damaged\n");
    SnesMode7ArtFree(art);
    return NULL;
  }
  fprintf(stderr, "[mode7-art] %u maps, %u tiles, %u figures\n",
          art->set_count, art->tile_count, art->figure_count);
  return art;
}

const char *SnesMode7ArtShader(const SnesMode7Art *art) { return art ? art->shader : NULL; }

void SnesMode7ArtFree(SnesMode7Art *art) {
  if (!art) return;
  for (uint32_t i = 0; art->sets && i < art->set_count; i++) free(art->sets[i].slots);
  free(art->sets); free(art->figures); free(art->file); free(art);
}

const uint8_t *SnesMode7ArtTiles(const SnesMode7Art *art, unsigned *count) {
  *count = art->tile_count;
  return art->tiles;
}

/* The palette the file knows that is closest to this one, or -1 when even that
 * one is another picture (a flash, a colour effect). */
static int NearestPalette(const ArtSet *s, const uint16_t palette[256]) {
  int best = -1, used = 0;
  uint32_t best_far = UINT32_MAX;
  for (int i = 0; i < 256; i++) used += s->used[i] != 0;
  for (uint32_t p = 0; p < s->palettes; p++) {
    const uint16_t *q = s->colors + p * 256;
    uint32_t far = 0;
    for (int i = 0; i < 256 && far < best_far; i++) {
      if (!s->used[i] || q[i] == palette[i]) continue;
      for (int shift = 0; shift < 15; shift += 5)
        far += (uint32_t)abs((q[i] >> shift & 31) - (palette[i] >> shift & 31));
    }
    if (far < best_far) { best_far = far; best = (int)p; }
  }
  return best_far <= (uint32_t)used * 6 ? best : -1;   /* 2 of 31 steps a channel */
}

bool SnesMode7ArtCells(SnesMode7Art *art, const uint16_t vram[32768], const uint16_t palette[256],
                       const uint32_t **cells, bool *changed) {
  *cells = art->cells; *changed = false;
  /* Low bytes: the map. High bytes: the characters. */
  bool new_set = !art->known;
  for (int i = 0; !new_set && i < kCells * kCells; i++) new_set = ((art->vram[i] ^ vram[i]) & 0xff00) != 0;
  if (new_set) {
    uint64_t hash = 14695981039346656037ull;
    for (int i = 0; i < kCells * kCells; i++) hash = (hash ^ (vram[i] >> 8)) * 1099511628211ull;
    art->set = -1;
    for (uint32_t i = 0; i < art->set_count; i++)
      if (art->sets[i].characters == hash) art->set = (int)i;
    art->palette = -1;
  }
  const ArtSet *s = art->set >= 0 ? &art->sets[art->set] : NULL;
  bool remap = new_set;
  if (s) {
    static const int kWrap = kCells - 1;
    for (int y = 0; y < kCells; y++) {
      bool same = !new_set;
      for (int dy = -1; same && dy <= 1; dy++) {
        const int row = ((y + dy) & kWrap) * kCells;
        same = !memcmp(art->vram + row, vram + row, kCells * 2);
      }
      if (same) continue;
      remap = true;
      for (int x = 0; x < kCells; x++) {
        uint8_t key[9];
        for (int i = 0; i < 9; i++)
          key[i] = (uint8_t)vram[((y + i / 3 - 1) & kWrap) * kCells + ((x + i % 3 - 1) & kWrap)];
        uint32_t at = KeyHash(key) & s->slot_mask, found;
        while ((found = s->slots[at]) && memcmp(s->keys + (found - 1) * kKey, key, 9)) at = (at + 1) & s->slot_mask;
        art->pattern[y * kCells + x] = found;
      }
    }
  }
  memcpy(art->vram, vram, sizeof(art->vram));
  art->known = true;
  if (!s) return false;
  const int nearest = NearestPalette(s, palette);
  if (nearest < 0) { art->palette = -1; return false; }
  if (!remap && nearest == art->palette) return true;
  art->palette = nearest;
  const uint32_t *tiles = s->tiles + (size_t)nearest * s->patterns, *fallback = s->fallback + nearest * 256;
  for (int i = 0; i < kCells * kCells; i++)
    art->cells[i] = art->pattern[i] ? tiles[art->pattern[i] - 1] : fallback[vram[i] & 255];
  *changed = true;
  return true;
}

void SnesMode7ArtFigures(const SnesMode7Art *art, const uint16_t *object, uint16_t *color,
                         unsigned step, unsigned width, unsigned height) {
  if (!art->figure_count) return;
#define SHOWS(x, y) (object[((y) * width + (x)) * step] & 0xff)
#define COLOR(x, y) color[((y) * width + (x)) * step]
  /* A figure is looked for at its first dot: a sprite dot with none to the
   * left and none above. */
  for (unsigned y = 0; y < height; y++) {
    for (unsigned x = 0; x < width; x++) {
      if (!SHOWS(x, y) || (x && SHOWS(x - 1, y)) || (y && SHOWS(x, y - 1))) continue;
      for (uint32_t i = 0; i < art->figure_count; i++) {
        const ArtFigure *f = &art->figures[i];
        if (x < f->first || x - f->first + f->w > width || y + f->h > height) continue;
        const unsigned left = x - f->first;
        bool same = true;
        for (unsigned k = 0; same && k < f->w * f->h; k++) {
          const unsigned fx = left + k % f->w, fy = y + k / f->w;
          same = (f->from[k] & 0x8000) ? true : SHOWS(fx, fy) && COLOR(fx, fy) == f->from[k];
        }
        if (!same) continue;
        for (unsigned k = 0; k < f->w * f->h; k++)
          if (!(f->from[k] & 0x8000)) COLOR(left + k % f->w, y + k / f->w) = f->to[k];
        break;
      }
    }
  }
#undef SHOWS
#undef COLOR
}
