"""Host witness for the X-T20 cursor and DMA buffer ownership rules."""
import json
from pathlib import Path
import subprocess

from decomp.tools.mod import library_target_header
from tools.ctest.ninja import HostBuilder, HostLink, HostObject

LIB = Path(__file__).resolve().parents[1]
MODS = LIB.parents[2]
ROOT = MODS.parents[1]


def test_ring(tmp_path):
    target = json.loads((MODS / "targets/xt20-211.json").read_text())
    manifest = json.loads((LIB / "lib.json").read_text())
    name, contents = library_target_header(
        {"name": "audio-capture/xpp", "library": "audio-capture/xpp", "meta": manifest}, target)
    include = tmp_path / "gen"
    include.mkdir()
    (include / name).write_text(contents)
    includes = (tmp_path, LIB.parent / "include", LIB.parents[1] / "caches/include",
                LIB.parents[1] / "lifetime/include")
    flags = ("-DA7_CARD_TARGET", "-std=c99", "-Wall", "-Wextra", "-Werror")
    check = HostBuilder(ROOT, build_root=tmp_path).build_check(HostLink(
        "audio-capture-xpp-ring", (
            HostObject(LIB / "capture.c", includes=includes, flags=(*flags, "-DXPP_AUDIO_CAPTURE_COPY=test_copy")),
            HostObject(LIB / "tests/ring_driver.c", includes=includes, flags=flags),
        )))
    subprocess.run([str(check)], check=True, timeout=10)
