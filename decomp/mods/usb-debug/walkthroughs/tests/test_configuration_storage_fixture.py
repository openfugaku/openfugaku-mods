"""Host construction and failure-preservation checks; no firmware execution."""
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import AsyncMock, patch

import pytest

from emulator.viewer.native_menu import NativeMenuCamera, _configuration_storage_profile
from tools.bringup.emulator_target import ExecutionRecipe
from tools.bringup.strict_rec import construct


def test_explicit_bank_composes_with_usb_without_mutating_prerequisite_profile():
    original = dict(transport='usb', configuration_storage='complete-settings-bank')
    transport, bank = _configuration_storage_profile(original)
    assert transport == {'transport': 'usb'} and bank == 'complete-settings-bank'
    assert original == dict(transport='usb', configuration_storage='complete-settings-bank')
    assert _configuration_storage_profile({'transport': 'usb'}) == ({'transport': 'usb'}, None)
    assert _configuration_storage_profile(None) == (None, None)


@pytest.mark.parametrize('profile', [
    {}, {'configuration_storage': None}, {'configuration_storage': 'settings'},
    {'configuration_storage': 'captured'}, {'transport': 'usb', 'storage_profile': 'settings'},
])
def test_unchecked_storage_inputs_refuse(profile):
    with pytest.raises(ValueError):
        _configuration_storage_profile(profile)


@pytest.mark.parametrize('selection', ['settings', 'captured', False])
def test_strict_boot_refuses_unknown_fixture_before_constructing_devices(selection):
    with patch('emulator.browser_factory.make_board') as make:
        with pytest.raises(ValueError, match='Unknown configuration storage'):
            construct({}, {}, {}, configuration_storage=selection)
        make.assert_not_called()


def test_complete_bank_refuses_retained_first_start_media_before_reading_it():
    with patch('emulator.browser_factory.make_board') as make:
        with pytest.raises(ValueError, match='retained first-start'):
            construct({}, {}, {}, configuration_storage='complete-settings-bank',
                      first_start_media='/not-opened')
        make.assert_not_called()


@pytest.mark.parametrize('selection,sections,expected,source', [
    (None, {}, 'profile', None),
    (None, {'configuration': b'captured-zstd'}, 'settings', None),
    ('complete-settings-bank', {}, 'settings', 'verified-update-stock-defaults'),
    ('complete-settings-bank', {'configuration': b'captured-zstd'}, 'settings', 'captured-reference-sections'),
])
def test_constructor_preserves_auto_selection_and_records_actual_bank_origin(selection, sections, expected, source):
    made = {}
    observed = []
    def make_board(**options):
        made.update(options)
        board = SimpleNamespace(instructions=0, virtual_ticks=0,
            _factory_options=dict(options, clock_seconds_2000=0))
        return board
    recipe = ExecutionRecipe('preset', 1, 'body-100', ())
    layout = dict(bank={'first_block': 931}, defaults={'sha256': 'd'*64},
                  source={'sha256': 's'*64})
    with patch('tools.bringup.emulator_target.RECIPES', {'body-100': recipe}), \
         patch('tools.bringup.strict_rec.option_preset', return_value={}), \
         patch('emulator.boards.boot_profile.resolve_boot', return_value=SimpleNamespace(board={})), \
         patch('emulator.browser_factory.make_board', side_effect=make_board), \
         patch('tools.emulator.prepare.persistent.reference_camera', return_value=sections), \
         patch('emulator.boards.browser_media._layout', return_value=layout):
        run = {}
        construct(dict(firmware_id='body-100', firmware_sha256='f'*64),
            dict(ui_readiness={}), run, configuration_storage=selection,
            cold_observer=lambda board: observed.append((board.instructions, made['storage_profile'])))
    assert made['storage_profile'] == expected
    assert observed == [(0, expected)]
    inputs = [row for row in run['external_inputs'] if row['kind'] == 'complete-settings-bank']
    if source is None:
        assert inputs == []
    else:
        provenance, = inputs
        assert provenance['bank_source'] == source
        assert provenance['firmware_sha256'] == 'f'*64
        assert provenance['source'] == layout['source']
        assert set(provenance['reference_sections']) == set(sections)


