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

## Reusing entry points from a PC build

The supplied portable v0.4.1 executable (SHA-256
6abb9074bc86e2eed2883b453e3fa1e6c21df63d8aa4a82979f6ed1daeef6a92)
contains the cartridge digest, SNESRecomp tier-2 capture settings, AOT
and interpreter diagnostics, and 2,311 distinct generated bank labels.
These are consistent with a hybrid build. Runtime captures can feed
additional entry points back into static generation, as in the reference
port. The strings alone cannot establish which routes its authors used.

The PC build also includes shader code for depth of field and bloom and
diagnostics for BG1/BG2/BG3 and UI detection. Those are presentation
features. Importing entry points does not import the PC renderer.

Set MMR_EXE to the extracted executable from a trusted build. With the
same environment and temporary directory as above, run:

```sh
python3 tools/regen_project.py --project-root "$MMR_PROJECT" --rom "$MMR_ROM" \
  --reference-build "$MMR_EXE" --out-dir "$out/expanded" --no-tests
gcc -fsyntax-only -Irunner/src -I"$out/expanded" "$out/expanded"/*.c
```

The optional reader checks for the matching bare ROM digest and reads
NUL-delimited bank_BB_AAAA_MmXx names as addresses and CPU width flags.
It never executes the file. The digest is a compatibility check, not proof
of provenance. Stripped builds may lack these names. Configured entries
take precedence, and the analyzer still determines eligibility from the
ROM. Only use this for a single main image with no overlays.

| Manifest measurement | Default | With PC labels |
| --- | ---: | ---: |
| Analysis roots | 954 | 2,497 |
| AOT eligible | 2,563 | 2,937 |
| Interpreter only | 594 | 599 |
| Banks emitted | 26 | 36 |

Of the 2,311 labels, 363 were absent from the baseline manifest. After
following dependencies the analyzer added 379 variants. Every existing
variant kept its disposition. All 100 emitted C files passed GCC syntax
checking. These figures measure static coverage. Compare identical input
replays, frame hashes and execution shares before enabling this in a
release. More entry points can increase code size and build time.
