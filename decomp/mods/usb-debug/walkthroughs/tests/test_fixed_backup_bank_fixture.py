"""Checked real initial-media construction and routing; no guest execution."""
from copy import deepcopy
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

import pytest

from tools.bringup import fixed_backup_bank as fixed
from tools.bringup.strict_rec import construct
from emulator.viewer.native_menu import _configuration_storage_profile


@pytest.fixture(scope='module')
def inputs():
    from tools.emulator.prepare.firmware_profile import resolve
    from emulator.boards.browser_media import _layout
    document = dict(firmware_id=fixed.FIRMWARE, firmware_sha256=fixed.FIRMWARE_SHA256)
    return document, resolve(fixed.FIRMWARE), _layout(fixed.FIRMWARE)


def test_real_medium_prefix_replacement_preserves_profile_tags_and_retained_media(inputs):
    document, profile, layout = inputs
    run, observed = {}, []
    board = construct(document, dict(ui_readiness={}), run,
        configuration_storage=fixed.FIXTURE,
        cold_observer=lambda b: observed.append((b.instructions, b.virtual_ticks,
            bytes(b.nand.medium().read(fixed.DESTINATION + 0x9811, 1)))))
    try:
        medium = board.nand.medium()
        assert observed == [(0, 0, b'\x65')]
        assert bytes(medium.read(fixed.DESTINATION, fixed.PREFIX_BYTES)) == fixed.prepare(document, profile, layout, {}).prefix
        provenance, = [row for row in run['external_inputs'] if row['kind'] == fixed.FIXTURE]
        assert provenance['reference_sections'] == {}
        assert provenance['profile_source'] == 'verified-update-generated-profile-records'
        # Independently construct the unchanged table baseline, then compare all
        # bytes outside the replaced prefix and all managed OOB rows.
        baseline = construct(document, dict(ui_readiness={}), {}, configuration_storage='complete-settings-bank')
        try:
            original = baseline.nand.medium()
            assert fixed._hash(original.read(fixed.DESTINATION, fixed.PREFIX_BYTES)) == fixed.EXPECTED_SHA256
            for window in provenance['preserved_windows']:
                offset, size = window['offset'], window['bytes']
                assert bytes(original.read(offset, size)) == bytes(medium.read(offset, size))
            for row in provenance['preserved_spare_rows']:
                assert bytes(original.spare(row)) == bytes(medium.spare(row))
            # The cold observer runs after fixture installation and can import
            # retained media unchanged. Model an existing external input with F7=1.
            old = medium.replace_input(fixed.DESTINATION + 0xf7, b'\0', b'\1')
            baseline.nand.retain(old)
            image = bytes(baseline.nand.medium().to_bytes())
            cold = construct(document, dict(ui_readiness={}), {},
                configuration_storage=fixed.FIXTURE, cold_observer=lambda b: b.nand.restore(image))
            try:
                assert bytes(cold.nand.medium().read(fixed.DESTINATION + 0xf7, 1)) == b'\1'
                assert cold.instructions == 0 and cold.virtual_ticks == 0
            finally:
                cold.close()
        finally:
            baseline.close()
    finally:
        board.close()


@pytest.mark.parametrize('change,error', [
    ('firmware', 'exact checked'), ('layout', 'layout differs'),
    ('prefix', 'prefix differs'), ('requested', 'requested bank settings'),
])
def test_bad_source_inputs_refuse_before_device_construction(inputs, change, error):
    document, profile, layout = inputs
    document, layout, requested = dict(document), deepcopy(layout), {}
    if change == 'firmware':
        document['firmware_sha256'] = '0'*64
    elif change == 'layout':
        layout['bank']['first_block'] += 1
    elif change == 'prefix':
        corrupted = bytearray(profile.flash_storage)
        corrupted[fixed.FLASH_OFFSET] ^= 1
        profile = SimpleNamespace(firmware_id=profile.firmware_id, firmware=profile.firmware,
                                  flash_storage=bytes(corrupted))
    else:
        requested['debug'] = 'on'
    with pytest.raises(ValueError, match=error):
        fixed.prepare(document, profile, layout, requested)


def test_wrong_dat_identity_is_refused(inputs):
    with patch('tools.firmware_registry.file_sha256', return_value='0'*64):
        with pytest.raises(ValueError, match='update source differs'):
            fixed.prepare(*inputs, {})


@pytest.mark.parametrize('instructions,ticks', [(1, 0), (0, 1)])
def test_execution_boundary_refuses_before_touching_medium(inputs, instructions, ticks):
    prepared = fixed.prepare(*inputs, {})
    board = SimpleNamespace(instructions=instructions, virtual_ticks=ticks)
    with pytest.raises(ValueError, match='strict zero'):
        prepared.install(board)


def test_stale_expected_bank_refuses_without_retaining_anything(inputs):
    prepared = fixed.prepare(*inputs, {})
    from unittest.mock import Mock
    nand = Mock()
    nand.medium.return_value.read.return_value = b'\xff' * fixed.PREFIX_BYTES
    board = SimpleNamespace(instructions=0, virtual_ticks=0, nand=nand, _factory_options={})
    with pytest.raises(ValueError, match='generated prefix differs'):
        prepared.install(board)
    nand.retain.assert_not_called()
    nand.medium.return_value.replace_input.assert_not_called()


