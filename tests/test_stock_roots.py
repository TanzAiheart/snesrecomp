import hashlib
import tempfile
import unittest
from pathlib import Path

from tools.v2_emit import VariantKey, read_stock_roots
import snes65816 as cpu


class StockRootTests(unittest.TestCase):
    def setUp(self):
        self.addCleanup(cpu.set_rom_mapping, cpu.get_rom_mapping())
        cpu.set_rom_mapping("lorom")
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.path = Path(folder.name) / "stock.roots"
        # LDA #$20 followed by RTL in 8-bit accumulator mode.
        self.rom = bytes.fromhex("a9 20 6b 6b") + bytes(32764)
        self.digest = hashlib.sha256(self.rom).hexdigest()

    def read(self, line="808000:M1X0 2 808000 808002", declared=()):
        self.path.write_text(f"{self.digest}\n{line}\n", encoding="ascii")
        return read_stock_roots(self.path, self.rom, declared)

    def test_exact_mode_and_config_priority(self):
        self.assertEqual(set(self.read()), {VariantKey(0x808000, 1, 0)})
        self.assertFalse(self.read(declared={0x808000}))

    def test_wrong_revision(self):
        self.digest = "0" * 64
        with self.assertRaisesRegex(ValueError, "SHA-256"):
            self.read()

    def test_bad_mode_bounds_and_mapping(self):
        for row in ("808000:M0X0 2 808000 808002", "808000:M1X0 3 808000 808002",
                    "808000:M1X2 2 808000 808002", "7E8000:M1X0 1 7E8000 7E8000",
                    "018000:M1X0 1 018000 018000"):
            with self.subTest(row=row), self.assertRaises(ValueError):
                self.read(row)


class MetalMaxStockTests(unittest.TestCase):
    def test_stock_manifest(self):
        import json
        import os

        rom = os.getenv("MMR_ROM")
        manifest = os.getenv("MMR_STOCK_MANIFEST")
        if not rom or not manifest:
            self.skipTest("set MMR_ROM and MMR_STOCK_MANIFEST for stock integration")
        self.addCleanup(cpu.set_rom_mapping, cpu.get_rom_mapping())
        profile = Path(__file__).resolve().parents[1] / "profiles/metal_max_returns_jpn.roots"
        entries = read_stock_roots(profile, cpu.load_rom(rom), set())
        self.assertEqual(len(entries), 360)
        nodes = json.loads(Path(manifest).read_text(encoding="utf-8"))["nodes"]
        for key, bounds in entries.items():
            node = nodes[key.manifest_key]
            self.assertEqual(node["disposition"], "aot_eligible", key)
            self.assertEqual((node["instruction_count"], node["min_pc24"],
                              node["max_pc24"]), bounds, key)
