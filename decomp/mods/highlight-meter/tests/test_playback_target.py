"""Positive target-field extraction and refusal of incompatible native getters."""
import importlib.util
from importlib import import_module
from pathlib import Path
from unittest.mock import patch

import pytest

PROVIDER = Path(__file__).resolve().parents[2]/'lib/exposure/exr2/added-photometry'
playback_target = import_module('decomp.mods.lib.exposure.exr2.added-photometry.playback_target')


@pytest.mark.parametrize('firmware,offset', [('x70-110', 0x194), ('xe2-411', 0x190), ('xe2s-111', 0x190)])
def test_field_comes_from_selected_native_getter(firmware, offset):
    stock = playback_target.selected_stock(firmware)
    result = playback_target.playback_field(stock)
    assert result['firmware'] == firmware
    assert result['offset'] == offset
    assert result['menu_session'] == stock.symbol('menu_session')
    assert result['getter'] == int(stock.rows[playback_target.GETTER]['other_address'], 0)
    assert len(result['body_sha256']) == 64


@pytest.mark.parametrize('change', ['flow', 'gate', 'pointer', 'load', 'extent'])
def test_incompatible_getter_cannot_emit_a_target_field(change):
    stock = playback_target.selected_stock('xe2-411')
    row = stock.rows[playback_target.GETTER]
    entry = int(row['other_address'], 0)
    original = playback_target.FirmwareImage(stock.firmware_id, unit=row['other_unit'])
    raw = bytearray(original.read(entry, 64))
    at = {'flow': 0x28, 'gate': 0xf, 'pointer': 0x18, 'load': 0x24}.get(change)
    if at is not None:
        raw[at] ^= 1

    class AlteredBody:
        arch = original.arch
        unit = original.unit
        entry = original.entry

        def function_ranges(self, address):
            return ((address, address + (60 if change == 'extent' else 64)),)

        def read(self, address, size):
            assert (address, size) == (entry, 64)
            return bytes(raw)

    with pytest.raises(playback_target.StockInputError):
        playback_target.verify(AlteredBody(), entry, stock.symbol('menu_session'))


def test_missing_selected_native_getter_never_uses_the_reference_body():
    stock = playback_target.StockInputs('xe2-411')
    with patch.dict(stock.rows):
        stock.rows.pop(playback_target.GETTER)
        with patch.object(playback_target, 'StockInputs', return_value=stock) as factory:
            with pytest.raises(playback_target.StockInputError, match='selected native getter'):
                playback_target.selected_stock('xe2-411')
        factory.assert_called_once_with('xe2-411')


def test_asset_plan_declares_each_selected_getter_input_once_and_keeps_catalog_only_explicit():
    from decomp.tools import mod_ninja
    spec = importlib.util.spec_from_file_location('hl_playback_input_plan', PROVIDER/'photometry_inputs.py')
    plan_module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(plan_module)
    for firmware in ('x70-110', 'xe2-411', 'xe2s-111'):
        target = mod_ninja.read(mod_ninja.TARGET_FILE.with_name(firmware + '.json'))
        inputs = plan_module.plan(target, ('highlight-meter',)).inputs
        for required in playback_target.input_paths(playback_target.selected_stock(firmware)):
            assert inputs.count(required) == 1, (firmware, required)
    target = mod_ninja.read(mod_ninja.TARGET_FILE.with_name('xt1-552.json'))
    with patch.object(plan_module.playback_target, 'selected_stock', side_effect=AssertionError):
        inputs = plan_module.plan(target, ('highlight-meter',)).inputs
    assert inputs.count(PROVIDER/'playback_target.py') == 1
