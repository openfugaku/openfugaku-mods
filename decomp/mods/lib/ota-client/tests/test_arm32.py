"""The update engine compiles for ARM32 with the mod toolchain."""

import json
from pathlib import Path
import shlex
import subprocess
import unittest


LIB = Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest  # noqa: E402
from decomp.tools import mod  # noqa: E402
from decomp.tools import mod_package_layout  # noqa: E402


class Arm32Compile(unittest.TestCase):
    def test_library_compiles(self):
        modtest.require_toolchain()
        metadata = json.loads((LIB / "lib.json").read_text())
        self.assertEqual(metadata["architectures"], ["arm32"])
        self.assertIn("corehttp", metadata["libs"])
        self.assertIn("sd-boot-v2-store", metadata["libs"])
        self.assertIn("nuttx-net", metadata["libs"])
        self.assertIn("settings", metadata["libs"])
        output = LIB / "out/tests/arm32"
        output.mkdir(parents=True, exist_ok=True)
        fixture_headers = output / "include"
        fixture_headers.mkdir(exist_ok=True)
        (fixture_headers / "actions.generated.h").write_text(
            "typedef struct x70_action_t x70_action_t;\n")
        (fixture_headers / "bindings.generated.h").write_text(
            "typedef struct fujimod_binding_t fujimod_binding_t;\n")
        flags = (shlex.split(mod.build.COMMON_FLAGS)
                 + shlex.split(mod.build.DEFAULT_FLAGS)
                 + ["-std=gnu99", "-Wall", "-Wextra", "-Werror",
                    "-I", str(LIB / "include"),
                    "-I", str(LIB.parent / "sd-boot-v2-store/include"),
                    "-I", str(LIB.parent / "sd-boot-v2-documents/include"),
                    "-I", str(LIB.parent / "sd-boot-v2-documents/generated"),
                    "-I", str(fixture_headers),
                    "-I", str(LIB.parent / "settings/include"), "-I", str(LIB.parent / "json/include"),
                    "-I", str(LIB.parent / "corehttp/include"),
                    "-I", str(LIB.parent / "nuttx-net/include"),
                    "-I", str(LIB.parent / "nuttx-net/private"),
                    "-I", str(LIB.parent / "nuttx-net/private/arm"),
                    "-I", str(LIB.parent / "libc/include")])
        # lib.json no longer lists sources (package rule 7): compile the package's own C files.
        for source in mod_package_layout.portable_sources(LIB):
            target = output / (source.stem + ".o")
            result = subprocess.run([str(mod.build.CC), *flags, "-c", str(source), "-o", str(target)],
                                    capture_output=True, text=True, timeout=120)
            self.assertEqual(result.returncode, 0, f"{source.name} does not compile:\n{result.stderr[-4000:]}")


if __name__ == "__main__":
    unittest.main()
