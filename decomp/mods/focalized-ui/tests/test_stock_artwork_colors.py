"""Captured stock conversion indicators carry the artwork catalog's paint colors.

The artwork catalog records the color words each stock status panel hands to a
kind 5 object. This check runs the emulator: it enables the digital
tele-converter and the wide conversion lens, captures the standard and INFO
shooting displays, and compares every captured conversion icon's three color
groups with the catalog's resolved paints.
"""
import json
from collections import defaultdict
from pathlib import Path

import pytest

from decomp.mods.lib.tests import modtest
from emulator.viewer.x70_110.walkthrough import X70Camera
from tools.walkthroughs.inventory import Inventory

from decomp.mods.focalized_ui.tests.test_osd_capture import (
    MODE_NAMES, OSDProbe, OSD_CAPTURE_PROBE, capture_mode, post_ui_callback, run_menu_input_boot)
from decomp.mods.focalized_ui.walkthroughs._osd_frame import INFO, STANDARD, capture_claimed


ARTWORK_PLACES = ('digital_teleconverter', 'wide_conversion_lens')
# 0x14 is the super-resolution zoom step: 1 selects the 35 mm digital
# tele-converter. 0x21 selects the wide conversion lens.
TELECONVERTER_SETTING = (0x14, 1)
LENS_CONVERSION_SETTING = (0x21, 1)


def catalog_paints():
    """Catalog colors and artwork IDs per place and display mode."""
    path = (Path(__file__).resolve().parents[4] /
            'fujimod/catalog/firmware/x70/1.10/stock-artwork-colors.generated.json')
    document = json.loads(path.read_text())
    places = {place['name']: place for place in document['places']}
    paints = defaultdict(list)
    artwork = {}
    for name in ARTWORK_PLACES:
        identifiers = set()
        for record in places[name]['records']:
            colors = record['colors']
            paints[(name, record['mode'], record['artwork_id'])].append(
                [colors['black'], colors['white'], colors['red']])
            identifiers.add(record['artwork_id'])
        artwork[name] = identifiers
    return paints, artwork


def captured_icons(capture, identifiers):
    return [obj for obj in capture['objects']
            if obj['kind'] == 5 and obj.get('artwork_id')
            and int(obj['artwork_id'], 16) in identifiers]


@pytest.mark.timeout(600)
def test_conversion_indicators_capture_catalog_colors(tmp_path):
    paints, artwork = catalog_paints()
    inventory = Inventory(modtest.runtime(OSD_CAPTURE_PROBE))
    assert inventory.manifest['target'] == 'x70-110'
    assert inventory.manifest['mode'] == 'runtime'
    camera = X70Camera(inventory, tmp_path / 'boot', catalog=inventory.camera_catalog)
    probe = None
    try:
        run_menu_input_boot(camera)
        post_ui_callback(camera, 'Focalized_osdCaptureProbeBegin')
        camera.wait_until(lambda: capture_claimed(camera),
                          'the OSD capture buffer to begin', seconds=5,
                          track_frames=False)
        from emulator.testbed.guest_calls import guest_call

        for setting, value in (TELECONVERTER_SETTING, LENS_CONVERSION_SETTING):
            guest_call(camera.board, camera.symbols['ui_apply_setting'], setting, value)
        for setting, value in (TELECONVERTER_SETTING, LENS_CONVERSION_SETTING):
            assert guest_call(camera.board, camera.symbols['overlay_setting_value_with_overrides'],
                              setting) == value

        probe = OSDProbe(camera)
        control = camera._key_control('back')
        captures = [capture_mode(camera, probe, mode, control)
                    for mode in (INFO, STANDARD)]
        assert {capture['mode'] for capture in captures} == {INFO, STANDARD}

        for capture in captures:
            mode_name = MODE_NAMES[capture['mode']]
            for name in ARTWORK_PLACES:
                objects = captured_icons(capture, artwork[name])
                assert objects, f'{name} is absent from the {mode_name} display'
                for obj in objects:
                    key = (name, mode_name, int(obj['artwork_id'], 16))
                    assert key in paints, (
                        f'{name} has no catalog record for {obj["artwork_id"]} in {mode_name}')
                    colors = obj['components_high_to_low']
                    assert colors in paints[key], (
                        f'{name} {obj["artwork_id"]} in {mode_name} carries {colors}, '
                        f'not {paints[key]}')
    finally:
        if probe is not None:
            probe.close()
