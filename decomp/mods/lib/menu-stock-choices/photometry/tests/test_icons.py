"""The checked-in X-Processor Pro artwork is what its generator compiles from the drawn SVGs."""
import importlib.util
from pathlib import Path

XPP = Path(__file__).resolve().parents[1]


def test_generated_artwork_is_current():
    spec = importlib.util.spec_from_file_location('highlight_xpp_gen_icons', XPP / 'gen_icons.py')
    generator = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(generator)
    assert (XPP / 'icons.generated.c').read_text() == generator.generated_source()
