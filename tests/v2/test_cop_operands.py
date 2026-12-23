"""`cop_operands`: inline parameters after a COP are not code."""
import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'recompiler'))
from _helpers import make_lorom_bank0  # noqa: E402
import snes65816  # noqa: E402
from v2.cfg_loader import load_bank_cfg  # noqa: E402
from v2.decoder import decode_function  # noqa: E402


def _load(tmp_path, text):
    path = tmp_path / 'bank00.cfg'
    path.write_text(text)
    return load_bank_cfg(str(path))


def test_parse(tmp_path):
    cfg = _load(tmp_path, "bank = 00\ncop_operands CB 4\ncop_operands 1F end\n")
    assert cfg.cop_operands == {0xCB: 4, 0x1F: None}


@pytest.mark.parametrize("bad", ["CB", "CB x", "100 1", "CB 256", "CB 1\ncop_operands CB 1"])
def test_parse_errors(tmp_path, bad):
    with pytest.raises(ValueError):
        _load(tmp_path, f"bank = 00\ncop_operands {bad}\n")


def _pcs(sizes):
    # COP #$05, two parameter bytes that read as BRK, COP #$06, RTS
    mapping = snes65816.get_rom_mapping()
    snes65816.set_rom_mapping(snes65816.ROM_MAP_LOROM)
    snes65816.set_cop_operands(sizes)
    try:
        rom = make_lorom_bank0({0x8000: bytes.fromhex("02 05 00 00 02 06 60")})
        graph = decode_function(rom, 0, 0x8000, 0, 0)
        return sorted(key.pc & 0xFFFF for key in graph.insns)
    finally:
        snes65816.set_cop_operands(None)
        snes65816.set_rom_mapping(mapping)


def test_parameters_are_skipped():
    assert _pcs({5: 2}) == [0x8000, 0x8004, 0x8006]
    assert _pcs({5: 2, 6: None}) == [0x8000, 0x8004]


def test_undeclared_program_is_unchanged():
    assert _pcs({}) == [0x8000, 0x8002]     # the parameter bytes read as a BRK
