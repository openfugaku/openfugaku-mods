"""FILM BORDERS prints the name of the camera the image is built for.

The edge printing names the film simulation, or the camera where the film is not known. The name comes from
lib/camera-model, which the build writes from the firmware registry, so a body cannot print another camera's name."""
from pathlib import Path
import re

MOD = Path(__file__).resolve().parents[1]


def test_no_source_writes_a_cameras_name():
    text = "".join(re.sub(r"/\*.*?\*/|//[^\n]*", "", path.read_text(), flags=re.S) for path in sorted(MOD.glob("*.c")))
    assert "FM_CameraModel_name" in text
    named = [string for string in re.findall(r'"([^"\n]*)"', text) if re.search(r"FUJIFILM\s*\S|\bX-?[A-Z]*\d", string)]
    assert named == [], "a camera's name is written in the source"
