#pragma once
/*
 * mode7_art.h -- replacement art for Mode 7 maps (docs/GPU_HD_MODE7.md).
 *
 * An art file says, for a map tile and its eight neighbours, how each of the
 * tile's 64 dots differs from the game's own colour. It knows nothing about
 * places, so a map may stream in, turn or change with the story. Differences
 * and not colours, so a fading palette fades the art. An animated palette has
 * one set of differences for each step.
 */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SnesMode7Art SnesMode7Art;

/* NULL (and a line in the log) when the file is missing or damaged. */
SnesMode7Art *SnesMode7ArtLoad(const char *path);
/* The pack's fragment shader (SnesHdGpuCreateWith), or NULL. Lives as long as the art. */
const char *SnesMode7ArtShader(const SnesMode7Art *art);
void SnesMode7ArtFree(SnesMode7Art *art);

/* All tiles, 8 rows of 8 dots of 4 bytes each: red, green and blue difference
 * + 128, and 255 where the soft variants take half the difference, 128 where
 * the softer two take a quarter, or 64 where only the softest one takes half. */
const uint8_t *SnesMode7ArtTiles(const SnesMode7Art *art, unsigned *count);

/* For each of the 128x128 cells of the map in `vram`, its tile + 1, or 0 where
 * the art has none. False when this map or these colours are not in the file.
 * *changed is false when `cells` are the ones of the last call. */
bool SnesMode7ArtCells(SnesMode7Art *art, const uint16_t vram[32768], const uint16_t palette[256],
                       const uint32_t **cells, bool *changed);

/* Sprites that make up one of the file's figures get its colours: `color` is
 * BGR555, `object` nonzero in the low byte where a sprite shows. Rows are
 * `stride` elements apart. */
void SnesMode7ArtFigures(const SnesMode7Art *art, const uint16_t *object, uint16_t *color,
                         unsigned step, unsigned width, unsigned height);

#ifdef __cplusplus
}
#endif
