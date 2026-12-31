/* A stretch band by 3/2, drawn with PpuSetWidescreenStretchHalf off and on,
 * gives the even and the odd columns of a picture twice as dense, in which
 * every source column is exactly three dots wide. In modes 1 and 2. */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "snes/ppu.h"
#include "snes/snes.h"

Snes *g_snes;
int snes_frame_counter;
unsigned char g_snesrecomp_last_hdmaen;
uint16_t WsShadowTile(int layer, int screen_x, uint32_t wrapped_y, uint16_t hscroll,
                      uint16_t map_word_offset, uint16_t real_tile) {
  (void)layer; (void)screen_x; (void)wrapped_y; (void)hscroll; (void)map_word_offset;
  return real_tile;
}
bool WsShadowLayerActive(int layer) { (void)layer; return false; }
uint32_t WsShadowWorldX(int layer) { (void)layer; return 0; }
uint32_t WsShadowPresentWorldY(int layer, int screen_x) { (void)layer; (void)screen_x; return 0; }
uint32_t WsShadowScrollY(int layer) { (void)layer; return 0; }
void WsShadowOnVramWrite(uint16_t word_adr, uint16_t value) { (void)word_adr; (void)value; }

enum { kSide = 64, kWide = 256 + 2 * kSide };

static void Draw(Ppu *ppu, int mode, bool stretched, bool half, uint32_t *out) {
  memset(out, 0, kWide * 4);
  ppu_reset(ppu);
  PpuBeginDrawing(ppu, (uint8_t *)out, kWide * 4, kPpuRenderFlags_NewRenderer);
  ppu->inidisp = 0x0f;
  ppu->bgmode = (uint8_t)mode;
  ppu->screenEnabled[0] = 1;
  ppu->bgXsc[2] = 0x7c;         /* mode 2's offsets: none */
  ppu->bgTileAdr = 0x0001;
  for (int i = 1; i < 256; i++) ppu->cgram[i] = (uint16_t)(0x0139 * i + 1);
  /* Column x has colour x % 8 + 1 of palette x / 8 % 8. */
  for (int row = 0; row < 8; row++) {
    unsigned planes[4] = {0};
    for (int x = 0; x < 8; x++)
      for (int p = 0; p < 4; p++) planes[p] |= (unsigned)((x + 1) >> p & 1) << (7 - x);
    ppu->vram[0x1010 + row] = (uint16_t)(planes[0] | planes[1] << 8);
    ppu->vram[0x1018 + row] = (uint16_t)(planes[2] | planes[3] << 8);
  }
  for (int cell = 0; cell < 32 * 32; cell++)
    ppu->vram[cell] = (uint16_t)(1 | (cell & 7) << 10);
  PpuSetExtraSpaceCentered(ppu, kSide);
  if (stretched) {
    PpuSetExtraSideSpace(ppu, kSide, kSide, 0);
    PpuSetWidescreenLayerStretchBand(ppu, 0, 0, 240);
    PpuSetWidescreenStretchHalf(ppu, half);
  }
  ppu_runLine(ppu, 0);
  ppu_runLine(ppu, 1);
}

int main(void) {
  static uint32_t plain[kWide], dots[2][kWide];
  Ppu *ppu = ppu_init();
  int bad = 0;
  for (int mode = 1; mode <= 2; mode++) {
    Draw(ppu, mode, false, false, plain);
    Draw(ppu, mode, true, false, dots[0]);
    Draw(ppu, mode, true, true, dots[1]);
    for (int dot = 0; dot < 2 * kWide; dot++)
      if (dots[dot & 1][dot / 2] != plain[kSide + dot / 3] || !plain[kSide + dot / 3]) {
        if (!bad++) fprintf(stderr, "FAIL: mode %d, dot %d\n", mode, dot);
      }
  }
  ppu_free(ppu);
  if (!bad) puts("ppu_stretch_dense_test: ok");
  return bad != 0;
}
