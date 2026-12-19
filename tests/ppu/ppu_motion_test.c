/* Smooth motion record (E1) and transformed render (E2), synthetic.
 * A live field is drawn line by line with a raster scroll split, a palette
 * change and OAM; the recorder captures it; the record is drawn again:
 *  - identity, k = 1: byte-identical to the live field;
 *  - integer transforms (BG1 scroll, a moved sprite): identical to a live
 *    field drawn with those registers;
 *  - k = 2 and 4 with a fractional BG1 move: each output column phase equals
 *    the live field at the floor()ed scroll for that phase; equal phases are
 *    drawn once;
 *  - history: latest / previous / drop, and that the live PPU is untouched.
 * No ROM or platform frontend. */
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "snes/ppu.h"
#include "snes/snes.h"
#include "snes_motion.h"

Snes *g_snes;
int snes_frame_counter;
unsigned char g_snesrecomp_last_hdmaen;

uint16_t WsShadowTile(int layer, int screen_x, uint32_t wrapped_y, uint16_t h, uint16_t m, uint16_t real_tile) {
  (void)layer; (void)screen_x; (void)wrapped_y; (void)h; (void)m;
  return real_tile;
}
bool WsShadowLayerActive(int layer) { (void)layer; return false; }
uint32_t WsShadowWorldX(int layer) { (void)layer; return 0; }
uint32_t WsShadowPresentWorldY(int layer, int screen_x) { (void)layer; (void)screen_x; return 0; }
uint32_t WsShadowScrollY(int layer) { (void)layer; return 0; }
void WsShadowOnVramWrite(uint16_t word_adr, uint16_t value) { (void)word_adr; (void)value; }

static int failures;
static void check(bool condition, const char *message) {
  if (!condition) { fprintf(stderr, "FAIL: %s\n", message); ++failures; }
}

enum { kW = 256, kH = 224, kPitch = kW * 4 };

static void set_pixel_4bpp(Ppu *ppu, unsigned tile_base, unsigned x, unsigned y, unsigned color) {
  const unsigned bit = 7 - x;
  uint16_t *lo = &ppu->vram[tile_base + y], *hi = &ppu->vram[tile_base + 8 + y];
  *lo = (uint16_t)((*lo & ~(0x0101u << bit)) | ((color & 1) << bit) | ((color >> 1 & 1) << (bit + 8)));
  *hi = (uint16_t)((*hi & ~(0x0101u << bit)) | ((color >> 2 & 1) << bit) | ((color >> 3 & 1) << (bit + 8)));
}

static void setup_scene(Ppu *ppu) {
  ppu_reset(ppu);
  ppu->inidisp = 0x0f;
  ppu->bgmode = 1;
  ppu->screenEnabled[0] = 0x11;   /* BG1 + OBJ */
  ppu->bgXsc[0] = 0x04;           /* BG1 map at word 0x400 */
  ppu->bgTileAdr = 0x0001;        /* BG1 tiles at word 0x1000 */
  ppu->obsel = 0x02;              /* OBJ tiles at word 0x4000, 8x8 / 16x16 */
  for (unsigned i = 0; i < 256; ++i)
    ppu->cgram[i] = (uint16_t)((i * 7 & 31) | ((i * 13 & 31) << 5) | ((i * 3 & 31) << 10));
  ppu->cgram[0] = 0;
  for (unsigned t = 0; t < 16; ++t)
    for (unsigned y = 0; y < 8; ++y)
      for (unsigned x = 0; x < 8; ++x) {
        set_pixel_4bpp(ppu, 0x1000 + t * 16, x, y, (t + x * 3 + y) % 15 + 1);
        set_pixel_4bpp(ppu, 0x4000 + t * 16, x, y, (x + y) & 1 ? 0 : (t + x) % 15 + 1);
      }
  for (unsigned i = 0; i < 32 * 32; ++i) ppu->vram[0x400 + i] = (uint16_t)((i * 5 + i / 32) % 16);
  for (unsigned slot = 0; slot < 128; ++slot) ppu->oam[slot * 2] = 0xf000;
  memset(ppu->highOam, 0, sizeof(ppu->highOam));
  /* Two sprites: slot 0 at (40, 30), slot 1 at (200, 120). */
  ppu->oam[0] = (uint16_t)(30 << 8 | 40); ppu->oam[1] = 0x0003;
  ppu->oam[2] = (uint16_t)(120 << 8 | 200); ppu->oam[3] = 0x0205;
}

