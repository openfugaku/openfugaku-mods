"""Independent firmware-derived prefix baseline; other USB fixtures stay intact."""
from copy import deepcopy
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import usb_transport
from tools.walkthroughs.target import firmware_id
from tools.bringup.fixed_backup_bank import FIXTURE, FIRMWARE_SHA256, PREFIX_SHA256
from .debugging import _option, _persistent, _disconnect, _choose, _cfg, _power
from ._xe2_persistence import persistence_trace, _supported, _cold_report


def _fixed_bank(function):
    usb_transport(function)
    function.walkthrough_board_profile = dict(function.walkthrough_board_profile,
                                               configuration_storage=FIXTURE)
    return function


def _baseline(camera, guide):
    provenance, = [row for row in camera.boot_run['external_inputs'] if row.get('kind') == FIXTURE]
    assert provenance['firmware_sha256'] == FIRMWARE_SHA256
    assert provenance['source_window']['sha256'] == PREFIX_SHA256
    assert provenance['reference_sections'] == {}
    signature = bytes(camera.configuration_byte(offset) for offset in (0x202, 0x203)).hex()
    guide.report['usb_fixed_backup_bank_baseline'] = dict(provenance, ram_signature_hex=signature)
    assert signature == '55aa'


def _retained(camera, guide, index):
    _baseline(camera, guide)
    try:
        _persistent(camera, guide, index)
    finally:
        result = _cold_report(guide)
        guide.report['usb_fixed_backup_bank_reload'] = result
    assert result['trace_available'] and not result['errors']
    loaded, = result['initial_bank_loaded']
    assert loaded['ram_signature_hex'] == '55aa'
    assert loaded['ram_f7_hex'] == bytes((index,)).hex()
    assert result['invalid_bank_clear_hits'] == 0
    assert result['fixed_backup_loaded_hits'] == 0
    assert result['defaults_entry_hits'] == 0
    if index == 1:
        # Passive proof follows this camera through checkpoint/resume. A child
        # cannot start from the generated F7=0 baseline and claim an OFF save.
        camera._usb_fixed_backup_enabled_reload = deepcopy(result)


def _off_before_normal_usb(camera, guide):
    prerequisite = 'usb-debug/fixed_backup_bank/enabled_persistent_fixed_backup_bank'
    assert any(row['walkthrough'] == prerequisite and row['passed']
               for row in guide.report.get('prerequisites', []))
    source = deepcopy(getattr(camera, '_usb_fixed_backup_enabled_reload', None))
    assert source and source['trace_available'] and not source['errors']
    loaded, = source['initial_bank_loaded']
    assert loaded['ram_f7_hex'] == '01' and loaded['ram_signature_hex'] == '55aa'
    assert all(source[name] == 0 for name in ('invalid_bank_clear_hits',
        'fixed_backup_loaded_hits', 'defaults_entry_hits'))
    assert _cfg(camera) == 1
    assert bytes(camera.configuration_byte(offset) for offset in (0x202, 0x203)) == b'\x55\xaa'
    guide.report['usb_off_persistence_source'] = dict(prerequisite=prerequisite,
        proven_enabled_reload=source, observed_ram_f7_hex='01', observed_ram_signature_hex='55aa')
    _disconnect(camera, guide)
    assert not _power(camera).usb_connected
    with persistence_trace(camera, guide, 'apply'):
        _choose(camera, guide, 0)
        camera.return_to_shooting()
        assert _cfg(camera) == 0
    # Existing cold retention and enumeration checks run only after OFF saved
    # with the cable absent; the normal-USB detach case stays separate.
    _retained(camera, guide, 0)


if _supported(firmware_id()):
    @_fixed_bank
    @walkthrough('Enable USB debugging with the firmware fixed-backup bank', role='test', feature='usb_debugging')
    def enabled_fixed_backup_bank(camera, guide):
        _baseline(camera, guide)
        _option(camera, guide, 1)

    @_fixed_bank
    @walkthrough('Disable USB debugging with the firmware fixed-backup bank', role='test', feature='usb_debugging')
    def disabled_fixed_backup_bank(camera, guide):
        _baseline(camera, guide)
        _option(camera, guide, 0)

    @_fixed_bank
    @walkthrough('Retain enabled USB with the firmware fixed-backup bank', start_from=enabled_fixed_backup_bank,
                 role='test', feature='usb_debugging')
    def enabled_persistent_fixed_backup_bank(camera, guide):
        _retained(camera, guide, 1)

    @_fixed_bank
    @walkthrough('Retain normal USB with the firmware fixed-backup bank', start_from=disabled_fixed_backup_bank,
                 role='test', feature='usb_debugging')
    def disabled_persistent_fixed_backup_bank(camera, guide):
        _retained(camera, guide, 0)


    @_fixed_bank
    @walkthrough('Save OFF from retained enabled NAND before connecting normal USB after cold boot',
                 start_from=enabled_persistent_fixed_backup_bank, role='test', feature='usb_debugging')
    def off_persistent_before_normal_usb(camera, guide):
        _off_before_normal_usb(camera, guide)
