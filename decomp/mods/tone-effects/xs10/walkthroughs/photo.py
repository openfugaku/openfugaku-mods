"""X-S10 3.11: the TONE EFFECTS rows in the photograph.

The camera starts with all seven rows saved away from their first values: one photograph with them, and one after the
rows that switch an effect are OFF. lib/tone-effects, built for the host, draws the same over the OFF photograph. A
drawing with one row left at its first value differs more from the photograph than the drawing with every row, so each
row reached it."""
from decomp.mods.lib.tone_effects.tests import tone_host
from emulator.viewer.xs10_311 import focal_nav as nav
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.still_photos import Photographs, distance, packed, planes, saved, unpacked

SAVED = dict(vignette='strong', rolloff='strong', shadow='strong', shadow_hue='red', highlight='strong',
             highlight_hue='blue', balance=-2)
# The same in the drawing code's numbers.
SETTINGS = dict(vignette=3, rolloff=2, shadow=2, shadow_hue=0, highlight=2, highlight_hue=5, balance=-2)
FIRST = dict(vignette=0, rolloff=0, shadow=0, shadow_hue=4, highlight=0, highlight_hue=1, balance=0)
SWITCHES = ('VIGNETTE', 'HIGHLIGHT ROLLOFF', 'SHADOWS', 'HIGHLIGHTS')


def _drawn(engine, off, settings):
    height, width = off.shape[:2]
    drawn, tables = engine.prepare(settings, width=width, height=height)     # this port reads no aperture: 0
    assert drawn == 1, settings
    plane = packed(off)
    words = engine.rows(tables, plane.reshape(height, -1).view('<u4').copy())
    return unpacked(words.view('u1').reshape(plane.shape))


@still_capture_inputs
@card_files(saved({'tone-effects': SAVED}))
@walkthrough('Tone a photograph on the X-S10', role='test')
def tone_in_photograph(camera, guide):
    photographs = Photographs(camera, guide, nav)
    photographs.start('tone')
    on = planes(photographs.take('TONE EFFECTS on', 'tone'))
    assert nav.mod_int(camera, 'tone_effects_last_status') == 0
    photographs.choose(*(((), row, 'OFF') for row in SWITCHES))
    off = planes(photographs.take('TONE EFFECTS off'))
    engine = tone_host.Engine()
    try:
        with guide.step('Every row of the page is in the photograph'):
            expected = _drawn(engine, off, SETTINGS)
            photographs.matches('TONE EFFECTS', on, off, expected, shown=5)
            nearest = distance(on, expected)
            without = {row: round(distance(on, _drawn(engine, off, {**SETTINGS, row: FIRST[row]})), 3) for row in FIRST}
            guide.report['tone_effects'] = dict(every_row=round(nearest, 3), without=without)
            print('TONE EFFECTS', guide.report['tone_effects'], flush=True)
            assert all(value > nearest for value in without.values()), ('a row does not reach the photograph', without)
    finally:
        engine.close()
