"""ARM build check for display lists through the mod system."""
import json
import unittest
from pathlib import Path

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[4]
from decomp.tools import mod
from decomp.tools import mod_port
from decomp.tools import mod_availability
from decomp.tools import mod_ninja_probe

class DisplayListArmTests(unittest.TestCase):
    def test_library_compiles_and_links_with_libc_for_arm(self):
        archive = mod_availability.toolchain_archive(mod)
        request = mod_ninja_probe.Request(
            libraries=("compiler-runtime", "focal/display-list"), mode=None,
            build_mode="release", region=(0x2000000, 0x10000),
            keep=(".text", ".text.*"),
            archive=str(archive) if archive is not None else None,
            symbols=(),
        )
        generation = mod_ninja_probe.build(request)
        manifest = json.loads((generation / "manifest.json").read_text())
        self.assertEqual(manifest["mode"], "probe")
        names = [item["owner"].removeprefix("lib-") for item in manifest["objects"]]
        self.assertLess(names.index("libc"), names.index("focal/display-list"))
        display_list = next(item for item in manifest["objects"]
                            if item["owner"] == "lib-focal/display-list")
        undefined, _ = mod_port.object_inputs(generation / display_list["file"])
        self.assertTrue(set(undefined) <= {"memcmp", "memcpy", "memmove", "memset"}, undefined)

        symbols = mod.read_elf((generation / "mods.elf").read_bytes())["symbols"]
        for name in ("Focal_DLArena_init", "Focal_DLWriter_begin", "Focal_DL_write",
                     "Focal_DL_writeText", "Focal_DLWriter_end", "Focal_DLArena_compact"):
            self.assertIn(name, symbols)


if __name__ == "__main__":
    unittest.main()
