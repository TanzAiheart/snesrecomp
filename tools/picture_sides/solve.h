#ifndef PICTURE_SIDES_H
#define PICTURE_SIDES_H
#include <stdbool.h>
#include <stdint.h>

/* Side art for a picture (a battle backdrop, a title) that is exactly 32 tiles wide: the sides
 * are built from the picture's own tiles.
 *
 * The method is rages4calm's (snesrecomp, snes/ws_picture_extend.c, same
 * PolyForm Noncommercial licence): every side tile copies the picture tile a
 * constant step nearer the middle, and the steps are chosen per region so
 * that the joins show least. A slanted wall keeps its slope.
 *
 * Added here: the picture's mirror image (flipped tiles) is a source too, at
 * a price. Where the picture's edge cuts an object in half nothing in the
 * picture continues it, but its flipped tiles complete it. And tiles can be
 * barred as a source, so a figure painted into the picture isn't copied. */
enum { kBsCols = 32, kBsMaxRows = 32, kBsMaxSide = 16 };
#define BS_FLIP 0x8000u   /* in a result: use the cell flipped left-right */

/* rgb: the drawn picture, 256 x rows*8, 3 bytes per pixel. barred: one byte
 * per cell (row * 32 + column), non-zero = never copy; NULL = none.
 * left / right: rows * side cells (row * 32 + column, | BS_FLIP). */
bool picture_sides_solve(const uint8_t *rgb, int rows, int side,
                             const uint8_t *barred, uint16_t *left, uint16_t *right);
#endif
