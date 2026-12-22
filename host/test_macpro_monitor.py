#!/usr/bin/env python3
"""Unit tests for host/macpro_monitor.py."""

from __future__ import annotations

import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import macpro_monitor as mm  # noqa: E402


class TestMbpfanParsing(unittest.TestCase):
    def test_parses_inline_comments(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            conf = Path(tmp) / "mbpfan.conf"
            conf.write_text(
                "[general]\n"
                "# min_fan1_speed = 500\n"
                "min_fan1_speed = 900\t# override fan min\n"
                "max_fan1_speed = 1900 # override fan max\n"
                "low_temp = 50\n",
                encoding="utf-8",
            )
            self.assertEqual(mm.parse_mbpfan_conf(conf), (900, 1900))

    def test_missing_file_returns_none(self) -> None:
        self.assertEqual(mm.parse_mbpfan_conf("/nonexistent/mbpfan.conf"), (None, None))


class TestApplesmcFiltering(unittest.TestCase):
    def test_filter_valid_temp_rejects_bogus_values(self) -> None:
        for bogus in (-127000, -53000, -44000, 0, 125000, None):
            self.assertIsNone(mm.filter_valid_temp(bogus, 0.0, 120.0), msg=f"bogus={bogus}")
        self.assertEqual(mm.filter_valid_temp(44750, 0.0, 120.0), 44.8)
        self.assertEqual(mm.filter_valid_temp(26500, 0.0, 80.0), 26.5)
        self.assertIsNone(mm.filter_valid_temp(90000, 0.0, 80.0))

    def test_read_applesmc_temps_selects_max_valid_gpu(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            smc = Path(tmp) / "applesmc.768"
            smc.mkdir()
            entries = {
                "temp1": ("TA0P", "26800"),
                "temp2": ("TG0D", "-127000"),
                "temp3": ("TG1D", "43300"),
                "temp4": ("TC0P", "50000"),
            }
            for stem, (label, raw) in entries.items():
                (smc / f"{stem}_label").write_text(label, encoding="utf-8")
                (smc / f"{stem}_input").write_text(raw, encoding="utf-8")

            tmap = mm.discover_applesmc_temp_map(smc)
            tg, ta = mm.read_applesmc_temps(tmap)
            self.assertEqual(tg, 43.3)
            self.assertEqual(ta, 26.8)

    def test_read_applesmc_temps_both_gpu_valid_uses_max(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            smc = Path(tmp) / "applesmc.768"
            smc.mkdir()
            (smc / "temp1_label").write_text("TG0D", encoding="utf-8")
            (smc / "temp1_input").write_text("41500", encoding="utf-8")
            (smc / "temp2_label").write_text("TG1D", encoding="utf-8")
            (smc / "temp2_input").write_text("44750", encoding="utf-8")
            (smc / "temp3_label").write_text("TA0P", encoding="utf-8")
            (smc / "temp3_input").write_text("-53000", encoding="utf-8")

            tmap = mm.discover_applesmc_temp_map(smc)
            tg, ta = mm.read_applesmc_temps(tmap)
            self.assertEqual(tg, 44.8)
            self.assertIsNone(ta)


class TestMeminfoParsing(unittest.TestCase):
    def test_parse_meminfo_text(self) -> None:
        sample = (
            "MemTotal:       32820480 kB\n"
            "MemAvailable:   28835840 kB\n"
            "SwapTotal:      16777216 kB\n"
            "SwapFree:       16777216 kB\n"
        )
        mem = mm.parse_meminfo_text(sample)
        self.assertEqual(mem["mt"], 31.3)
        self.assertEqual(mem["mu"], 3.8)
        self.assertEqual(mem["mp"], 12.1)
        self.assertEqual(mem["su"], 0.0)
        self.assertEqual(mem["st"], 16.0)


class TestLiveCollectMetrics(unittest.TestCase):
    def test_collect_metrics_schema_and_ndjson(self) -> None:
        data = mm.collect_metrics(prime_wait=0.05)
        expected_keys = {
            "t", "tc", "tg", "ta", "f", "fmin", "fmax",
            "cpu", "mhz", "mmin", "mmax",
            "mu", "mt", "mp", "su", "st", "up",
        }
        self.assertTrue(expected_keys.issubset(data.keys()), f"Missing: {expected_keys - data.keys()}")

        self.assertIsInstance(data["t"], (int, float))
        self.assertIsInstance(data["tc"], list)
        self.assertGreaterEqual(len(data["tc"]), 1)
        for core_t in data["tc"]:
            self.assertIsInstance(core_t, (int, float))
        self.assertIsInstance(data["tg"], (int, float))
        self.assertIsInstance(data["ta"], (int, float))
        self.assertIsInstance(data["f"], int)
        self.assertIsInstance(data["fmin"], int)
        self.assertIsInstance(data["fmax"], int)
        self.assertGreater(data["fmax"], data["fmin"])
        self.assertIsInstance(data["cpu"], (int, float))
        self.assertGreaterEqual(data["cpu"], 0.0)
        self.assertLessEqual(data["cpu"], 100.0)
        self.assertIsInstance(data["mhz"], int)
        self.assertIsInstance(data["mmin"], int)
        self.assertIsInstance(data["mmax"], int)
        self.assertIsInstance(data["mu"], (int, float))
        self.assertIsInstance(data["mt"], (int, float))
        self.assertIsInstance(data["mp"], (int, float))
        self.assertIsInstance(data["su"], (int, float))
        self.assertIsInstance(data["st"], (int, float))
        self.assertIsInstance(data["up"], int)

        encoded = mm.encode_ndjson(data)
        self.assertTrue(encoded.endswith("\n"))
        self.assertNotIn(" ", encoded)
        decoded = json.loads(encoded)
        self.assertEqual(decoded, data)


if __name__ == "__main__":
    unittest.main()
