# SPC7110 and RTC-4513

`spc7110.c` models the chip and its cartridge bus, `rtc4513.c` the clock that
type `$F9` boards add. Behaviour follows ares (ISC; see
`THIRD_PARTY_ATTRIBUTION.md`).

## Board

The linear image is a 1 MiB program ROM followed by the data ROM. It is loaded
at its real size: joining the chips and padding to a power of two would change
how the data ROM mirrors. `spc7110_header.h` recognizes the board from map mode
`$2A`/`$3A` with cartridge type `$F5`/`$F9`. The same rule exists in
`recompiler/snes65816.py` and `recompiler-rs/src/rom.rs`.

| CPU address | Contents |
|---|---|
| `$C0-$CF`, `$00-$0F`/`$80-$8F:$8000+` | program ROM, fixed |
| `$D0-$DF`, `$E0-$EF`, `$F0-$FF`, and `$10-$3F`/`$90-$BF:$8000+` | 1 MiB data-ROM pages selected by `$4831-$4833`; `$4834` sets the size |
| `$00-$3F`/`$80-$BF:$4800-$4834` | registers |
| `$00-$3F`/`$80-$BF:$4840-$4842` | RTC |
| `$50`, `$58` | `$4800` (decompressed data) and `$4808` |
| `$00-$3F`/`$80-$BF:$6000-$7FFF` | battery RAM, only while `$4830` bit 7 is set |

A data-ROM address of 4 MiB or more reads 0 unless `$4834` selects 8 MiB.

## Static analysis

Only the program ROM has a fixed address, so only it is compiled. The data-ROM
windows are not ROM addresses to the analyzer: code there runs in the
interpreter, which reads through the live bank registers. A routine that calls
into a window has an unproven callee and stays interpreted too, unless its exit
state is declared in the bank config.

## Timing

Decompression start-up takes 20 master clocks, a multiply 30 and a divide 40, as
in ares. The status bits follow that time. Reading a *result* early completes
the operation instead of returning stale data: compiled code charges its clocks
per block, so a correct program can appear to read too soon.

## Clock

- A board without a clock file starts at the host's local time.
- The calendar is saved as `save.rtc` beside `save.srm`: eight bytes of
  registers and the host time. Loading it moves the calendar on by the time
  that passed, unless the program left the clock stopped or held.
- While a game runs, the clock follows emulated time. Turbo makes it run fast,
  and loading a state or rewinding restores the clock of that moment.
- `SNESRECOMP_RTC_EPOCH=<seconds since 1970>` replaces the host time, for
  repeatable runs.

The periodic flag uses the 1/64 s, 1 s, 1 min and 1 h periods. ares counts
1440 seconds for the last one, and evaluates its sub-second events only at the
start of each second, and it advances a stopped clock on load. All three are
treated as slips here.

## Verified

- `tests/spc7110/spc7110_test.c` and `tests/test_spc7110.py`, on synthetic images.
- A differential run against ares' own sources: registers, ROM and RAM windows,
  about 2.4 million decompressed bytes in every mode, and one million calendar
  steps including invalid BCD digits.

- *Tengai Makyou Zero* (Japan): its built-in "SPC7110 CHECK PROGRAM V2.2"
  passes both modes (chip, then battery RAM and clock across a power cycle), and
  the attract mode runs. The game asks for this check whenever the battery RAM
  is blank.

No SPC7110 game has been played through. The 7 MiB translated image of
*Tengai Makyou Zero*, which adds an expansion ROM at `$40-$4F`, is not mapped.
