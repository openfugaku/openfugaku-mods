import json

import pytest

from decomp.tools import mod


@pytest.mark.parametrize("firmware", ["x70-110", "xe2-411", "xe2s-111", "x30-103"])
def test_clarity_selects_the_firmware_metadata_path(firmware):
    target = json.loads((mod.MODS / "targets" / f"{firmware}.json").read_text())
    clarity = mod.load_mod("clarity")
    selection = mod.resolve_libs([clarity], target=target)
    packages = {item["library"]: item for item in selection}
    include_roots = {item["name"]: item["directory"] / "include" for item in selection}
    for consumer in (clarity, packages["raw-conversion-events"], packages["still-passes"]):
        binding = next(include_roots[name] / "target/fm_picture_metadata_port.h"
                       for name in consumer["lib_includes"]
                       if (include_roots[name] / "target/fm_picture_metadata_port.h").is_file())
        assert ("picture-metadata/exr2" in binding.as_posix()) == (firmware == "x70-110")

    if firmware == "x70-110":
        assert packages["makernote"]["direct_libs"] == ["lib-libc", "lib-makernote/short-value", "lib-picture-metadata"]
        assert packages["picture-metadata"]["providers"][:2] == [
            "lib-picture-metadata/exr2", "lib-picture-metadata/exr2/user-comment"]
    else:
        assert "makernote" in packages
        assert "picture-metadata/exr2" not in packages
