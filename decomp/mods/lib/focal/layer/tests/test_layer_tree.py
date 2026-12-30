"""ARM build check for the layer tree through the mod system."""
import json
import unittest
from pathlib import Path

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[4]
from decomp.tools import mod, mod_ninja_probe as probe, mod_port
from toolchains.arm_runtime import archive

class LayerTreeArmTests(unittest.TestCase):
    def test_library_compiles_and_links_with_libc_for_arm(self):
        libs = mod.resolve_libs([dict(libs=["focal/layer"])])
        names = [lib["library"] for lib in libs]
        self.assertLess(names.index("focal/display-list"), names.index("focal/layer"))
        self.assertLess(names.index("rect"), names.index("focal/layer"))
        generation = probe.build(probe.Request(
            libraries=("focal/layer",), mode=None, region=(0x2000000, 0x10000),
            keep=(".text .text.*",), archive=str(archive())))
        manifest = json.loads((generation / "manifest.json").read_text())
        layer_object = next(item for item in reversed(manifest["objects"])
                            if item["owner"] == "lib-focal/layer")
        undefined, _ = mod_port.object_inputs(generation / layer_object["file"])
        outside = {name for name in undefined if not name.startswith(("FM_Rect_", "FM_Rects_"))}
        self.assertTrue(outside <= {"memcpy", "memset", "Focal_DLArena_compact", "Focal_DLSpan_difference"}, undefined)

        raw = (generation / "mods.elf").read_bytes()
        symbols = mod.read_elf(raw)["symbols"]
        for name in ("Focal_LayerTree_init", "Focal_Layer_add", "Focal_Layer_remove",
                     "Focal_Layer_move", "Focal_Layer_find", "Focal_LayerTree_damage",
                     "Focal_LayerTree_drawn", "Focal_Layer_hitTest",
                     "Focal_Layer_hitRegion", "Focal_LayerTree_compact"):
            self.assertIn(name, symbols)


if __name__ == "__main__":
    unittest.main()
