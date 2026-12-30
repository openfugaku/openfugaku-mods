"""The JSON test driver names only settings that exist. Needs no mod build, so every CI run checks it:
a driver that names a removed setting compiles nowhere, and every test in test_generated.py stops."""
from pathlib import Path
import re

COMPONENT = Path(__file__).resolve().parents[1]


def test_every_driver_codec_is_generated():
    named = set(re.findall(r'\bCODEC\((\w+)\)', (COMPONENT / 'tests/driver.c').read_text())) - {'name'}
    generated = {name for header in (COMPONENT / 'generated').rglob('*.h')
                 for name in re.findall(r'\bjson_write_settings_(\w+)\(', header.read_text())}
    assert named and generated
    assert named <= generated, f'settings that no longer exist: {sorted(named - generated)}'
