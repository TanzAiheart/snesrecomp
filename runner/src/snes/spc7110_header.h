#ifndef SNES_SPC7110_HEADER_H
#define SNES_SPC7110_HEADER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The program ROM is always the first 1 MiB of the linear image; the data ROM
 * is everything after it. */
#define SPC7110_PROGRAM_ROM_SIZE 0x100000u

/* A 7 MiB image is the full 1 + 5 MiB board plus a third ROM chip, which the
 * CPU sees directly at $40-$4F. No retail game fills it; the English Tengai
 * Makyou Zero does. */
#define SPC7110_EXPANSION_OFFSET 0x600000u
#define SPC7110_EXPANSION_SIZE   0x100000u

/* Input is the headerless image in linear cartridge order. SPC7110 boards use
 * map mode $2A/$3A with cartridge type $F5 (chip + battery) or $F9 (the same
 * plus the RTC-4513). ST018 shares $F5 but is a LoROM board, so the map mode
 * decides. The header sits at $C0:FFC0, as on HiROM.
 *
 * Mirrored by detect_rom_mapping() in recompiler/snes65816.py and
 * recompiler-rs/src/rom.rs. Change all three together. */
static inline bool spc7110_header(const uint8_t *image, size_t size) {
  if (!image || size <= SPC7110_PROGRAM_ROM_SIZE || size > 0x800000) return false;
  const uint8_t *h = image + 0xffc0;
  unsigned reset = h[0x3c] | ((unsigned)h[0x3d] << 8);
  return (h[0x15] == 0x2a || h[0x15] == 0x3a) &&
         (h[0x16] == 0xf5 || h[0x16] == 0xf9) &&
         reset >= 0x8000 && reset != 0xffff;
}

static inline bool spc7110_header_has_rtc(const uint8_t *image) {
  return image[0xffc0 + 0x16] == 0xf9;
}

#endif
