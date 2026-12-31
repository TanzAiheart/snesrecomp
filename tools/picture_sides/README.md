# Sides for a 256-wide picture

`WsPictureExtendLayer` ([WIDESCREEN_PATTERNS.md](../../docs/WIDESCREEN_PATTERNS.md), P2e) makes
side art while the game runs. This is its offline version, with two additions that
came from Breath of Fire II's 62 battle backdrops:

- **Flipped tiles.** Where the edge of the picture cuts an object in half (a bed, a cage),
  nothing in the picture continues it, but its mirror image completes it. A flipped tile costs `--fold`.
- **Barred tiles.** A boss or a crowd painted into the picture is not copied (`--bar`).

```sh
python3 make_sides.py picture.png --preview wide.png
```

Look at every preview, in a sheet with the 4:3 edges marked. For a few pictures change `--fold`
(.2 to .3 finishes objects, 1 to 1.8 keeps slopes, -9 is a plain mirror), and leave a picture
whose own drawing is cut off at the edge at 4:3. Then make a table for the title: per picture the
cells, which hold no art, only cell numbers. Draw them with a `WsShadowSetWorldProvider` that
answers a side cell with the tilemap entry of its source cell, with the flip bit toggled for
`0x8000`, so palettes, fades and shakes reach the sides too.