typedef struct Field { int bg1_dx, bg1_dy, sprite_dx; } Field;

/* Draw a live field: a scroll split every 16 lines and a palette entry
 * that changes at line 100, as HDMA would. */
static void draw_field(Ppu *ppu, uint8_t *pixels, const Field *f) {
  setup_scene(ppu);
  ppu->oam[0] = (uint16_t)(30 << 8 | ((40 + f->sprite_dx) & 0xff));
  memset(pixels, 0xcd, (size_t)kPitch * kH);
  PpuBeginDrawing(ppu, pixels, kPitch, 0);
  ppu_runLine(ppu, 0);
  for (int line = 1; line <= kH; ++line) {
    ppu->hScroll[0] = (uint16_t)(5 + line / 16 + f->bg1_dx);
    ppu->vScroll[0] = (uint16_t)(3 + f->bg1_dy);
    if (line == 100) ppu->cgram[7] = 0x7c1f;
    ppu_runLine(ppu, line);
  }
  ++snes_frame_counter;
}

static int g_dx_numerator;   /* move BG1 by g_dx_numerator / g_dx_denominator px */
static int g_dx_denominator = 1;
static int g_sprite_dx;

static void move_line(void *context, const SnesMotionRecord *record,
    const SnesMotionPhase *phase, unsigned y, SnesRenderRegisters *regs) {
  (void)context; (void)record; (void)y;
  /* The layer's content moves left by d: it is sampled at x + fx + d. */
  const double d = (double)g_dx_numerator / g_dx_denominator;
  regs->hScroll[0] = (uint16_t)(regs->hScroll[0] + (int)floor(phase->fx + d + 1e-9));
}

static void move_oam(void *context, const SnesMotionRecord *record,
    const SnesMotionPhase *phase, unsigned first_y, uint16_t oam[256], uint8_t high_oam[32]) {
  (void)context; (void)record; (void)phase; (void)first_y; (void)high_oam;
  oam[0] = (uint16_t)((oam[0] & 0xff00) | ((oam[0] + g_sprite_dx) & 0xff));
}

static bool same_rows(const uint8_t *a, size_t pitch_a, const uint8_t *b, size_t pitch_b, int w, int h) {
  for (int y = 0; y < h; ++y)
    if (memcmp(a + (size_t)y * pitch_a, b + (size_t)y * pitch_b, (size_t)w * 4)) return false;
  return true;
}

