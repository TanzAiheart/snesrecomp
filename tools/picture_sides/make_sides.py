#!/usr/bin/env python3
"""Side art for a picture 256 pixels wide, made from its own tiles.

    make_sides.py picture.png --preview wide.png [--fold .45] [--bar x0,y0,x1,y1]...

picture.png: the backdrop alone, 256 wide, a multiple of 8 high (at most 256).
--fold is the price of a flipped tile: lower finishes cut objects more readily,
higher keeps slopes going. --bar keeps a figure painted into the picture from
being copied (in tiles, inclusive). Without --cells the cell numbers go to stdout:
per picture row, --side cells for the left and as many for the right, each
row * 32 + column of the picture, | 0x8000 = flipped. Needs Pillow and a C compiler.
"""
import argparse, os, subprocess, sys, tempfile
from PIL import Image, ImageOps


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('picture')
    p.add_argument('--side', type=int, default=16, help='tiles per side, at most 16')
    p.add_argument('--fold', type=float, default=.45)
    p.add_argument('--bar', action='append', default=[])
    p.add_argument('--preview')
    p.add_argument('--cells')
    a = p.parse_args()
    im = Image.open(a.picture).convert('RGB')
    if im.width != 256 or im.height % 8 or im.height > 256:
        sys.exit('the picture must be 256 wide and a multiple of 8 high, at most 256')
    rows, here = im.height // 8, os.path.dirname(os.path.abspath(__file__))
    with tempfile.TemporaryDirectory() as t:
        exe = os.path.join(t, 'solve')
        subprocess.run([os.environ.get('CC', 'cc'), '-O2', '-o', exe, os.path.join(here, 'solve.c'), '-lm'], check=True)
        r = subprocess.run([exe, str(rows), str(a.side), str(a.fold)] + [v for b in a.bar for v in b.split(',')],
                           input=im.tobytes(), stdout=subprocess.PIPE, check=True).stdout.decode()
    if a.cells:
        open(a.cells, 'w').write(r)
    elif not a.preview:
        print(r, end='')
    if a.preview:
        wide = Image.new('RGB', (256 + 16 * a.side, im.height))
        wide.paste(im, (8 * a.side, 0))
        for y, line in enumerate(r.splitlines()):
            for i, c in enumerate(map(int, line.split())):
                n = c & 0x7FFF
                tile = im.crop((n % 32 * 8, n // 32 * 8, n % 32 * 8 + 8, n // 32 * 8 + 8))
                x = i * 8 if i < a.side else 256 + i * 8
                wide.paste(ImageOps.mirror(tile) if c & 0x8000 else tile, (x, y * 8))
        wide.save(a.preview)


if __name__ == '__main__':
    main()
