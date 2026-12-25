"""Replacement art for Mode 7 maps: the file reader and its lookups (mode7_art.c)."""
import pathlib
import shutil
import struct
import subprocess

import pytest

REPO = pathlib.Path(__file__).resolve().parents[1]
DESKTOP = REPO / "runner" / "src" / "desktop"

DRIVER = r"""
#include "mode7_art.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint16_t vram[32768], palette[256];
static const uint32_t *cells; static bool changed;
static void fresh(const char *path) {  /* a new reader agrees with the running one */
  SnesMode7Art *b = SnesMode7ArtLoad(path); const uint32_t *c; bool n; assert(b);
  assert(SnesMode7ArtCells(b, vram, palette, &c, &n) && n);
  assert(!memcmp(c, cells, 128 * 128 * 4)); SnesMode7ArtFree(b);
}
int main(int argc, char **argv) {
  if (argc > 2 && argv[2][0]) { SnesMode7Art *a = SnesMode7ArtLoad(argv[1]); SnesMode7ArtFree(a); return a ? 1 : 0; }
  SnesMode7Art *a = SnesMode7ArtLoad(argv[1]); assert(a);
  unsigned count; const uint8_t *t = SnesMode7ArtTiles(a, &count);
  assert(count == 4 && t[0] == 1 && t[256] == 2 && t[3 * 256] == 4);
  for (int i = 0; i < 16384; i++) vram[i] = (uint16_t)((i * 7 & 255) << 8);  /* characters */
#define MAP(x, y) (*(uint8_t *)&vram[(y) * 128 + (x)])
  palette[1] = 31;
  assert(SnesMode7ArtCells(a, vram, palette, &cells, &changed) && changed);
  assert(cells[0] == 1 && cells[16383] == 1);           /* all tile 0 */
  assert(SnesMode7ArtCells(a, vram, palette, &cells, &changed) && !changed);
  MAP(0, 0) = 5;                                         /* its neighbours are unknown places */
  assert(SnesMode7ArtCells(a, vram, palette, &cells, &changed) && changed);
  assert(cells[0] == 2 && cells[1] == 4 && cells[127] == 4 && cells[127 * 128 + 127] == 4 && cells[2] == 1);
  fresh(argv[1]);
  palette[1] = 31 << 5;                                  /* the other palette */
  assert(SnesMode7ArtCells(a, vram, palette, &cells, &changed) && changed && cells[2] == 3);
  fresh(argv[1]);
  palette[1] = (31 << 5) - (2 << 5);                     /* close to it */
  assert(SnesMode7ArtCells(a, vram, palette, &cells, &changed) && !changed);
  palette[2] = 0x7fff;                                   /* a colour that doesn't count */
  assert(SnesMode7ArtCells(a, vram, palette, &cells, &changed) && !changed);
  palette[1] = 31 << 10;                                 /* no palette of the file */
  assert(!SnesMode7ArtCells(a, vram, palette, &cells, &changed));
  palette[1] = 31;
  assert(SnesMode7ArtCells(a, vram, palette, &cells, &changed) && changed);
  vram[3] ^= 0x100;                                      /* other characters */
  assert(!SnesMode7ArtCells(a, vram, palette, &cells, &changed));
  vram[3] ^= 0x100;
  assert(SnesMode7ArtCells(a, vram, palette, &cells, &changed) && changed);
  fresh(argv[1]);
  /* Figures: .1 / 23, at two places, one with a wrong dot, one at the edge. */
  enum { W = 12, H = 6 }; uint16_t p[W * H * 2] = {0};
#define PUT(x, y, c) (p[((y) * W + (x)) * 2] = 1, p[((y) * W + (x)) * 2 + 1] = (c))
#define GET(x, y) p[((y) * W + (x)) * 2 + 1]
  PUT(2, 1, 1); PUT(1, 2, 2); PUT(2, 2, 3);
  PUT(6, 1, 1); PUT(5, 2, 2); PUT(6, 2, 4);
  PUT(0, 4, 1); PUT(11, 5, 1);
  SnesMode7ArtFigures(a, p, p + 1, 2, W, H);
  assert(GET(2, 1) == 101 && GET(1, 2) == 102 && GET(2, 2) == 103 && GET(1, 1) == 0);
  assert(GET(6, 1) == 1 && GET(5, 2) == 2 && GET(6, 2) == 4 && GET(0, 4) == 1 && GET(11, 5) == 1);
  const char *shader = SnesMode7ArtShader(a);
  if (argc > 3) assert(shader && !strcmp(shader, argv[3])); else assert(!shader);
  assert(!SnesMode7ArtShader(NULL));
  SnesMode7ArtFree(a); SnesMode7ArtFree(NULL);
  return 0;
}
"""


