"""The complete still-effects set must fit the cached still arena, so every pass runs.

A MIST FILTER setting alone requests 1,122,240 B (shared scratch 338,688 B plus its workspace) and
with CLARITY and LIGHT LEAKS the set requests 1,258,048 B. The cached arena was 1 MiB
(`XPP_STILL_CACHED_ARENA_BYTES`), so `FM_XppStillArena_reserve` refused the reservation and the chain
passed over every pass with scratch or a workspace before its `begin` — HALATION, MIST FILTER, CLARITY
and LIGHT LEAKS silently did nothing (`xpp_still_arena_failed` only). This is the regression for the
owner's report that the two effects were not working.

One boot, one native shot; the reservation, the pass counters and the successful statuses are checked.
"""
import json

import pytest

from decomp.tools import mod_ninja
from decomp.mods.film_grain.xpp.tests.effects_board import MODS, SPECS, available_reason, boot_camera, mod_word
from decomp.mods.film_grain.xpp.tests.test_film_effects_still import shoot
from tools.sd_boot import xpp_mods

REQUEST = mod_ninja.Request(tuple(str(MODS / name) for name in SPECS), target='xt20-211', mode='image')

SETTINGS = {
    'clarity': {'state': 'on', 'strength': 5},
    'color-chrome': {'effect': 'strong'},
    'halation': {'strength': 'ultra', 'color': 'red'},
    'mist': {'type': 'warm', 'grade': '1'},
    'light-leaks': {'leaks': 'high'},
    'film-borders': {'borders': 'on', 'style': 'thin'},
}
ARENA_LIMIT = 1 << 20


@pytest.mark.skipif(available_reason() is not None, reason='needs X-T20 inputs and toolchain')
@pytest.mark.ninja_build(REQUEST)
@pytest.mark.timeout(900, method='thread')
@pytest.mark.slow
def test_full_effects_set_fits_the_cached_arena(tmp_path_factory):
    build = mod_ninja.build(REQUEST)
    root = tmp_path_factory.mktemp('still-arena-capacity')
    xpp_mods.compose_card('xt20-211', build, root / 'card')
    camera = boot_camera(tmp_path_factory, 'still-arena-capacity',
                         ffboot=(root / 'card/ffboot.bin').read_bytes(),
                         card_files={'FUJIMOD/SETTINGS.JSN': json.dumps(SETTINGS).encode()})
    manifest = json.loads((build / 'manifest.json').read_text())
    camera.symbols.update({name: int(value, 16) for name, value in manifest['symbols'].items()})
    try:
        camera.run(600_000_000)
        # The light-leak plan is drawn from a per-shot seed by design; pin it so the shot is repeatable.
        if 'light_leaks_seed_override' in camera.symbols:
            camera.board.write_memory(camera.symbols['light_leaks_seed_override'], (0x12345678).to_bytes(4, 'little'))
        if 'xpp_effects_shuffle' in camera.symbols:
            camera.board.write_memory(camera.symbols['xpp_effects_shuffle'], bytes(9))
        data = shoot(camera, 'all-effects')
        assert data
        assert mod_word(camera, 'xpp_still_arena_failed') == 0
        assert mod_word(camera, 'xpp_still_arena_bytes') > ARENA_LIMIT
        for name in ('halation_shots', 'mist_shots', 'clarity_shots', 'light_leaks_shots'):
            assert mod_word(camera, name) == 1, name
        for name in ('halation_last_status', 'mist_last_status', 'clarity_last_status', 'light_leaks_last_status'):
            assert mod_word(camera, name) == 0, name
        assert mod_word(camera, 'halation_last_lit') > 0
        assert mod_word(camera, 'mist_last_lit') > 0
    finally:
        camera.board.close()
