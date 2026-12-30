"""ARM build check for layout through the mod system."""
import json
import unittest
from pathlib import Path

import pytest

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[4]
from decomp.tools import mod_port
from decomp.tools import mod_ninja_probe

BUILD = mod_ninja_probe.Request(
    libraries=("compiler-runtime", "focal/layer-layout"),
    mode=None, build_mode="release", link=False,
)
pytestmark = pytest.mark.ninja_build(BUILD)


class LayerLayoutArmTests(unittest.TestCase):
    def test_library_compiles_for_arm_needing_only_its_libraries(self):
        generation = mod_ninja_probe.build(BUILD)
        manifest = json.loads((generation / "manifest.json").read_text())
        self.assertEqual(manifest["mode"], "probe")
        objects = manifest["objects"]
        names = [item["owner"].removeprefix("lib-") for item in objects]
        self.assertLess(names.index("focal/layer"), names.index("focal/layer-layout"))
        self.assertLess(names.index("clay"), names.index("focal/layer-layout"))
        layout_object = next(item for item in reversed(objects)
                             if item["owner"] == "lib-focal/layer-layout")
        undefined, _ = mod_port.object_inputs(generation / layout_object["file"])
        clay = {name for name in undefined if name.startswith("Clay")}
        self.assertTrue(set(undefined) - clay <= {
            "memset", "memcpy", "x70_glyphs_measure", "Focal_DLWriter_begin",
            "Focal_DL_write", "Focal_DL_writeText", "Focal_DLWriter_end", "Focal_DL_text",
            "Focal_Layer_find", "Focal_Layer_add", "Focal_Layer_remove",
            "Focal_Layer_setFrame", "Focal_Layer_setFlags", "Focal_Layer_setContent",
        }, undefined)


if __name__ == "__main__":
    unittest.main()
