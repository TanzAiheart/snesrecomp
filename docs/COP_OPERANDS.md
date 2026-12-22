# COP commands with inline parameters: `cop_operands`

Some programs use `COP #n` as a script command: the native COP vector's handler
reads parameters from the bytes that follow the instruction, moves the pushed
return address past them (or to another address) and returns with `RTI`.
Quintet's Tenchi Souzou / Terranigma drives every object this way.

Decoding straight on from such a COP reads the parameters as instructions. The
result is usually a `BRK` a few bytes later, which marks the whole routine as
structural poison and leaves it on the interpreter.

## Declaring the commands

```
# any one bank cfg; the program has one COP vector
cop_operands CB 4       # COP #$CB: decoding continues 4 bytes after the site's 2
cop_operands 1F end     # COP #$1F: nothing falls through
```

`<number>` is hexadecimal, `<bytes>` decimal (0-255). Use `end` for a command
that always jumps or leaves the routine, and for one whose length depends on
its parameters. A command that is not listed keeps the default of 0 bytes. The
declarations of all bank configs are merged; two different sizes for one
number are an error. A conditional command (falls through or jumps) takes the
size of its fall-through; name its targets with `func` when they matter.

Without any `cop_operands` line, decoding is unchanged.

A wrong size is a decode error, not a run-time one: the COP itself always runs
on the interpreter, with the real handler, so execution continues at the
address the handler chose. Compiled code after the COP is entered only at an
instruction its variant holds, with matching M/X.

## Resuming after the handler

With `aot_resume`, a frame that hands a COP to the interpreter is recorded at
the S it had before the COP. The handler's `RTI` brings S back to that value,
and the frame then continues compiled at the address it landed on, if the
variant contains that instruction. A handler that drops the interrupt frame and
returns to the routine's caller instead raises S above the record, which
discards it.

## Tests

`tests/v2/test_cop_operands.py`, and `cop_operands_parse` /
`cop_operands_are_skipped` in the native analyzer.
