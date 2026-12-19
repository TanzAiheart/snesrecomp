"""Synthetic SNESRecomp labels, no commercial ROM or binary required."""
import unittest

from tools.v2_emit import VariantKey, reference_roots
import snes65816 as cpu


class ReferenceBuildTest(unittest.TestCase):
    digest = 'a' * 64

    def setUp(self):
        self.addCleanup(cpu.set_rom_mapping, cpu.get_rom_mapping())
        cpu.set_rom_mapping("lorom")

    def scan(self, data, declared=()):
        return reference_roots(b"\0" + self.digest.encode() + b"\0" + data,
                               self.digest, 32768, declared)

    def test_identity_required(self):
        with self.assertRaisesRegex(ValueError, "SHA-256"):
            reference_roots(b"\0bank_00_8123_M1X0\0", self.digest, 32768, ())

    def test_only_whole_generated_names(self):
        with self.assertRaisesRegex(ValueError, "no generated"):
            self.scan(b"my_bank_00_8123_M1X0\0bank_00_8123_M1X2\0bank_00_8123_M1X0_extra\0")

    def test_preserve_widths_and_execution_bank(self):
        data = (b"bank_80_8123_M1X0\0bank_80_8123_M1X1\0" * 2
                + b"bank_00_8123_M0X1\0")
        self.assertEqual(self.scan(data), {VariantKey(0x808123, 1, 0),
                                           VariantKey(0x808123, 1, 1),
                                           VariantKey(0x008123, 0, 1)})

    def test_skip_configured_unmapped_and_outside_image(self):
        data = (b"bank_00_8123_M1X0\0bank_00_2123_M1X0\0"
                b"bank_7E_8123_M1X0\0bank_01_8123_M1X0\0")
        self.assertEqual(self.scan(data, {0x8123}), set())