int main(void) {
  static Snes snes;
  Ppu *live = ppu_init();
  if (!live) return 2;
  snes.ppu = live;
  g_snes = &snes;
  uint8_t *field = malloc((size_t)kPitch * kH), *reference = malloc((size_t)kPitch * kH);
  uint8_t *out = malloc((size_t)kPitch * kH * 16);
  if (!field || !reference || !out) return 2;

  /* E1: record a field. */
  SnesMotionSetEnabled(true, 16);
  check(SnesMotionLatest() == NULL, "no record before the first field");
  const Field plain = {0, 0, 0};
  SnesMotionBeginField(10);
  draw_field(live, field, &plain);
  SnesMotionRecord *record = SnesMotionEndField();
  check(record && record->refused == 0, "a complete field is recorded");
  if (!record) return 1;
  check(record->width == 256 && record->height == 224, "record geometry");
  check(record->frame == 10 && record->serial == 1, "record frame and serial");
  check(record->game && record->game_bytes == 16, "title block allocated");
  check(record->cgram[0] == record->cgram[98] && record->cgram[98] != record->cgram[99],
        "palette images shared until the line that changes it");
  check(record->vram[0] == record->vram[223], "unchanged VRAM is one image");
  check(record->regs[0].hScroll[0] == 5 && record->regs[223].hScroll[0] == 5 + 224 / 16,
        "per-line registers");
  check(SnesMotionPrevious() == NULL, "one record has no predecessor");

  /* E2 identity gate. */
  SnesMotionRenderStats stats;
  Ppu before = *live;
  memset(out, 0x55, (size_t)kPitch * kH);
  check(SnesMotionRender(record, 1, NULL, NULL, out, kPitch, &stats), "identity render");
  check(same_rows(out, kPitch, field, kPitch, kW, kH), "identity k=1 is byte-identical to the live field");
  check(stats.renders == 1, "identity draws once");
  check(!memcmp(&before, live, sizeof(before)), "rendering leaves the live PPU untouched");

  /* Integer transforms against live fields with the same registers. */
  SnesMotionTransform t = {move_line, move_oam};
  g_dx_numerator = 3; g_dx_denominator = 1; g_sprite_dx = 5;
  check(SnesMotionRender(record, 1, &t, NULL, out, kPitch, &stats), "moved render");
  const Field moved = {3, 0, 5};
  draw_field(live, reference, &moved);
  check(same_rows(out, kPitch, reference, kPitch, kW, kH), "BG1 +3 and sprite +5 match a live field");

  /* k = 2, BG1 moved by 1/2: column phase 0 samples floor(0 + .5) = 0,
   * phase 1 floor(.5 + .5) = 1. Rows: both vertical phases are equal. */
  for (unsigned k = 2; k <= 4; k += 2) {
    g_dx_numerator = 1; g_dx_denominator = 2; g_sprite_dx = 0;
    const size_t pitch = (size_t)kPitch * k;
    check(SnesMotionRender(record, k, &t, NULL, out, pitch, &stats), "k render");
    check(stats.phases == k * k && stats.renders == 2, "k render draws the two distinct phases once");
    bool ok = true;
    for (unsigned sx = 0; sx < k && ok; ++sx) {
      const Field f = {(int)floor((double)sx / k + 0.5 + 1e-9), 0, 0};
      draw_field(live, reference, &f);
      for (unsigned row = 0; row < (unsigned)kH * k && ok; ++row) {
        const uint32_t *o = (const uint32_t *)(out + row * pitch);
        const uint32_t *r = (const uint32_t *)(reference + (row / k) * kPitch);
        for (unsigned x = 0; x < kW; ++x)
          if (o[x * k + sx] != r[x]) { ok = false; break; }
      }
    }
    check(ok, k == 2 ? "k=2 phases equal live fields at their integer scrolls"
                     : "k=4 phases equal live fields at their integer scrolls");
  }

  /* History. */
  for (uint32_t frame = 11; frame <= 12; ++frame) {
    SnesMotionBeginField(frame);
    draw_field(live, field, &plain);
    SnesMotionEndField();
  }
  const SnesMotionRecord *latest = SnesMotionLatest(), *previous = SnesMotionPrevious();
  check(latest && latest->frame == 12 && latest->serial == 3, "latest is the newest field");
  check(previous && previous->frame == 11 && previous->serial == 2, "previous is the field before it");
  check(SnesMotionFind(1) && SnesMotionFind(1)->frame == 10, "three records are held");
  SnesMotionBeginField(13);
  draw_field(live, field, &plain);
  SnesMotionEndField();
  check(SnesMotionFind(1) == NULL && SnesMotionFind(2) != NULL, "a fourth field replaces the oldest");
  SnesMotionDropHistory();
  check(SnesMotionLatest() == NULL && SnesMotionPrevious() == NULL, "dropping history is a cut");
  SnesMotionBeginField(14);
  draw_field(live, field, &plain);
  SnesMotionEndField();
  check(SnesMotionLatest() && SnesMotionPrevious() == NULL, "the first field after a cut has no predecessor");

  /* An incomplete field is refused, and so is drawing it. */
  SnesMotionBeginField(15);
  setup_scene(live);
  PpuBeginDrawing(live, field, kPitch, 0);
  for (int line = 1; line <= 100; ++line) ppu_runLine(live, line);
  record = SnesMotionEndField();
  check(record && (record->refused & kSnesMotionRefuse_Incomplete), "a partial field is refused");
  check(!SnesMotionRender(record, 1, NULL, NULL, out, kPitch, &stats), "a refused record does not render");
  /* Pixels off (run-ahead's hidden frames): nothing is observed. */
  SnesMotionBeginField(16);
  bool was = PpuSetPixelsRequested(false);
  draw_field(live, field, &plain);
  PpuSetPixelsRequested(was);
  record = SnesMotionEndField();
  check(record && (record->refused & kSnesMotionRefuse_Incomplete), "a field drawn without pixels is not recorded");
  /* Disarmed: no observer, no record. */
  SnesMotionSetEnabled(false, 0);
  SnesMotionBeginField(17);
  draw_field(live, field, &plain);
  check(SnesMotionEndField() == NULL && SnesMotionLatest() == NULL, "disarmed records nothing");

  SnesMotionShutdown();
  free(field); free(reference); free(out);
  ppu_free(live);
  if (failures) { fprintf(stderr, "%d failure(s)\n", failures); return 1; }
  printf("ppu_motion_test: ok\n");
  return 0;
}
