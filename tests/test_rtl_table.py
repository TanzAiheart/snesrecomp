import tempfile
import unittest
from pathlib import Path

from tools import rtl_table as rtl


class RtlTableTest(unittest.TestCase):
    def setUp(self):
        self.addCleanup(rtl.cpu.set_rom_mapping, rtl.cpu.get_rom_mapping())
        rtl.cpu.set_rom_mapping("lorom")
        self.rom = bytearray(65536)
        self.rom[:9] = bytes.fromhex("bd 02 90 48 bc 00 90 5a 6b")
        self.rom[0x9000:0x900c] = bytes.fromhex(
            "ff 80 81 aa ff 80 81 bb 00 88 80 cc")

    def test_data_bank_padding_duplicates_and_carry(self):
        self.assertEqual(rtl.recover(self.rom, 0x808008, 0x81, 3),
                         [0x818100, 0x818100, 0x808801])

    def test_reject_bad_sequence_or_table(self):
        for offset, value in [(1, 3), (8, 0x60), (0x9002, 0x7e), (0x9001, 0xff)]:
            image = self.rom.copy()
            image[offset] = value
            with self.subTest(offset=offset), self.assertRaises(ValueError):
                rtl.recover(image, 0x808008, 0x81, 3)

    def test_bounds(self):
        for count in (0, 4097):
            with self.assertRaises(ValueError):
                rtl.recover(self.rom, 0x808008, 0x81, count)
        with self.assertRaises(ValueError):
            rtl.recover(self.rom[:0x9002], 0x808008, 0x81, 1)

    def test_mirrored_cfg_checks_order(self):
        with tempfile.TemporaryDirectory() as folder:
            cfg = Path(folder) / "bank00.cfg"
            cfg.write_text("bank = 0\nindirect_dispatch 8008 2 ptrtail targets:818100,808801\n")
            rtl.check(cfg, 0x808008, [0x818100, 0x808801])
            with self.assertRaises(ValueError):
                rtl.check(cfg, 0x808008, [0x808801, 0x818100])


class MetalMaxReturnsTest(unittest.TestCase):
    def test_reference_project(self):
        import hashlib
        import json
        import os

        rom = os.getenv("MMR_ROM")
        project = os.getenv("MMR_PROJECT")
        if not rom or not project:
            self.skipTest("set MMR_ROM and MMR_PROJECT for the local cartridge check")
        self.addCleanup(rtl.cpu.set_rom_mapping, rtl.cpu.get_rom_mapping())
        image = rtl.cpu.load_rom(rom)
        self.assertEqual(hashlib.sha256(image).hexdigest(),
                         "6a68e1806d8d72accb4a5218330210e178880216863c1c38b8865032c5c28724")
        targets = rtl.recover(image, 0x8081de, 0x80, 5)
        rtl.check(Path(project) / "recomp/bank00.cfg", 0x8081de, targets)
        manifest = os.getenv("MMR_MANIFEST")
        if manifest:
            nodes = json.loads(Path(manifest).read_text(encoding="utf-8"))["nodes"]
            for key in ("8081D4:M1X0", "8081B7:M1X0"):
                self.assertEqual(nodes[key]["disposition"], "aot_eligible")
            self.assertEqual(nodes["8081D4:M1X0"]["max_pc24"], 0x8081de)
