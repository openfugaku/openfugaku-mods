"""The generated cached-alias range: proven bodies, a body without facts, a range that misses the pool."""
import json
from pathlib import Path

import pytest

from decomp.mods.lib.memory.exr2.runtime import gen_target_facts as generator
from decomp.tools import mod_library_dependencies
from decomp.mods.lib.resources.stock_choice_inputs import StockInputError

HERE = Path(__file__).resolve().parents[1]

PROVEN = sorted(path.stem for path in (HERE / 'target-facts').glob('*.json'))


def values(out):
    return {fields[1]: int(fields[2].rstrip('u')) for fields in
            (line.split() for line in (out / generator.OUTPUT).read_text().splitlines())
            if len(fields) == 3 and fields[0] == '#define'}


def test_the_four_bodies_are_proven():
    assert PROVEN == ['x100t-111', 'x70-110', 'xe2-411', 'xe2s-111', 'xt10-131']


# Known exceptions: the X20 builds SMOOTH SKIN from the shared graphics pool but its cached-memory
# facts (both cores' memory-protection settings at REC) are not yet read, so its STRONG pass runs uncached.
# The X100T 1.11's are read (target-facts/x100t-111.json).
UNPROVEN = ['x20-103']


def test_every_body_the_selection_builds_smooth_skin_for_is_proven():
    """SMOOTH SKIN's per-shot scratch is an effect-arena slice from this library. Uncached, the X-T10's first
    STRONG still reached the card about 10 s after capture, against 1 to 2 s for its neighbors (the X-E2S's pass
    takes 1.3 s cached), so a body whose effect arena comes from this library needs the facts whenever FujiMod's
    selection builds SMOOTH SKIN for it: every body unless its omitted mods or SMOOTH SKIN's unported bodies
    name it."""
    mods = HERE.parents[3]
    lib = mods / 'lib'
    selection = json.loads((mods / 'fujimod.json').read_text())
    unported = json.loads((mods / 'smooth-skin/mod.json').read_text()).get('unported', {})
    targets = sorted(path.stem for path in (mods / 'targets').glob('*.json'))
    pooled = [firmware for firmware in targets
              if any(adapter.startswith('effect-arena/')
                     and 'memory/exr2/runtime' in json.loads((lib / adapter / 'lib.json').read_text()).get('libs', ())
                     for adapter in mod_library_dependencies.wiring_for_target(mods, firmware).libs.get('effect-arena', ()))]
    building = sorted(firmware for firmware in pooled if firmware not in unported
                      and 'smooth-skin' not in selection['omitted'].get(firmware, {}).get('mods', ()))
    assert 'xt10-131' in building
    assert [firmware for firmware in building if firmware not in PROVEN] == UNPROVEN


@pytest.mark.parametrize('firmware', PROVEN)
def test_a_proven_body_gets_a_range_holding_the_pool(firmware, tmp_path):
    generator.generate(tmp_path, firmware)
    found = values(tmp_path)
    cached = found['RUNTIME_MEMORY_POOL_BASE'] & ~found['RUNTIME_MEMORY_UNCACHED_ALIAS']
    assert found['RUNTIME_MEMORY_CACHED_LOW'] <= cached
    assert cached + found['RUNTIME_MEMORY_POOL_BYTES'] <= found['RUNTIME_MEMORY_CACHED_HIGH']


def test_a_body_without_facts_stays_uncached(tmp_path):
    generator.generate(tmp_path, 'x30-103')
    assert values(tmp_path) == {'RUNTIME_MEMORY_UNCACHED_ALIAS': 0, 'RUNTIME_MEMORY_CACHED_LOW': 0,
                                'RUNTIME_MEMORY_CACHED_HIGH': 0}


def test_a_range_that_misses_the_pool_is_refused():
    facts = json.loads((HERE / 'target-facts/xe2s-111.json').read_text())['facts']
    generator.check(facts, 'xe2s-111')
    facts['runtime_memory_cached_high']['value'] = 0x03200000    # ends inside the pool's cached alias
    with pytest.raises(StockInputError, match='does not hold the graphics pool'):
        generator.check(facts, 'xe2s-111')