def test_cold_boot_forwards_the_same_explicit_selection_and_retention_callback():
    camera = NativeMenuCamera.__new__(NativeMenuCamera)
    camera.symbols = {}
    camera.document = {'firmware_id': 'body-100'}
    camera.plan = {}
    camera.inventory = SimpleNamespace(manifest={'mode': 'image'}, build=Path('prepared'))
    camera.catalog = SimpleNamespace(data={'boot': {'image': {'budget': 100}}})
    camera._boot_selection = dict(transport_profile_id='usb', option_overlay_id=None,
                                 configuration_storage='complete-settings-bank')
    retained = lambda board: None
    board = SimpleNamespace(quantum=1000)
    with patch('tools.bringup.strict_rec.boot', new=AsyncMock(return_value=board)) as boot:
        result, _ = camera._boot_native_board(cold_observer=retained)
    assert result is board
    assert boot.call_args.kwargs['configuration_storage'] == 'complete-settings-bank'
    assert boot.call_args.kwargs['transport_profile_id'] == 'usb'
    assert boot.call_args.kwargs['cold_observer'] is retained


def test_budget_failure_retains_passive_final_boot_state_before_rethrow():
    import asyncio
    from tools.bringup.strict_rec import boot
    board = SimpleNamespace(instructions=0, virtual_ticks=0, failure=None,
        execution_boundary=lambda: ((0x1234,), ('waiting',)))
    final = dict(ui_mode=3, system_mode=1, pending_mode=2,
                 readiness=dict(pending=True))
    def advance(current, budget, *, on_progress, stop_when):
        current.instructions = budget
        current.virtual_ticks = 987
        on_progress(current)
    run = {}
    with patch('tools.bringup.strict_rec.construct', return_value=board), \
         patch('tools.bringup.emulator_target.advance', side_effect=advance), \
         patch('tools.bringup.strict_rec.state', return_value=final):
        with pytest.raises(RuntimeError, match='exhausted its instruction budget'):
            asyncio.run(boot({}, {}, run, instruction_limit=100))
    failure = run['boot_failure']
    assert failure['state'] == final
    assert failure['instructions'] == 100 and failure['virtual_ticks'] == 987
    assert failure['execution_boundary'] == ((0x1234,), ('waiting',))
    assert board.instructions == 100 and board.virtual_ticks == 987


def test_observation_error_does_not_mask_original_boot_exception():
    import asyncio
    from tools.bringup.strict_rec import boot
    original = RuntimeError('original device failure')
    board = SimpleNamespace(instructions=11, virtual_ticks=22, failure={'device': 'unsupported'},
        execution_boundary=lambda: (0x1234,))
    run = {}
    with patch('tools.bringup.strict_rec.construct', return_value=board), \
         patch('tools.bringup.emulator_target.advance', side_effect=original), \
         patch('tools.bringup.strict_rec.state', side_effect=ValueError('state unavailable')):
        with pytest.raises(RuntimeError) as caught:
            asyncio.run(boot({}, {}, run))
    assert caught.value is original
    assert run['boot_failure']['failure'] == {'device': 'unsupported'}
    assert run['boot_failure']['observation_errors']['state'] == 'ValueError: state unavailable'
    assert run['boot_failure']['execution_boundary'] == (0x1234,)


@pytest.mark.parametrize('unwritable', [False, True])
def test_native_setup_writes_run_receipt_without_replacing_boot_exception(tmp_path, unwritable):
    import json
    camera = NativeMenuCamera.__new__(NativeMenuCamera)
    camera.symbols = {}
    camera.document = {}
    camera.plan = {}
    camera.inventory = SimpleNamespace(manifest={'mode': 'stock'})
    camera.catalog = SimpleNamespace(data={'boot': {'image': {'budget': 100}}})
    camera._boot_selection = {}
    camera.output = tmp_path / 'guide'
    if unwritable:
        camera.output.write_text('existing file')
    original = RuntimeError('first boot failure')
    async def fail(document, plan, run, **kwargs):
        run['input_path'] = Path('checked-input.json')
        run['boot_failure'] = dict(state={'ui_mode': 5}, instructions=100)
        raise original
    with patch('tools.bringup.strict_rec.boot', side_effect=fail):
        with pytest.raises(RuntimeError) as caught:
            camera._boot_native_board()
    assert caught.value is original
    if unwritable:
        assert any('receipt could not be written' in note for note in original.__notes__)
    else:
        receipt = json.loads((camera.output / 'boot-failure.json').read_text())
        assert receipt['boot_failure']['state'] == {'ui_mode': 5}
        assert receipt['boot_failure']['instructions'] == 100
        assert receipt['input_path'] == 'checked-input.json'
