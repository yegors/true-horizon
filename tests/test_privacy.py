"""Synthetic inputs only. Run with python tests/test_privacy.py."""
import gzip
import io
from pathlib import Path
import sys
import unittest
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from check_private import problem
from logview import viewer_page


class PrivacyTests(unittest.TestCase):
    def test_private_files(self):
        for name in (".private/file", "a/.scratch/note", ".env.dev", "a/PodLinkSecret.h",
                     "2025-01-01_1200Z_123.BIN", "a/logs/a", "track.KMZ", "key.jks",
                     "interrupted.BIN.part", "day.feed", "then/day.tsv", "capture.pcap", ".npmrc"):
            with self.subTest(name=name):
                self.assertIsNotNone(problem(name, b""))

    def test_viewer_offline_by_default(self):
        self.assertTrue(problem("logs-from-test/.logview.json", b"{}"))
        self.assertNotRegex(viewer_page(), rb'(?:src|href)="(?:https?:)?//')
        self.assertIn(b"maplibre-gl.js", viewer_page(online_map=True))
        self.assertNotIn(b"maplibre-gl.js", viewer_page())

    def test_renamed_and_compressed(self):
        data = b"\xa3\x95\x80"
        self.assertTrue(problem("x", data))
        self.assertTrue(problem("x", gzip.compress(data)))
        buf = io.BytesIO()
        with zipfile.ZipFile(buf, "w") as z:
            z.writestr("x.csv", b'comment\n"Latitude";"Longitude"')
        self.assertTrue(problem("x", buf.getvalue()))

    def test_derived_recordings(self):
        for raw in (b"#ATT\tRoll\tPitch", b"0.1\tSAYS\ttest", b"Time_s,TimeUS[us],Roll[deg]",
                    b"Lat[deg],Lng[deg]", b"$GN" + b"GGA,000000", b"<gx:" + b"Track>"):
            with self.subTest(record=raw):
                self.assertTrue(problem("renamed", raw))
                self.assertTrue(problem("archive.gz", gzip.compress(raw)))

    def test_content(self):
        self.assertTrue(problem("docs/certification/drives.md", b"10.12345"))
        self.assertTrue(problem("hardware/test.csv", b"Time_s,TimeUS"))
        self.assertTrue(problem("x.txt", b"t_s,track_deg,knots"))
        self.assertTrue(problem("x.txt", b"date,latitude,longitude"))
        self.assertTrue(problem("x", b"ghp_" + b"z" * 36))
        self.assertIsNone(problem("parts.csv", b"ref,value\nR1,100"))
        self.assertIsNone(problem("tests/data/phone/flight.bin", b"example"))


if __name__ == "__main__":
    unittest.main()
