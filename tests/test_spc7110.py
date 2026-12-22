"""SPC7110 mapping in the analyzer, and one small image through the toolchain."""
from pathlib import Path
import json
import subprocess
import sys

import pytest

from snes65816 import (detect_rom_mapping, get_rom_mapping, is_rom_address, load_rom,
                       rom_bank_aliases, rom_bank_mirror, rom_offset, set_rom_mapping,
                       vector_table_offset)

ROOT = Path(__file__).resolve().parents[1]


def build_image(size=0x500000):
    image = bytearray(size)
    header = 0xFFC0
    image[header:header + 21] = b"SYNTHETIC TEST IMAGE "
    image[header + 0x15:header + 0x1B] = bytes([0x3A, 0xF9, 0x0D, 0x03, 0x00, 0x33])
    image[header + 0x1C:header + 0x20] = bytes([0x00, 0x00, 0xFF, 0xFF])
    for vector in (0x2A, 0x2E):
        image[header + vector:header + vector + 2] = bytes([0x10, 0x80])
    image[header + 0x3C:header + 0x3E] = bytes([0x00, 0x80])
    # $00:8000 CLC XCE; JSL $C1:2000; JSL $D0:0000; BRA self
    image[0x8000:0x800C] = bytes.fromhex("18fb220020c1220000d080fe")
    image[0x8010] = 0x40
    image[0x12000:0x12003] = bytes.fromhex("a92a6b")
    image[0x100000:0x100003] = bytes.fromhex("a9556b")
    return image


@pytest.fixture
def spc7110(tmp_path):
    previous = get_rom_mapping()
    path = tmp_path / "synthetic.sfc"
    path.write_bytes(build_image())
    try:
        yield path, load_rom(path)
    finally:
        set_rom_mapping(previous)


def test_only_the_program_rom_is_static(spc7110):
    _, image = spc7110
    assert get_rom_mapping() == "spc7110"
    assert vector_table_offset(image) == 0xFFE0
    assert rom_offset(0x00, 0xF31B) == 0xF31B
    assert rom_offset(0x8F, 0x8000) == 0xF8000
    assert rom_offset(0xC1, 0x1234) == 0x11234
    for bank, addr in ((0x00, 0x7FFF), (0x10, 0x8000), (0x40, 0x8000), (0x50, 0),
                       (0xD0, 0), (0xFF, 0xFFFF)):
        assert not is_rom_address(bank, addr)
        with pytest.raises(AssertionError):
            rom_offset(bank, addr)
    assert rom_bank_aliases(0xC3, 0x9000) == (0xC3, 0x03, 0x83)
    assert rom_bank_aliases(0xC3, 0x1000) == (0xC3,)
    assert rom_bank_mirror(0x03) == 0x83
    assert rom_bank_mirror(0xC3) is None and rom_bank_mirror(0x20) is None


def test_detection_needs_the_board_map_mode():
    image = build_image()
    assert detect_rom_mapping(image) == "spc7110"
    image[0xFFD5] = 0x20  # ST018 shares cartridge type $F5
    image[0xFFD6] = 0xF5
    assert detect_rom_mapping(image) != "spc7110"
    assert detect_rom_mapping(build_image()[:0x100000]) != "spc7110"


def test_probe_reports_the_board(spc7110):
    path, _ = spc7110
    out = subprocess.run([sys.executable, str(ROOT / "tools/new_project/probe_rom.py"),
                          str(path)], capture_output=True, text=True, check=True).stdout
    assert "spc7110" in out and "SPC7110 + RTC" in out and "Synthetic Test Image" in out


def test_bankable_code_stays_interpreted(spc7110, tmp_path):
    path, _ = spc7110
    cfg = tmp_path / "cfg"
    cfg.mkdir()
    (cfg / "bank00.cfg").write_text("bank = 00\nauto_vectors\n")
    output = tmp_path / "generated"
    subprocess.run([sys.executable, str(ROOT / "tools/v2_emit.py"), "--rom", str(path),
                    "--cfg-dir", str(cfg), "--out-dir", str(output),
                    "--no-host-root-scan"], check=True)
    nodes = json.loads((output / "program_manifest.json").read_text())["nodes"]
    assert nodes["C12000:M1X1"]["disposition"] == "aot_eligible"
    assert not any(key.startswith("D0") for key in nodes)
    # $D0 is data ROM: whichever page is selected at run time, not page 0. The
    # callee is unknown, so its caller cannot be proven either.
    reset = nodes["008000:M1X1"]
    assert reset["disposition"] == "lle_only"
    assert any("D00000" in reason for reason in reset["reasons"])
