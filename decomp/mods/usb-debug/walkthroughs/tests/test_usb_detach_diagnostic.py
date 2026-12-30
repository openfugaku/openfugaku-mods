"""Passive cable-edge receipts preserve device state and the first failure."""
from contextlib import nullcontext
from copy import deepcopy
import json
from pathlib import Path
import sys
from types import SimpleNamespace
from unittest.mock import patch

import pytest
from tools.bringup.fixed_backup_bank import FIRMWARE_SHA256


def _module():
    from fujimod.walkthroughs import discover
    from tools.walkthroughs.target import selected
    with selected('xe2-411', []):
        guides = discover(Path(__file__).parents[1] / 'debugging.py')
    return sys.modules[guides[0].function.__module__]


def _camera(module, *, broken_observation=False):
    level, calls = {'connected': True}, []
    power = type('PowerInputs', (), {})()
    power.usb_connected = True
    registers = [1] * 2048
    states = {
        'usb-controller': [dict(cable=True, startup=dict(registers={'4294267140': 3},
            configured=True, writes=[{'event': n} for n in range(100)]), endpoints={'scratch': [99] * 10000})],
        'exr2-interrupt-controller': [dict(registers=dict(pending=[1], active=[84]))],
        'i2c-controller': [dict(cable=True, due={}, engine=dict(channel='Secondary', busy=False,
            profile='DeclaredSecondary', parts=dict(secondary_usb_connected=True, pwic_registers={'97': 16})))],
    }
    def device_states(kind):
        calls.append(('inspect', kind))
        if broken_observation:
            raise RuntimeError('inspection unavailable')
        value = deepcopy(states[kind])
        for row in value:
            if 'cable' in row:
                row['cable'] = level['connected']
        return json.dumps(value)
    def cable(name, connected):
        assert name == 'usb_cable'
        calls.append(('input', connected))
        level['connected'] = connected
    native = SimpleNamespace(device_states=device_states, input_level=cable)
    board = SimpleNamespace(native=native, _native=native, devices=[power],
        instructions=123, virtual_ticks=456, failure=None,
        execution_boundary=lambda: ((0x1234,),), record=lambda *args, **kwargs: None)
    camera = SimpleNamespace(board=board, document={'firmware_sha256': FIRMWARE_SHA256},
        catalog=SimpleNamespace(firmware_id='xe2-411', modes={'record': 3},
            data={'observation': {'system_mode': 16}}),
        session=SimpleNamespace(sample=lambda _: {'ui': {'mode': 7}}), word=lambda address: 1,
        _input=lambda: nullcontext(), _seconds=lambda: 0)
    guide = SimpleNamespace(report={}, step=lambda title: nullcontext(), input=lambda *args: 0)
    port = SimpleNamespace(status=lambda: dict(connected=level['connected'], endpoint=dict(
        registers=registers, wiring={'irq': {'Core': {'core': 0, 'line': 84}}}, active_dma=False)))
    return camera, guide, calls, port, states


@pytest.mark.parametrize('broken_observation', [False, True])
def test_original_detach_error_survives_and_edge_receipts_are_passive(broken_observation):
    module = _module()
    camera, guide, calls, port, states = _camera(module, broken_observation=broken_observation)
    before = deepcopy(states)
    original = AssertionError('Stock UI did not return to REC after cable removal')
    with patch.object(module, '_wait', side_effect=original), \
         patch('fujimod.emulator.usb.EndpointPort', return_value=port):
        with pytest.raises(AssertionError) as caught:
            module._disconnect(camera, guide)
    assert caught.value is original
    assert camera.board.instructions == 123 and camera.board.virtual_ticks == 456
    assert calls.count(('input', False)) == 1 and ('input', True) not in calls
    assert states == before
    receipt, = guide.report['usb_detach_diagnostics']
    assert [row['role'] for row in receipt['snapshots']] == ['before_edge', 'after_edge', 'wait_failure']
    assert receipt['snapshots'][-1]['failure']['message'] == str(original)
    first, after, last = receipt['snapshots']
    assert first['observations']['endpoint']['connected'] is True
    assert after['observations']['endpoint']['connected'] is False
    assert last['observations']['endpoint']['omitted_nonzero_registers'] == 1920
    assert len(json.dumps(receipt)) < 20000
    if broken_observation:
        assert 'usb_controller' in last['errors'] and 'irq' in last['errors']
    else:
        assert first['observations']['usb_controller'][0]['write_events_total'] == 100
        assert len(first['observations']['usb_controller'][0]['write_events_tail']) == 8
        assert 'scratch' not in json.dumps(receipt)


def test_success_keeps_the_same_wait_predicate_and_records_returned_rec():
    module = _module()
    camera, guide, calls, port, _ = _camera(module)
    camera.session.sample = lambda _: {'ui': {'mode': 3}}
    def wait(camera, predicate, description):
        assert predicate() and description == 'Stock UI did not return to REC after cable removal'
    with patch.object(module, '_wait', side_effect=wait), \
         patch('fujimod.emulator.usb.EndpointPort', return_value=port):
        module._disconnect(camera, guide)
    assert guide.report['usb_detach_diagnostics'][0]['snapshots'][-1]['role'] == 'returned_to_rec'
    assert calls.count(('input', False)) == 1


