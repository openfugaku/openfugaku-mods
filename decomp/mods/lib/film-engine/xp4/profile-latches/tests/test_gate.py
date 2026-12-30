"""Host check of lib/films/xt4's gate (gate.c) with latch.c and the generated recipes: the built-ins run on PROVIA's
slot and keep nothing, so they gate as before; a recipe on another base takes its stages only on its slot, leaves the
groups it keeps to stock, and reads as ACTIVE_OTHER in film_sims_active."""
from pathlib import Path
import re
import subprocess

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

ROOT = Path(__file__).resolve().parents[7]
LIB = Path(__file__).resolve().parents[1]
GUIDE = ROOT / 'decomp/mods/film-sims/walkthroughs/focal-keypad/tone.py'
FLAGS = ('-std=c11', '-Wall', '-Wextra', '-Werror')
# The generated recipes leave trailing fields to zero (points2 of a one-curve film; keep, base and slot of every one).
GENERATED_FLAGS = FLAGS + ('-Wno-missing-field-initializers',)


def test_the_gate_keys_on_the_recipe_slot_and_honors_keep():
    include = tuple((LIB / path).relative_to(ROOT) for path in ('include', 'tests/host'))
    sources = (LIB / 'tests/gate_check.c', LIB / 'gate.c', LIB / 'latch.c', LIB.parents[2] / 'films/xt4/films.generated.c')
    objects = tuple(HostObject(path.relative_to(ROOT), GENERATED_FLAGS if path.name == 'films.generated.c' else FLAGS,
                               include, optional_warnings=False) for path in sources)
    executable = HostBuilder(ROOT, cc='cc').build_check(HostLink('films-xt4-gate', objects))
    output = subprocess.run([str(executable)], check=True, capture_output=True, text=True).stdout.split()
    layout = dict(zip(output[0::2], map(int, output[1::2])))
    assert (layout['keep'], layout['base'], layout['slot'], layout['size']) == (240, 241, 242, 244), layout
    # The X-S10 tone guide reads the recipes in place, at these offsets.
    guide = GUIDE.read_text()
    for names, fields in ((('RECIPE_SIZE', 'RECIPE_CHANNELS', 'RECIPE_POINTS'), ('size', 'channels', 'points')),
                          (('RECIPE_BOUNDS', 'RECIPE_CHROMA', 'RECIPE_CORRECTIONS', 'RECIPE_GAINS'),
                           ('bounds', 'chroma', 'corrections', 'gains'))):
        values = re.search(rf'^{", ".join(names)}(?:, \w+)* = ([\d, ]+)', guide, re.M).group(1).split(',')
        assert [int(value) for value in values[:len(fields)]] == [layout[field] for field in fields], names
