import unittest

from tools.profile_entries import label_match, visits


class ProfileEntryTests(unittest.TestCase):
    def test_exact_modes_and_stable_ties(self):
        log = """[interp_profile] 2 distinct PCs, top 60 by steps (n = steps):
  $8081B7       12  (60.00% steps) M1X0=4 M1X1=8
  $0081B7        8  (40.00% steps) M1X0=8
  $80     12 PCs      12 steps"""
        self.assertEqual(visits(log), [('0081B7:M1X0', 8), ('8081B7:M1X1', 8),
                                       ('8081B7:M1X0', 4)])

    def test_mirrors_are_optional_and_mode_specific(self):
        labels = {"008A8A:M1X0", "7E8000:M1X0"}
        self.assertEqual(label_match("008A8A:M1X0", labels, True), "exact")
        self.assertEqual(label_match("808A8A:M1X0", labels, False), "absent")
        self.assertEqual(label_match("808A8A:M1X0", labels, True), "mirror")
        self.assertEqual(label_match("808A8A:M0X0", labels, True), "absent")
        self.assertEqual(label_match("FE8000:M1X0", labels, True), "absent")

    def test_incomplete_or_multiple_runs(self):
        row = "  $8081B7  2  ( 1.00% steps) M1X0=2\n"
        for log in ("", row.replace("=2", "=1"), row + row):
            with self.assertRaises(ValueError):
                visits(log)