def test_other_firmware_has_no_diagnostic_reads_or_changes():
    module = _module()
    camera, guide, calls, port, _ = _camera(module)
    camera.catalog.firmware_id = 'x70-110'
    with patch.object(module, '_wait'), patch('fujimod.emulator.usb.EndpointPort') as endpoint:
        module._disconnect(camera, guide)
    assert 'usb_detach_diagnostics' not in guide.report
    assert calls == [('input', False)]
    endpoint.assert_not_called()


def _stock_camera():
    module = _module()
    diagnostic = sys.modules[module.detach_trace.__module__]
    camera, guide, calls, port, states = _camera(module)
    from unittest.mock import Mock
    from fujimod.emulator import registers
    cpu = SimpleNamespace(args=[0, 0])
    cpu.reg_read = lambda register: cpu.args[0 if register == registers.R0 else 1]
    camera.board.cpus = [cpu]
    original = lambda cpu: calls.append(('original-probe', None))
    camera._probes = {0x10c50e8: [original], 0x1234: [original]}
    observer = lambda *args: None
    camera._breakpoint = observer
    camera.board.instruction_observer = observer
    camera.board.native.instruction_points = Mock()
    def read(address, size, core):
        if address in diagnostic.STOCK_PROBES:
            return diagnostic.STOCK_PROBES[address][1].to_bytes(4, 'little')
        if address == diagnostic.STOCK_FIELDS['phase'][0]:
            return (8).to_bytes(size, 'little')
        return bytes(size)
    camera.board.read_memory = read
    return diagnostic, camera, guide, calls, cpu, original


def test_filtered_probes_preserve_existing_callbacks_and_count_beyond_event_bound():
    diagnostic, camera, guide, calls, cpu, original = _stock_camera()
    trace = diagnostic.StockTrace(camera, {})
    trace.verify()  # Real current indexed body/entry pins; no guest execution.
    before = {pc: list(callbacks) for pc, callbacks in camera._probes.items()}
    observer = camera.board.instruction_observer
    with trace.live():
        assert camera.board.instruction_observer is observer
        for _ in range(10):
            for callback in camera._probes[0x10c50e8]:
                callback(cpu)
        assert camera.board.native.instruction_points.call_args_list[0].args[1] == sorted(set(before) | set(diagnostic.STOCK_PROBES))
    assert camera._probes == before
    assert trace.record['source_validated'] and trace.record['observer_installed']
    assert trace.record['counts']['poll_connection'] == 10
    assert len(trace.record['events']) == 4
    assert all(row['stock']['phase'] == 8 for row in trace.record['events'])
    assert calls.count(('original-probe', None)) == 10
    assert camera.board.native.instruction_points.call_args_list[-1].args[1] == sorted(before)
    assert not trace.record['errors']


def test_foreign_observer_is_never_replaced_or_reconfigured():
    diagnostic, camera, guide, calls, cpu, original = _stock_camera()
    foreign = lambda *args: None
    camera.board.instruction_observer = foreign
    before = deepcopy(camera._probes)
    trace = diagnostic.StockTrace(camera, {})
    with trace.live():
        assert camera.board.instruction_observer is foreign
    camera.board.native.instruction_points.assert_not_called()
    assert camera._probes == before and not trace.record['observer_installed']
    assert trace.record['errors']


def test_cleanup_inspection_failure_keeps_original_detach_exception():
    diagnostic, camera, guide, calls, cpu, original = _stock_camera()
    before = {pc: list(callbacks) for pc, callbacks in camera._probes.items()}
    trace = diagnostic.StockTrace(camera, {})
    camera.board.native.instruction_points.side_effect = [None, None, RuntimeError('restore API unavailable')]
    error = AssertionError('first detach failure')
    with pytest.raises(AssertionError) as caught:
        with trace.live():
            raise error
    assert caught.value is error and camera._probes == before
    assert 'restore API unavailable' in trace.record['errors'][0]


def test_changed_body_pin_refuses_stock_fields_and_probes_without_masking_wait_error():
    diagnostic, camera, guide, calls, cpu, original = _stock_camera()
    error = AssertionError('first detach failure')
    with patch('tools.bringup.locators.firmware_image.FirmwareImage.read', side_effect=lambda a,n: bytes(n)):
        with pytest.raises(AssertionError) as caught:
            with diagnostic.detach_trace(camera, guide) as snapshot:
                raise error
    assert caught.value is error
    stock = guide.report['usb_detach_diagnostics'][0]['stock_trace']
    assert not stock['source_validated'] and not stock['observer_installed']
    camera.board.native.instruction_points.assert_not_called()


def test_notification_filter_counts_only_normal_8f_adapter_calls():
    diagnostic, camera, guide, calls, cpu, original = _stock_camera()
    trace = diagnostic.StockTrace(camera, {})
    trace.hit(camera.board, cpu, 0, 0x1205a9c)
    assert trace.record['counts'] == {}
    cpu.args[0] = 0x8f
    trace.hit(camera.board, cpu, 0, 0x1205a9c)
    assert trace.record['counts'] == {'post_notification_8f': 1}