def test_fixture_composes_and_refuses_retained_first_start_before_construction():
    source = dict(transport='usb', configuration_storage=fixed.FIXTURE)
    assert _configuration_storage_profile(source) == ({'transport': 'usb'}, fixed.FIXTURE)
    assert source['configuration_storage'] == fixed.FIXTURE
    with patch('emulator.browser_factory.make_board') as make:
        with pytest.raises(ValueError, match='retained first-start'):
            construct({}, {}, {}, configuration_storage=fixed.FIXTURE, first_start_media='unopened')
        make.assert_not_called()


def test_case_support_and_preservation_of_first_usb_failure():
    from fujimod.walkthroughs import discover
    from tools.walkthroughs.target import selected
    import sys
    source = Path(__file__).parents[1] / 'fixed_backup_bank.py'
    with selected('x70-110', []):
        assert discover(source) == []
    with selected('xe2-411', []):
        guides = discover(source)
    assert len(guides) == 5
    module = sys.modules[guides[0].function.__module__]
    guide = SimpleNamespace(report={})
    with patch.object(module, '_baseline'), patch.object(module, '_persistent', side_effect=AssertionError('cable removal')):
        with pytest.raises(AssertionError, match='cable removal'):
            module._retained(object(), guide, 0)
    assert guide.report['usb_fixed_backup_bank_reload']['trace_available'] is False


def test_baseline_accepts_transport_inputs_without_a_kind():
    from fujimod.walkthroughs import discover
    from tools.walkthroughs.target import selected
    import sys
    source = Path(__file__).parents[1] / 'fixed_backup_bank.py'
    with selected('xe2-411', []):
        guides = discover(source)
    module = sys.modules[guides[0].function.__module__]
    provenance = dict(kind=fixed.FIXTURE, firmware_sha256=fixed.FIRMWARE_SHA256,
                      source_window={'sha256': fixed.PREFIX_SHA256}, reference_sections={})
    camera = SimpleNamespace(boot_run={'external_inputs': [provenance, {'usb_connected': False}]},
                             configuration_byte=lambda offset: {0x202: 0x55, 0x203: 0xaa}[offset])
    guide = SimpleNamespace(report={})
    module._baseline(camera, guide)
    assert guide.report['usb_fixed_backup_bank_baseline']['ram_signature_hex'] == '55aa'


def _off_case_module():
    from fujimod.walkthroughs import discover
    from tools.walkthroughs.target import selected
    import sys
    with selected('xe2-411', []):
        guides = discover(Path(__file__).parents[1] / 'fixed_backup_bank.py')
    case, = [row for row in guides if row.function.__name__ == 'off_persistent_before_normal_usb']
    assert case.function.walkthrough_start_from.__name__ == 'enabled_persistent_fixed_backup_bank'
    return sys.modules[case.function.__module__]


def _enabled_proof():
    return dict(trace_available=True, errors=[], initial_bank_loaded=[dict(ram_f7_hex='01',
        ram_signature_hex='55aa')], invalid_bank_clear_hits=0, fixed_backup_loaded_hits=0, defaults_entry_hits=0)


@pytest.mark.parametrize('bad_source', ['missing', 'zero', 'fallback', 'prerequisite'])
def test_off_case_refuses_unproven_or_default_zero_source(bad_source):
    module = _off_case_module()
    proof = _enabled_proof()
    if bad_source == 'zero':
        proof['initial_bank_loaded'][0]['ram_f7_hex'] = '00'
    if bad_source == 'fallback':
        proof['fixed_backup_loaded_hits'] = 1
    camera = SimpleNamespace(_usb_fixed_backup_enabled_reload=None if bad_source == 'missing' else proof)
    guide = SimpleNamespace(report={'prerequisites': [] if bad_source == 'prerequisite' else
        [dict(walkthrough='usb-debug/fixed_backup_bank/enabled_persistent_fixed_backup_bank', passed=True)]})
    with patch.object(module, '_disconnect') as disconnect:
        with pytest.raises(AssertionError):
            module._off_before_normal_usb(camera, guide)
        disconnect.assert_not_called()


def test_off_case_saves_disconnected_before_reusing_cold_and_enumeration_checks():
    from contextlib import nullcontext
    module = _off_case_module()
    values = {'f7': 1, 'connected': True}
    calls = []
    camera = SimpleNamespace(_usb_fixed_backup_enabled_reload=_enabled_proof(),
        configuration_byte=lambda offset: {0x202: 0x55, 0x203: 0xaa}[offset],
        return_to_shooting=lambda: calls.append('shooting'))
    guide = SimpleNamespace(report={'prerequisites': [dict(
        walkthrough='usb-debug/fixed_backup_bank/enabled_persistent_fixed_backup_bank', passed=True)]})
    def disconnect(*args):
        calls.append('disconnect-debug'); values['connected'] = False
    def choose(*args):
        assert not values['connected']
        calls.append('choose-off'); values['f7'] = 0
    def retained(*args):
        assert not values['connected'] and values['f7'] == 0
        calls.append('cold-and-normal-enumeration')
    with patch.object(module, '_cfg', side_effect=lambda _: values['f7']), \
         patch.object(module, '_power', side_effect=lambda _: SimpleNamespace(usb_connected=values['connected'])), \
         patch.object(module, '_disconnect', side_effect=disconnect), \
         patch.object(module, '_choose', side_effect=choose), \
         patch.object(module, '_retained', side_effect=retained), \
         patch.object(module, 'persistence_trace', return_value=nullcontext()):
        module._off_before_normal_usb(camera, guide)
    assert calls == ['disconnect-debug', 'choose-off', 'shooting', 'cold-and-normal-enumeration']
    assert guide.report['usb_off_persistence_source']['proven_enabled_reload']['initial_bank_loaded'][0]['ram_f7_hex'] == '01'