def _fnv(data):
    h = 14695981039346656037
    for b in data:
        h = (h ^ b) * 1099511628211 & (1 << 64) - 1
    return h


def _file():
    characters = bytes(i * 7 & 255 for i in range(16384))
    used = bytes([0, 1] + [0] * 254)
    colors = struct.pack("<256H", 0, 31, *[0] * 254) + struct.pack("<256H", 0, 31 << 5, *[0] * 254)
    patterns = bytes(12) + bytes([0, 0, 0, 0, 5, 0, 0, 0, 0, 0, 0, 0])
    tiles = struct.pack("<4I", 1, 2, 3, 2)
    fallback = struct.pack("<256I", *[4] * 256) + struct.pack("<256I", *[4] * 256)
    art = b"".join(bytes([n]) * 256 for n in (1, 2, 3, 4))
    figure = struct.pack("<2H4H4H", 2, 2, 0x8000, 1, 2, 3, 0x8000, 101, 102, 103)
    return (b"SNESM7A1" + struct.pack("<4I", 1, 4, 1, 0)
            + struct.pack("<QII", _fnv(characters), 2, 2) + used + colors + patterns + tiles + fallback
            + art + figure)


def test_mode7_art(tmp_path):
    cc = shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
    if not cc:
        pytest.skip("no C compiler")
    (tmp_path / "driver.c").write_text(DRIVER)
    exe = tmp_path / "driver"
    command = [cc, "-std=c11", "-g", "-Wall", "-Wextra", "-Werror", f"-I{DESKTOP}",
               str(tmp_path / "driver.c"), str(DESKTOP / "mode7_art.c"), "-o", str(exe)]
    if subprocess.run(command + ["-fsanitize=address,undefined"], capture_output=True).returncode:
        subprocess.run(command, check=True)
    whole = _file()
    art = tmp_path / "test.art"
    art.write_bytes(whole)
    subprocess.run([str(exe), str(art)], check=True)
    looks = b"setting\tk\tN\n" + b"void main(){}\0" + b"M7X1" + struct.pack("<II", 12, 14)
    art.write_bytes(whole + looks)
    subprocess.run([str(exe), str(art), "", "void main(){}"], check=True)
    bad = {"empty": b"", "magic": b"X" + whole[1:], "tile": whole.replace(struct.pack("<4I", 1, 2, 3, 2),
                                                                         struct.pack("<4I", 1, 2, 3, 5))}
    bad["shader end"] = whole + looks.replace(b"\0M7X1", b"xM7X1")
    bad["shader length"] = whole + looks[:-8] + struct.pack("<II", 12, 1 << 31)
    bad["menu length"] = whole + looks[:-8] + struct.pack("<II", 0xffffffff, 14)
    for cut in (4, 20, 30, 300, 1500, 3500, len(whole) - 300, len(whole) - 1):
        bad[f"cut{cut}"] = whole[:cut]
    for name, data in bad.items():
        art.write_bytes(data)
        subprocess.run([str(exe), str(art), name], check=True)
    subprocess.run([str(exe), str(tmp_path / "missing"), "missing"], check=True)
