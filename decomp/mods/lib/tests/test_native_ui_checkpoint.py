"""Prepared callers isolate memory, device time, hooks and host-side state."""
from concurrent.futures import ThreadPoolExecutor
import gc
import json
import struct

import pytest

from decomp.mods.lib.tests import native_ui_fixture
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture, _PreparedNativeFixture, stock_symbols
from tools.emulator.prepare.core_devices import image_scaler


@pytest.fixture(autouse=True)
def clear_shared_fixtures():
    native_ui_fixture._close_shared_fixtures()
    yield
    native_ui_fixture._close_shared_fixtures()


def test_shared_fixture_restores_writes_hooks_allocations_and_callback_state():
    f = NativeFixture()
    baseline = f.h.board.native.complete_state().json()
    baseline_calls = f.h._calls
    baseline_spans = list(f.h.ram_fixture_spans)
    baseline_allocations = list(f.h.allocations)
    assert f.results == []
    clock = stock_symbols()['dispatch_get_milliseconds']
    allocation = f.h.alloc(4)
    f.call(clock, (allocation,))
    assert f.get(allocation) == 1
    f.put(f.dev, 0x12345678)
    f.timer_starts.append(123)
    f.posts = [456]
    f.h.unstub(clock)
    f.h.stub(clock, 99, label='Temporary test clock')
    assert f.call(clock, (allocation,)) == 99
    # Extra stack arguments add RAM receipts as well as guest writes.
    f.call(clock, (allocation, 2, 3, 4, 5, 6))
    # Execute stock memcpy against an undeclared device aperture: a
    # failed test must not poison the next caller's native execution.
    failed = f.h.call(0x4352c, (0xdead0000, allocation, 4), max_instructions=100)
    assert failed['failure'] is not None
    f.h.board.close()  # As in existing unittest cleanup.

    assert NativeFixture() is f
    assert f.h.board.native.complete_state().json() == baseline
    assert f.h.board.failure is None
    assert f.get(f.dev) == 0
    assert f.timer_starts == []
    assert not hasattr(f, 'posts')
    assert f.results == []
    assert f.h._calls == baseline_calls
    assert f.h.ram_fixture_spans == baseline_spans
    assert f.h.allocations == baseline_allocations
    assert not f.h.payload_replacements
    assert f.milliseconds == 0
    assert f.h.alloc(4) == allocation
    f.call(clock, (allocation,))
    assert f.get(allocation) == 1
    # A second restore catches mutation of the checkpoint's own lists.
    NativeFixture()
    assert f.milliseconds == 0
    assert f.h.alloc(4) == allocation


def test_prepared_fixture_restores_bound_callbacks_and_fixture_attributes():
    class QueuedFixture(NativeFixture):
        def enqueue(self, ctx):
            self.queue.append(ctx.arg(0))
            return 0

    def factory():
        f = QueuedFixture()
        f.queue = []
        # A baseline callback must read the restored attribute, not retain
        # a separate mutable list hidden in its closure.
        f.h.unstub(stock_symbols()['dispatch_get_milliseconds'])
        f.h.stub(stock_symbols()['dispatch_get_milliseconds'],
                 f.enqueue,
                 label='Prepared fixture callback queue')
        return f

    prepared = _PreparedNativeFixture(factory)
    try:
        f = prepared.get()
        assert prepared.initialization_results
        assert f.results == []
        clock = stock_symbols()['dispatch_get_milliseconds']
        f.call(clock, (7,))
        assert f.queue == [7]
        f.h.load_ram(((0x3000000, struct.pack('<I', 99)),))
        f.max_instructions = 1
        prepared.get()
        assert f.queue == []
        assert f.max_instructions == 2_000_000
        assert f.get(0x3000000) == 0
        f.call(clock, (8,))
        assert f.queue == [8]
    finally:
        prepared.close()


def test_prepared_fixture_refuses_external_result_journals():
    prepared = _PreparedNativeFixture(lambda: NativeFixture(results=[]))
    with pytest.raises(ValueError, match='isolated results'):
        prepared.get()
    assert prepared.fixture is None
    prepared.close()


