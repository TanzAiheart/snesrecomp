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

## Stock PC regeneration without a reference executable

Use the project revision above with its existing 14 route profiles and a
local copy of the Japanese cartridge. From this engine checkout, set
MMR_PROJECT and MMR_ROM to absolute paths. No PC game installation is needed.

```sh
export MMR_PROJECT MMR_ROM
out=$(mktemp -d)
python3 tools/regen_project.py --project-root "$MMR_PROJECT" --rom "$MMR_ROM" \
  --stock-roots profiles/metal_max_returns_jpn.roots --out-dir "$out/gen" \
  --strict-idempotent --no-tests
MMR_STOCK_MANIFEST="$out/gen/program_manifest.json" \
  python3 -m unittest discover -s tests -p test_stock_roots.py
```

To regenerate the port's normal source tree, omit `--out-dir "$out/gen"`.
Omit `--stock-roots` and its path to restore baseline generation. The stock
option and the research-only executable import are mutually exclusive.

The profile begins with the headerless ROM SHA-256. Each subsequent row
records an entry PC and M/X flags, decimal instruction count, and lowest
and highest decoded instruction PCs in hex. It contains no instructions.
The initial candidate list came from the PC labels absent from the baseline
manifest. We kept 360 of 363 candidates. At M1X0 the independent Python
decoder counted 74, 62 and 32 instructions at $07BA0B, $07BA2B and $07DD16,
while the native analyzer counted 68, 56 and 31. Those entries are excluded.

Generation checks the ROM identity, mapping and Python decode, then requires
the native analysis to agree on instruction count and bounds and allow AOT.
Explicit bank configuration takes precedence. Agreement tests structural
consistency only. It cannot prove the CPU reaches each address in the
proposed mode during play.

| Measurement | Baseline | Stock profile |
| --- | ---: | ---: |
| Analysis roots | 954 | 1,314 |
| AOT eligible | 2,563 | 2,934 |
| Interpreter only | 594 | 599 |
| Banks emitted | 26 | 36 |

The 360 entries and their dependencies added 371 AOT and five interpreter
variants. All baseline dispositions remained unchanged. The 14.5% increase
measures eligible variants, not runtime speed or the fraction of the game
running natively. Validate input replays before shipping.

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

## Profiling a desktop replay

Configure the desktop port with `-DSNESRECOMP_PROFILE_PC=ON` and rebuild.
This developer option instruments the interpreter bridge and its related
timers. Leave it off for performance measurements. Set MMR_PC to the
instrumented binary and MMR_MANIFEST to its generated program_manifest.json.
Use a fresh save directory and SDL software output for a headless replay.

```sh
SNESRECOMP_INTERP_PROFILE_START=3600 SNESRECOMP_INTERP_PROFILE_END=12600 \
  "$MMR_PC" --no-launcher --rom "$MMR_ROM" --exit-at-frame 12600 \
  --input-script "$MMR_PROJECT/recomp/routes/route3-input.txt" \
  --capture-size 256x224 --capture-wav "$out/audio.wav" \
  --save-state-at-exit "$out/final.state" 2>"$out/visits.log"
python3 tools/profile_entries.py "$out/visits.log" "$MMR_MANIFEST"
```

Use one log per invocation. Leave SNESRECOMP_INTERP_MS_PROF unset for
visit counts. Setting it to 1 selects the older host timing report.
The tool ranks exact M/X modes within the 60 busiest PCs. An address
without a manifest entry can be inside a compiled function. A visit is
recorded before dispatch and may transfer to native code. Visits are
neither retired instructions nor a measure of elapsed time.

For research, add `--reference-build "$MMR_EXE" --lorom` to the Python
command. Use the same cartridge revision. This diagnostic only looks
for generated names and does not authenticate the executable or run it.
Mirror matches retain the same widths but differ in execution bank.
Missing labels cannot rule out inlining, renamed routines or stripped code.

### Stock replay observations

From frame 3600 through 12600 the stock build recorded 93,816,711 visits.
The RNG range $808A8A–$808A9F accounted for 42,926,092 and the frame-wait
sites $8081B3, $8081B7 and $8081B9 for 10,842,322. The portable executable
had no exact generated labels among these top 60 PCs. Its two matching
mirrors, $008A8A and $0081D4 in M1X0, already have AOT-eligible counterparts.
The profiled and normal runs had byte-identical WAV, SRAM and final state.

Two experiments failed the same 12,600-frame replay and are excluded.
Enabling instruction blocks, region pacing and AOT resume together raised
modeled native share from 32.7935% to 83.6627% but caused 67,765 dispatch
misses. Adding just $8081B3 and $808D93 as M1X0 roots gave 32.8190% with
zero misses. Both changed the audio and final state. Compare against a
trusted hardware or emulator trace before drawing conclusions about which
timing is correct.
