"""Host checks of the streamed input and generated fit constants."""

from pathlib import Path
import subprocess

from decomp.mods.lib.luts.xpp.convert import generate_model
from tools.ctest.ninja import HostBuilder
from tools.ctest.run import load_checks


def test_cube_stream():
    directory = Path(__file__).resolve().parent
    root = directory.parents[6]
    check, = load_checks(root, [directory / "cube-tests.json"])
    program = HostBuilder(root).build_check(check)
    result = subprocess.run([str(program)], capture_output=True, text=True, timeout=30)
    assert result.returncode == 0, result.stdout + result.stderr
    assert result.stdout == "cube parsing passed\n"


def test_generated_model_matches_host():
    assert (generate_model.HERE / "model_data.generated.h").read_text() == generate_model.model_data()
    assert (generate_model.HERE / "extension/tables.generated.h").read_text() == generate_model.tables_data()
    assert (generate_model.HERE / "fit_data.generated.h").read_text() == generate_model.fit_data()
