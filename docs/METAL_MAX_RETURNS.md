# Metal Max Returns (Japan) comparison

The [reference port](https://github.com/TanzAiheart/Metal-Max-Returns-/tree/372abb600303db3472e7dd258105a21cd4b851b3)
pins engine aff6661. Its recipe combines bank configuration, symbol declarations
and 14 recorded routes. Use a disposable checkout of that revision because
regeneration synchronizes the symbol blocks in the port. Set MMR_PROJECT to
that checkout and MMR_ROM to the extracted Japanese SFC file (4 MiB, CRC32
4396a35b). Run from the engine root with the native analyzer built.

```sh
export MMR_PROJECT MMR_ROM
python3 tools/rtl_table.py "$MMR_ROM" --site 8081de --db 80 --count 5 \
  --check "$MMR_PROJECT/recomp/bank00.cfg"
out=$(mktemp -d)
python3 tools/regen_project.py --project-root "$MMR_PROJECT" --rom "$MMR_ROM" \
  --out-dir "$out/gen" --no-tests
MMR_MANIFEST="$out/gen/program_manifest.json" \
  python3 -m unittest discover -s tests -p test_rtl_table.py
```

## Dispatch evidence

At $80:81D4 the game loads X from direct page $67. With M=1 and X=0
(8-bit accumulator, 16-bit indices), it pushes the bank from $F6C2,X
and the word from $F6C0,X. RTL at $80:81DE increments that word.
The reference supplies the data bank and five indices 0, 4, 8, 12, 16.
The ROM independently yields $808D93, $8081E0 three times, and $808A8A,
in that order. The bank 00 configuration uses the LoROM mirror.

Omit --check to print a candidate ptrtail directive for this instruction
pattern. Confirm the register widths, data bank, stride and slot count
before using it. The tool cannot prove those runtime conditions or infer
which slots execute. It leaves code generation and dispatch policy unchanged.

## Baseline

Engine 1c2023a reproduced the reference session 12 counts of 954 roots
and 2,563 AOT variants. The manifest also contained 594 LLE-only variants.
The local test checks that the M1X0 trampoline and frame-wait continuation
at $80:81B7 remain eligible for AOT. This checks generation only.
Gameplay, timing and audio require separate runtime comparisons.
