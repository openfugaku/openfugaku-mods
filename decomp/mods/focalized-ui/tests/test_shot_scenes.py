"""The scenes Focalized UI treats as the shooting display through a shot."""
import json
import re

import pytest

from decomp.mods.focalized_ui.gen_stock_screen import catalog_directory, shot_ranges

BODIES = ('x70-110', 'xe2-411', 'xe2s-111', 'x100t-111', 'x30-103', 'xt10-131')
SHOT = ('RECMODE', 'RECS1START', 'FOCUSLOCK', 'FOCUSLOCK_RECMODE_INFO', 'SELFTIMER', 'CAFCONTINUOUS', 'POSTVIEW',
        'RECSECPREV', 'CONTSAVE', 'BULB_COUNTUP', 'BULB_COUNTDOWN', 'S2SHADESTART', 'OSDOFF_NOERR')
STOCKS = ('MOVIEREC', 'MOVIERECSTART', 'PANORAMAREC', 'RECS1START_PANORAMA', 'MULTIFRAMESTART', 'RECMENU',
          'RECQMENU', 'PLAYSTART', 'SETUP', 'LCDOFF')
# Every kind of scene the list takes: a name of the shot, the display it is on
# and what it shows with it. Anything else a firmware names is stock's.
TAKEN = re.compile(r'(RECSTART|RECMODE)(_SRAUTO|_BOKECONTROL|_SP|_SPFIREWORKS|_MULTIEXP)?(_OSDOFF)?(_LCD_H|_[EO]VF_[HV])?'
                   r'|(RECSTART|RECMODE|RECS1START_RECMODE|FOCUSLOCK_RECMODE)_INFO'
                   r'|(RECS1START|FOCUSLOCK|CAFCONTINUOUS|POSTVIEW|CONTPOSTVIEW|RECSECPREV|CONTSAVE|BULB_COUNTUP'
                   r'|BULB_COUNTDOWN)(_[EO]VF_[HV])?'
                   r'|SELFTIMER|INTERVAL_REC|S2SHADESTART|OSDOFF|OSDOFF_NOERR|OSDOFF_NOERR_REPLY')


@pytest.mark.parametrize('firmware', BODIES)
def test_shot_scenes(firmware):
    path = catalog_directory(firmware) / 'ui-scene-names.generated.json'
    scenes = json.loads(path.read_text())['ui_scene_names']
    ranges = shot_ranges(firmware, scenes)

    def shot(name):
        number = scenes['UILIB_SUB_SCR_' + name]
        return any(first <= number <= last for first, last in ranges)

    assert [name for name in SHOT if not shot(name)] == []
    assert [name for name in STOCKS if shot(name)] == []
    names = [name.removeprefix('UILIB_SUB_SCR_') for name in scenes if name.startswith('UILIB_SUB_SCR_')]
    assert [name for name in names if shot(name) and not TAKEN.fullmatch(name)] == []
    # Each range costs four bytes and a comparison on every stock frame.
    assert len(ranges) <= 16
