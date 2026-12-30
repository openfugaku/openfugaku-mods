from pathlib import Path
import subprocess

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[4]


def test_q_tiles_settings_round_trip_and_validation(tmp_path):
    binary = tmp_path / "q_tiles_settings_check"
    subprocess.run(
        [
            "cc",
            "-std=gnu11",
            "-Wall",
            "-Wextra",
            "-Werror",
            f"-I{ROOT / 'decomp/mods/include'}",
            f"-I{ROOT / 'decomp/mods/lib/actions/include'}",
            f"-I{ROOT / 'decomp/mods/lib/critical-sections/include'}",
            f"-I{ROOT / 'decomp/mods/lib/event/include'}",
            f"-I{ROOT / 'decomp/mods/lib/json/include'}",
            f"-I{ROOT / 'decomp/mods/lib/menu-projection/xp5/include'}",
            f"-I{ROOT / 'decomp/mods/lib/settings/include'}",
            f"-I{HERE.parent / 'include'}",
            str(HERE / "q_tiles_settings_check.c"),
            str(ROOT / "decomp/mods/lib/json/json.c"),
            "-o",
            str(binary),
        ],
        check=True,
    )
    subprocess.run([str(binary)], check=True)
