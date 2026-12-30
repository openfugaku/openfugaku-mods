"""The runtime publishes the extension pack at lib/extension's path.

The runtime does not link lib/extension: confirming a release must work in a
build without extensions. It keeps the path as a literal, so this test holds
the literal and the library's macro together.
"""
import json
import re
from pathlib import Path
import unittest

from decomp.tools import mod, mod_ninja, mod_ninja_extension, mod_sd_card_a7

MOD = Path(__file__).resolve().parents[1]
EXTENSION_HEADER = MOD.parent / "lib/extension/include/fm_extension.h"


def literal(path, names):
    text = path.read_text()
    for name in names:
        match = re.search(r'^#define\s+' + name + r'\s+"([^"]+)"', text, re.M)
        if match:
            return match.group(1)
    raise AssertionError(f"{path}: no {names[0]} definition")


class PackPath(unittest.TestCase):
    def test_xpp_static_workspace_needs_no_uncached_alias(self):
        raw = json.loads((MOD / "mod.json").read_text())
        for target, selector in (("xe3-132", 2), ("xt20-211", None)):
            with self.subTest(target=target):
                body = mod_sd_card_a7.body_for_target(target, device_selector=selector)
                spec = mod_sd_card_a7.mod_specification(body, raw, target)
                self.assertNotIn("dram", mod_sd_card_a7.resolve_libraries(body, [spec], target))

    def test_runtime_uses_the_extension_library_path(self):
        self.assertEqual(
            literal(MOD / "runtime.c", ("PACK_PATH",)),
            literal(EXTENSION_HEADER, ("FM_EXTENSION_PACK_PATH",)),
        )

    def test_confirmation_does_not_require_extensions_or_networking(self):
        target = mod_ninja.arm32_target_policy("x70-110")
        target = {**target, **mod_ninja.boot_patch_target_fields(target)}
        for mode in ("image", "runtime"):
            with self.subTest(mode=mode):
                projection = mod_ninja.project_request(
                    mod_ninja.Request(("sd-boot-v2-runtime",), mode=mode), target)
                libraries = {item["name"].removeprefix(mod.LIB_PREFIX) for item in
                             mod.resolve_libs(projection.active(projection.requested_names),
                                              target=target)}
                self.assertFalse({"extension", "ota-client", "tls-roots", "corehttp"}
                                 & libraries)
                self.assertNotIn("ota-update", projection.requested_names)
                # Only the run-once language pack, which needs no loader:
                # without one the text stays English.
                self.assertEqual([item["meta"]["extension"]["name"] for item in projection.items
                                  if "extension" in item["meta"]], ["locales"])
                self.assertTrue(all(item["meta"]["extension"].get("boot") for item in projection.items
                                    if "extension" in item["meta"]))

    def test_ota_keeps_loader_and_extension_trust_reader(self):
        target = mod_ninja.arm32_target_policy("x70-110")
        target = {**target, **mod_ninja.boot_patch_target_fields(target)}
        for mode in ("image", "runtime"):
            with self.subTest(mode=mode):
                projection = mod_ninja.project_request(
                    mod_ninja.Request(("ota-update",), mode=mode, require_all=True), target)
                libraries = {item["name"].removeprefix(mod.LIB_PREFIX) for item in
                             mod.resolve_libs(projection.active(projection.requested_names),
                                              target=target)}
                self.assertIn("extension", libraries)
                updater = next(item for item in projection.items if item["name"] == "ota-update")
                extension = mod_ninja_extension.extension_item(updater)
                self.assertEqual(extension["extension"], "updates")
                extension_libraries = {item["name"].removeprefix(mod.LIB_PREFIX) for item in
                                       mod.resolve_libs([extension], target=target)}
                self.assertIn("tls-roots", extension_libraries)
                self.assertIn("sd-boot-v2-runtime", projection.requested_names)


if __name__ == "__main__":
    unittest.main()
