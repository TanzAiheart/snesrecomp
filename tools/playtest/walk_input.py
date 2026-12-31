#!/usr/bin/env python3
"""Seeded controller script that walks to trigger random encounters and
plays the battles it finds: long d-pad holds that reverse direction (so the
party paces instead of wandering off), with A/B taps throughout. In battle
the taps pick and confirm commands and the d-pad moves the command cursor,
so fights reach attacks, magic, items and running away.

    python3 snesrecomp/tools/playtest/walk_input.py <seed> <frames> [heading] > in.txt

Walking drifts toward a heading (default DOWN: most town exits are south)
that changes every ~1,500 frames, so the party leaves towns for areas with
encounters instead of pacing in place.
"""
import random
import sys

DPAD = ('UP', 'DOWN', 'LEFT', 'RIGHT')
BACK = {'UP': 'DOWN', 'DOWN': 'UP', 'LEFT': 'RIGHT', 'RIGHT': 'LEFT'}


def main():
    seed, frames = int(sys.argv[1]), int(sys.argv[2])
    heading = sys.argv[3].upper() if len(sys.argv) > 3 else 'DOWN'
    rng = random.Random(seed)
    turn_at = rng.randint(1000, 2000)
    events = []  # (frame, buttons)
    f = 0
    d = rng.choice(DPAD)
    while f < frames:
        r = rng.random()
        if f >= turn_at:
            heading = rng.choice(DPAD)
            turn_at = f + rng.randint(1000, 2000)
        if r < 0.55:  # walk: mostly the heading, sometimes back or aside
            q = rng.random()
            d = heading if q < 0.5 else BACK[d] if q < 0.75 else rng.choice(DPAD)
            hold = rng.randint(20, 90)
            events.append((f, d))
            # tap A (and sometimes B) while walking: confirms in battle
            t = f + rng.randint(4, 12)
            while t + 3 < f + hold:
                if f >= 300:  # first walk off a prompt at the save point
                    events.append((t, d + '+' + ('A' if rng.random() < 0.6 else 'B')))
                    events.append((t + 3, d))
                t += rng.randint(6, 16)
            events.append((f + hold, '-'))
            f += hold + rng.randint(1, 6)
        elif r < 0.9 and f >= 300:  # a burst of A taps (battle commands, dialog)
            for _ in range(rng.randint(3, 12)):
                events.append((f, 'A'))
                events.append((f + 3, '-'))
                f += rng.randint(6, 14)
        elif f >= 300:  # cursor moves and cancels (no X: it opens the menu)
            k = rng.choice(DPAD + ('B', 'B'))
            events.append((f, k))
            events.append((f + rng.randint(3, 8), '-'))
            f += rng.randint(8, 20)
    for fr, b in events:
        if fr < frames:
            print(fr, b)


if __name__ == '__main__':
    main()
