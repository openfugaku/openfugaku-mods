"""Verify the bounded X-E2 JPEG identity against the native importer inputs."""
from copy import deepcopy
from importlib import import_module
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[4]
source_contract = import_module("decomp.mods.lib.exposure.exr2.added-photometry.jpeg_source_target")
pytestmark = pytest.mark.cpu_slots(1)


def test_xe2_jpeg_uses_checked_native_model_and_fields():
    policy, _ = source_contract.source_policy("xe2-411")
    assert (policy["make"], policy["model"]) == ("FUJIFILM", "X-E2")
    assert (policy["make_offset"], policy["model_offset"]) == (0x65, 0x85)
    assert (policy["make_capacity"], policy["model_capacity"]) == (32, 128)
    assert policy["own_model_qualified"]


@pytest.mark.parametrize(('firmware', 'model'), [
    ('x70-110', 'X70'), ('xe2s-111', 'X-E2S'), ('x30-103', 'X30'),
])
def test_existing_importer_uses_the_selected_camera_model(monkeypatch, firmware, model):
    def forbidden(*args, **kwargs):
        pytest.fail('Shared model binding must not require the X-E2 parser')
    monkeypatch.setattr(source_contract, 'StockInputs', forbidden)
    policy, _ = source_contract.source_policy(firmware)
    assert (policy['make'], policy['model']) == ('FUJIFILM', model)
    assert (policy['make_offset'], policy['model_offset']) == (0x65, 0x85)
    assert (policy['make_capacity'], policy['model_capacity']) == (32, 128)
    assert policy['policy'] == 'camera-model'
    assert policy['own_model_qualified'] is False


@pytest.mark.parametrize('name', tuple(source_contract.BODIES))
@pytest.mark.parametrize('mutation', ('hash', 'ranges'))
def test_complete_indexed_body_guard_refuses_stale_contract(monkeypatch, name, mutation):
    bodies = deepcopy(source_contract.BODIES)
    if mutation == 'hash':
        bodies[name]['body_sha256'] = '0' * 64
    else:
        bodies[name]['ranges'][0][0] += 4
    monkeypatch.setattr(source_contract, 'BODIES', bodies)
    with pytest.raises(source_contract.StockInputError, match='complete indexed body'):
        source_contract.source_policy('xe2-411')


@pytest.mark.parametrize('name', tuple(source_contract.WINDOWS))
def test_consumed_window_guard_refuses_stale_native_word_proof(monkeypatch, name):
    windows = deepcopy(source_contract.WINDOWS)
    windows[name]['sha256'] = '0' * 64
    monkeypatch.setattr(source_contract, 'WINDOWS', windows)
    with pytest.raises(source_contract.StockInputError, match='consumed window'):
        source_contract.source_policy('xe2-411')


def test_full_copy_table_hash_and_identity_row_geometry_fail_closed(monkeypatch):
    with monkeypatch.context() as patch:
        address, size, _ = source_contract.COPY_TABLE
        patch.setattr(source_contract, 'COPY_TABLE', (address, size, '0' * 64))
        with pytest.raises(source_contract.StockInputError, match='copy table'):
            source_contract.source_policy('xe2-411')
    rows = dict(source_contract.COPY_ROWS)
    rows[1] = (0x85, 0x51, 0x78, 4)
    monkeypatch.setattr(source_contract, 'COPY_ROWS', rows)
    with pytest.raises(source_contract.StockInputError, match='field roles'):
        source_contract.source_policy('xe2-411')


def test_selected_e2_firmware_identity_refuses_instead_of_using_legacy_policy(monkeypatch):
    monkeypatch.setattr(source_contract, 'E2_FIRMWARE_SHA256', '0' * 64)
    with pytest.raises(source_contract.StockInputError, match='firmware identity'):
        source_contract.source_policy('xe2-411')


def test_declared_missing_proof_input_is_not_silently_dropped(monkeypatch):
    original = source_contract.input_paths
    missing = ROOT / '.tools/HL-JPEG-MISSING-PROOF-INPUT'
    assert not missing.exists()
    monkeypatch.setattr(source_contract, 'input_paths', lambda firmware: (*original(firmware), missing))
    with pytest.raises(source_contract.StockInputError, match='declared input is missing'):
        source_contract.source_policy('xe2-411')


@pytest.mark.parametrize('mutation', ('missing', 'wrong-unit', 'missing-unit', 'wrong-address'))
def test_named_importer_role_requires_exact_overlay_and_address(monkeypatch, mutation):
    original = source_contract.StockInputs

    def stock_with_wrong_role(firmware):
        stock = original(firmware)
        # Copy the mapping and selected row; never mutate registry/shared inputs.
        rows = dict(stock.rows)
        name = 'playback_decode_exif_metadata'
        row = dict(rows[name])
        if mutation == 'missing':
            rows.pop(name)
        else:
            if mutation == 'wrong-unit':
                row['other_unit'] = 'overlay4a'
            elif mutation == 'missing-unit':
                row.pop('other_unit', None)
            else:
                row['other_address'] = hex(int(row['other_address'], 0) + 4)
            rows[name] = row
        stock.rows = rows
        return stock

    monkeypatch.setattr(source_contract, 'StockInputs', stock_with_wrong_role)
    with pytest.raises(source_contract.StockInputError, match='named role/unit differs'):
        source_contract.source_policy('xe2-411')