def test_build_key_uses_manifest_content_and_preserves_the_requested_path(tmp_path, monkeypatch):
    # These manifests describe an empty build, with no linked ELF to inspect.
    monkeypatch.setattr(native_ui_fixture._ColdNativeFixture, '_mod_symbols', lambda self, names: {})
    manifest = '{"words": [], "regions": [], "overrides": []}'
    first, second = tmp_path / 'first', tmp_path / 'second'
    for build in (first, second):
        build.mkdir()
        (build / 'manifest.json').write_text(manifest)
    fixture = NativeFixture(first)
    fixture.manifest['words'].append('test mutation')
    assert NativeFixture(second) is fixture
    assert fixture.build == second
    assert fixture.manifest['words'] == []
    (second / 'manifest.json').write_text(manifest.replace('}', ', "revision": 1}'))
    assert NativeFixture(second) is not fixture


def test_store_evicts_and_closes_the_least_recently_used_board(monkeypatch):
    monkeypatch.setattr(native_ui_fixture, '_SHARED_LIMIT', 2)
    first = NativeFixture()
    second = NativeFixture(max_init_instructions=1)
    assert NativeFixture() is first
    third = NativeFixture(max_init_instructions=2)
    assert third is not first
    with pytest.raises(RuntimeError, match='closed'):
        second.h.board.native.complete_state()
    assert NativeFixture() is first
    assert NativeFixture(max_init_instructions=1) is not second


def test_ram_fixture_key_uses_contents():
    address = 0x3000000
    data = bytearray(struct.pack('<I', 42))
    first = NativeFixture(extra_ram_fixture=[(address, data)])
    assert first.get(address) == 42
    first.put(address, 99)
    assert NativeFixture(extra_ram_fixture=((address, bytes(data)),)) is first
    assert first.get(address) == 42
    data[0] = 43
    second = NativeFixture(extra_ram_fixture=[(address, data)])
    assert second is not first
    assert second.get(address) == 43


def test_requested_initializers_are_keyed_and_checkpointed(tmp_path, monkeypatch):
    names = ('first', 'second', 'last')
    rows = [dict(mod='example', name=name, stage='overlays', value=index)
            for index, name in enumerate(names, 1)]
    (tmp_path / 'manifest.json').write_text(json.dumps(
        dict(words=[], regions=[], overrides=[], inits=rows)))
    monkeypatch.setattr(native_ui_fixture._ColdNativeFixture, '_mod_symbols', lambda self, names: {})
    started = []

    def initialize(fixture, row):
        started.append(row['name'])
        fixture.put(fixture.dev, fixture.get(fixture.dev) * 10 + row['value'])

    monkeypatch.setattr(native_ui_fixture._ColdNativeFixture, '_initialize', initialize)
    fixture = NativeFixture(tmp_path, stages=('overlays',),
                            skip_initializers=(('example', 'second'),),
                            initializers=(('example', 'first'),))
    assert fixture.get(fixture.dev) == 131
    fixture.put(fixture.dev, 0)
    assert NativeFixture(tmp_path, stages=['overlays'],
                         skip_initializers=(('example', 'second'),),
                         initializers=(('example', 'first'),)) is fixture
    assert fixture.get(fixture.dev) == 131
    assert started == ['first', 'last', 'first']
    assert NativeFixture(tmp_path, stages=('overlays',)).get(fixture.dev) == 123


def test_worker_thread_owns_its_camera():
    main_camera = NativeFixture()

    def use_camera():
        worker_camera = NativeFixture()
        try:
            assert worker_camera is not main_camera
            assert worker_camera.get(worker_camera.dev) == 0
        finally:
            worker_camera.h.board.close()
        with pytest.raises(RuntimeError, match='closed'):
            worker_camera.h.board.native.complete_state()

    with ThreadPoolExecutor(max_workers=1) as executor:
        executor.submit(use_camera).result()
    # Collect driver callback cycles on the main thread after the worker
    # has closed and released its native board.
    gc.collect()
    assert NativeFixture() is main_camera


@pytest.mark.parametrize('options', [
    {'private': True},
    {'results': []},
    {'native_devices': (image_scaler(),)},
    {'native_wires': {}},
    {'native_setup': lambda fixture: fixture.put(fixture.dev, 123)},
])
def test_private_requests_preserve_cold_camera_ownership(options):
    first = NativeFixture(**options)
    try:
        second = NativeFixture(**options)
        try:
            assert first is not second
            assert first.results
            if 'results' in options:
                assert first.results is second.results is options['results']
            if 'native_setup' in options:
                assert first.get(first.dev) == second.get(second.dev) == 123
        finally:
            second.h.board.close()
    finally:
        first.h.board.close()
    with pytest.raises(RuntimeError, match='closed'):
        first.h.board.native.complete_state()
