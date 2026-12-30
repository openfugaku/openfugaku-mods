"""X-S10 3.11: LIGHT LEAKS in the photograph.

The camera starts with LEAKS STRONG and EXPIRED ON saved. EXPIRED marks every frame; one frame in six has no leak, so
the guide photographs until one has. Then a photograph with both OFF. The mod draws each photograph's look from a seed and keeps it: lib/light-leaks, built for the host, draws
the same look over the OFF photograph."""
from decomp.mods.lib.light_leaks.tests import light_leaks_host
from emulator.viewer.xs10_311 import focal_nav as nav
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.still_photos import Photographs, distance, packed, planes, saved, unpacked

LEAKS = ('FILM EFFECTS', 'LIGHT LEAKS')


@still_capture_inputs
@card_files(saved({'light-leaks': {'leaks': 'strong', 'expired': 'on'}}))
@walkthrough('Leak light into a photograph on the X-S10', role='test')
def leak_in_photograph(camera, guide):
    photographs = Photographs(camera, guide, nav)
    photographs.start('leaks')
    level, color, expired = (nav.mod_int(camera, 'light_leaks_' + name) for name in ('level', 'color', 'expired'))
    assert (level, expired) == (2, 1), (level, expired)
    for _ in range(4):
        on = planes(photographs.take('LEAKS STRONG, EXPIRED on', 'leaks'))
        assert nav.mod_int(camera, 'light_leaks_last_status') == 0
        if nav.mod_int(camera, 'light_leaks_last_blobs'):
            break
    seed, leaks = (nav.mod_int(camera, 'light_leaks_last_' + name) & 0xffffffff for name in ('seed', 'blobs'))
    guide.report['light_leaks'] = dict(seed=seed, leaks=leaks)
    assert leaks, 'no frame of this session has a leak'

    photographs.choose((LEAKS, 'LEAKS', 'OFF'), (LEAKS, 'EXPIRED', 'OFF'))
    off = planes(photographs.take('LIGHT LEAKS off'))
    engine = light_leaks_host.Engine(light_leaks_host.build())
    with guide.step('The photograph has the expired cast and its leaks'):
        expected, _, _ = engine.apply(packed(off), engine.plan(seed, level, color, expired))
        cast, _, _ = engine.apply(packed(off), engine.plan(seed, 0, color, expired))
        photographs.matches('LIGHT LEAKS', on, off, unpacked(expected), shown=3)
        assert distance(on, unpacked(expected)) < distance(on, unpacked(cast)), 'the leaks do not reach the photograph'
