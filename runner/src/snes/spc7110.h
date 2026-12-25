/* Epson SPC7110: data-ROM decompression, data port, arithmetic unit and
 * memory control, with the optional RTC-4513.
 *
 * CPU view:
 *   $00-$3F/$80-$BF:$4800-$4834  registers
 *   $00-$3F/$80-$BF:$4840-$4842  RTC (type $F9 boards)
 *   $00-$3F/$80-$BF:$6000-$7FFF  battery RAM, gated by $4830 bit 7
 *   $00-$3F/$80-$BF:$8000-$FFFF  upper halves of the four 1 MiB windows
 *   $40-$4F                      1 MiB expansion ROM, on 7 MiB boards only
 *   $50 / $58                    aliases of $4800 / $4808
 *   $C0-$CF                      program ROM, fixed
 *   $D0-$DF, $E0-$EF, $F0-$FF    data ROM pages chosen by $4831-$4833
 */
#ifndef SNES_SPC7110_H
#define SNES_SPC7110_H

#include <stdbool.h>
#include <stdint.h>
#include "rtc4513.h"
#include "saveload.h"

typedef struct Spc7110 Spc7110;

/* `rom` is the linear image and must outlive the chip; it is read live, so
 * runtime ROM edits are visible. */
Spc7110 *spc7110_create(const uint8_t *rom, uint32_t rom_size, uint8_t *ram,
                        uint32_t ram_size, bool has_rtc);
void spc7110_destroy(Spc7110 *s);
void spc7110_reset(Spc7110 *s);
void spc7110_sync(Spc7110 *s, uint64_t master_clock);
void spc7110_saveload(Spc7110 *s, struct SaveLoadInfo *sli);

/* Registers, $4800-$4842. `open_bus` answers addresses nothing decodes. */
uint8_t spc7110_read(Spc7110 *s, uint16_t adr, uint8_t open_bus);
void spc7110_write(Spc7110 *s, uint16_t adr, uint8_t val);

/* Linear image offset behind a CPU address under the current bank registers,
 * or UINT32_MAX when it is not backed by ROM. */
uint32_t spc7110_rom_offset(const Spc7110 *s, uint8_t bank, uint16_t adr);

/* The whole cartridge A-bus: registers, RAM and ROM. */
uint8_t spc7110_cpu_read(Spc7110 *s, uint8_t bank, uint16_t adr, uint8_t open_bus);
void spc7110_cpu_write(Spc7110 *s, uint8_t bank, uint16_t adr, uint8_t val);

/* NULL when the board has no RTC. */
Rtc4513 *spc7110_rtc(Spc7110 *s);

#endif
