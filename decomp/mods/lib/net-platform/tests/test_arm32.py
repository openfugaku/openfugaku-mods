#!/usr/bin/env python3
"""Link the OTA engine and network bindings into one ARM32 image."""
from pathlib import Path
import unittest


LIB = Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest  # noqa: E402


class Arm32ImageLink(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime(LIB / "tests/link")
        cls.manifest = modtest.load_manifest(cls.build)

    def test_full_ota_client_image_links(self):
        libraries = {item["name"] for item in self.manifest["libs"]}
        self.assertIn("net-platform", libraries)
        self.assertIn("net-worker", libraries)
        self.assertIn("ota-client", libraries)
        self.assertIn("corehttp", libraries)
        self.assertIn("mbedtls", libraries)
        self.assertIn("nuttx-net", libraries)

        regions = self.manifest["regions"]
        self.assertTrue(regions)
        used = int(self.manifest["region"]["used"], 16)
        self.assertEqual(used, int(regions[0]["size"]))
        self.assertGreater(used, 0)
        for region in regions:
            self.assertEqual(modtest.sha256(
                (Path(self.build) / region["file"]).read_bytes()),
                region["sha256"])

    def test_shared_network_bindings_are_linked_once(self):
        names = [symbol["name"] for symbol in self.manifest["symbols"]]
        for name in ("fm_corehttp_resolve_ipv4", "fm_tls_calloc",
                     "fm_tls_entropy", "fm_tls_time", "clock_gettime", "time",
                     "fm_nuttx_net_clock_settime",
                     "fm_net_platform_dns_from_lease",
                     "fm_net_worker_start"):
            with self.subTest(name=name):
                self.assertEqual(names.count(name), 1)


if __name__ == "__main__":
    unittest.main()
