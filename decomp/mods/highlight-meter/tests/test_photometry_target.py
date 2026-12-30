"""Actual target data/managed producer contracts, without renderer admission."""
from hashlib import sha256
import importlib.util
from importlib import import_module
import json
from pathlib import Path
import struct
from unittest.mock import patch

import pytest

from decomp.tools import mod_ninja
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs, StockInputError

ROOT = Path(__file__).resolve().parents[4]
DIRECTORY = ROOT / 'decomp/mods/lib/exposure/exr2/added-photometry'

contract = import_module('decomp.mods.lib.exposure.exr2.added-photometry.photometry_target')


def module(name, file):
    spec = importlib.util.spec_from_file_location(name, DIRECTORY/file)
    result = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(result)
    return result


@pytest.mark.parametrize('firmware,code', [('x70-110',0x280), ('xe2-411',0x27d), ('xe2s-111',0x27d)])
def test_real_native_contracts_preserve_full_prefixes_slots_and_keys(firmware, code):
    stock = StockInputs(firmware)
    values, proof = contract.checked_tables(stock)
    assert proof['firmware_id'] == firmware and proof['setting'] == code
    assert proof['renderer_admission'] is False
    for name, (size, digest) in contract.PREFIXES.items():
        raw = stock.read(stock.symbol(name), size)
        assert sha256(raw).hexdigest() == digest
        assert struct.pack('<' + str(size//4) + 'I', *values[name]) == raw
    for role in proof['menus'].values():
        assert role['setting'] == code and role['keys'] == [0,1,2]
    for name, slot in proof['slots'].items():
        assert stock.word(slot['address']) == stock.symbol('ui_photometry_' + name)


def test_xe2_missing_renderer_does_not_replace_native_data_with_x70():
    generator = module('hl_photometry_test_generate', 'photometry_tables.py')
    native = StockInputs('xe2-411')
    # Remove only the renderer role from a real selected-target view. This
    # remains a refusal regression after that independent binding is restored.
    with patch.dict(native.rows):
        native.rows.pop('ov48b_draw_landscape_status_panel', None)
        def selected(firmware):
            return native if firmware == 'xe2-411' else StockInputs(firmware)
        with patch.object(generator, 'StockInputs', side_effect=selected):
            stock, _, code = generator.photometry_target('xe2-411')
        assert stock.firmware_id == 'xe2-411' and code == 0x27d
        assert 'ov48b_draw_landscape_status_panel' not in stock.rows
        contract.checked_tables(stock)


@pytest.mark.parametrize('name', list(contract.PREFIXES))
def test_changed_native_full_prefix_is_refused(name):
    stock = StockInputs('xe2-411'); read = stock.read; address = stock.symbol(name)
    def changed(at, size):
        raw = read(at, size)
        return bytes([raw[0]^1]) + raw[1:] if at == address else raw
    with patch.object(stock, 'read', side_effect=changed), pytest.raises(StockInputError, match='full prefix'):
        contract.checked_tables(stock)


@pytest.mark.parametrize('name', ['conversion', 'availability'])
def test_slot_must_point_at_the_same_checked_native_table(name):
    stock = StockInputs('xe2-411'); read = stock.read
    slot = stock.symbol('ui_photometry_' + name + '_slot')
    def changed(at, size):
        return struct.pack('<I', stock.symbol('ui_photometry_' + name)+4) if at == slot else read(at,size)
    with patch.object(stock, 'read', side_effect=changed), pytest.raises(StockInputError, match='slot points elsewhere'):
        contract.checked_tables(stock)


@pytest.mark.parametrize('mutation', ['enum', 'missing', 'truncated', 'native_key', 'sentinel', 'descriptor'])
def test_native_identity_or_choice_domain_mutants_refuse_without_fallback(mutation):
    stock = StockInputs('xe2-411'); read, symbol = stock.read, stock.symbol
    child = symbol('ui_photometry_children'); node = symbol('ui_photometry_picker_node')
    if mutation == 'enum':
        stock.__dict__['setting_names'] = {0x280:'UI_SETP_PHOTOMETRYMODE'}
    def symbols(name):
        if mutation == 'missing' and name == 'ui_photometry_conversion':
            raise StockInputError('Missing selected data role')
        return symbol(name)
    def changed(at,size):
        raw = read(at,size)
        if mutation == 'truncated' and at == symbol('ui_photometry_conversion'):
            return raw[:-4]
        if at == child and mutation in ('native_key','sentinel'):
            offset = 8 if mutation == 'native_key' else 24
            return raw[:offset] + struct.pack('<I',4) + raw[offset+4:]
        if mutation == 'descriptor' and at == node:
            return raw[:8] + struct.pack('<I',0x280) + raw[12:]
        return raw
    with patch.object(stock,'symbol',side_effect=symbols), patch.object(stock,'read',side_effect=changed), pytest.raises(StockInputError):
        contract.checked_tables(stock)


def test_asset_plan_uses_selected_main_inputs_and_normal_port_proof_closure():
    planner = module('hl_photometry_test_plan', 'photometry_inputs.py')
    for firmware in contract.TARGETS:
        target = json.loads((ROOT/'decomp/mods/targets'/f'{firmware}.json').read_text())
        plan = planner.plan(target, ('highlight-meter',))
        assert len(plan.inputs) == len(set(plan.inputs))
        assert set(contract.input_paths(firmware)) <= set(plan.inputs)
        assert DIRECTORY/'photometry_target.py' in plan.inputs
        if target.get('symbol_map'):
            from tools import firmware_registry as registry
            assert set(mod_ninja.port_inputs(target,registry)) <= set(plan.inputs)
    # An unrelated catalog contribution does not acquire new mapped-input requirements.
    assert contract.input_paths('xt10-101') == ()


def test_catalog_reference_identity_is_explicit_but_never_allowed_for_e2():
    stock = StockInputs('x70-110')
    assert contract.origin(stock, 'catalog-only-body') == dict(
        firmware_id='x70-110', setting=0x280, reference_fallback=True)
    for requested in ('xe2-411', 'xe2s-111'):
        with pytest.raises(StockInputError, match='cannot use reference fallback'):
            contract.origin(stock, requested)


@pytest.mark.parametrize('mutation', ['body','extent','state'])
def test_consumed_scalar_rejects_changed_full_body_extent_or_binding(mutation):
    stock=StockInputs('xe2-411');image=contract.FirmwareImage('xe2-411')
    read=image.read;ranges=image.function_ranges;symbol=stock.symbol
    if mutation=='body':
        image.read=lambda address,size: bytes(size)
    elif mutation=='extent':
        image.function_ranges=lambda entry: ((entry,entry+108),)
    else:
        stock.symbol=lambda name: symbol(name)+4 if name=='ui_input_settings' else symbol(name)
    with patch.object(contract,'FirmwareImage',return_value=image),pytest.raises(StockInputError):
        contract.checked_scalar(stock)


@pytest.mark.parametrize('offset', [0x14,0x68,0x0c])
def test_scalar_structure_rejects_even_a_rehashed_bad_field_or_bank(offset):
    from copy import deepcopy
    stock=StockInputs('xe2-411');image=contract.FirmwareImage('xe2-411')
    pin=contract.SCALAR_SETTERS['xe2-411'];entry=pin['entry']
    data=bytearray(image.read(entry,112));data[offset]^=4
    pins=deepcopy(contract.SCALAR_SETTERS)
    pins['xe2-411']['sha256']=sha256(data).hexdigest()
    original=image.read
    image.read=lambda address,size: bytes(data[address-entry:address-entry+size]) if entry<=address and address+size<=entry+112 else original(address,size)
    with patch.object(contract,'SCALAR_SETTERS',pins),patch.object(contract,'FirmwareImage',return_value=image),pytest.raises(StockInputError):
        contract.checked_scalar(stock)
