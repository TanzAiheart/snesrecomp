#!/usr/bin/env python3
"""Random controller script for --input-script (one "<frame> <buttons>" per
change, "-" releases). Seeded, so a failing seed reproduces exactly.

    python3 snesrecomp/tools/playtest/random_input.py <seed> <frames> > in.txt
"""
import random
import sys

BUTTONS = ['UP', 'DOWN', 'LEFT', 'RIGHT', 'A', 'B', 'X', 'Y',
           'L', 'R', 'START', 'SELECT']
WEIGHTS = [14, 14, 14, 14, 12, 8, 5, 3, 2, 2, 2, 1]
DPAD = ('UP', 'DOWN', 'LEFT', 'RIGHT')


def main():
    seed, frames = int(sys.argv[1]), int(sys.argv[2])
    rng = random.Random(seed)
    f = 0
    while f < frames:
        key = rng.choices(BUTTONS, WEIGHTS)[0]
        if rng.random() < 0.25 and key in DPAD:
            key += '+' + rng.choice(['A', 'B'])
        hold = rng.randint(4, 60) if key in DPAD else rng.randint(3, 8)
        print(f, key)
        print(f + hold, '-')
        f += hold + rng.randint(2, 20)


if __name__ == '__main__':
    main()
