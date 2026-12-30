"""The trust bundle ota-update reads is the one tls-roots declares for release."""
import json
import re
import unittest
from pathlib import Path

MOD = Path(__file__).resolve().parents[1]
TLS_ROOTS = MOD.parent / "lib/tls-roots/lib.json"


class ReleaseFiles(unittest.TestCase):
    def test_reads_the_bundle_the_trust_library_declares(self):
        header = (MOD / "x70_ota_update.h").read_text()
        bundle = re.search(r'#define X70_OTA_UPDATE_ROOT_BUNDLE "([^"]+)"', header).group(1)
        declared = json.loads(TLS_ROOTS.read_text())["release_files"]
        self.assertEqual(declared, [bundle])


if __name__ == "__main__":
    unittest.main()
