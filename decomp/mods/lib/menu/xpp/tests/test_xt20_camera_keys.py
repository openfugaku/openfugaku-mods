"""Physical-key helper bounds and release guarantees; no firmware execution."""
import importlib
from types import SimpleNamespace

import pytest

Camera = importlib.import_module('decomp.mods.lib.menu.xpp.tests.xt20_camera').Camera


def adapter(kind):
    events = []
    native = SimpleNamespace(
        xpp_gpio_input=lambda *args: events.append(('gpio', args[-1])),
        xpp_adc_input=lambda *args: events.append(('adc', args[-1])))
    cam = object.__new__(Camera)
    cam.board = SimpleNamespace(native=native, write_physical=lambda *args: None)
    cam.rows = {'KEY': dict(input_kind=kind, source=0, upper=1, lower=2)}
    cam.samples = [900]
    cam.cfg = lambda offset: 100 if offset == 1 else 200
    cam.run = lambda instructions: events.append(('run', instructions))
    return cam, events


@pytest.mark.parametrize('kind', ['kind_2', 'kind_1'])
def test_event_ends_hold_and_releases_before_after_interval(kind):
    cam, events = adapter(kind)
    observed = lambda: sum(value for event, value in events if event == 'run') >= 2_000_000
    cam.press('KEY', hold=30_000_000, held_until=observed, after=3_000_000)
    release = ('gpio', True) if kind == 'kind_2' else ('adc', 900)
    assert events[-2:] == [release, ('run', 3_000_000)]
    assert [value for event, value in events if event == 'run'] == [1_000_000, 1_000_000, 3_000_000]


@pytest.mark.parametrize('kind', ['kind_2', 'kind_1'])
def test_missing_event_is_bounded_and_input_is_released(kind):
    cam, events = adapter(kind)
    with pytest.raises(TimeoutError, match='hold budget'):
        cam.press('KEY', hold=3_000_000, held_until=lambda: False)
    assert sum(value for event, value in events if event == 'run') == 3_000_000
    assert events[-1] == (('gpio', True) if kind == 'kind_2' else ('adc', 900))


def test_predicate_exception_releases_input():
    cam, events = adapter('kind_2')
    def broken():
        raise RuntimeError('observer failed')
    with pytest.raises(RuntimeError, match='observer failed'):
        cam.press('KEY', hold=3_000_000, held_until=broken)
    assert events == [('gpio', False), ('gpio', True)]


def test_default_hold_and_after_budgets_are_unchanged():
    cam, events = adapter('kind_2')
    cam.press('KEY', hold=9_000_000, after=20_000_000)
    assert events == [('gpio', False), ('run', 9_000_000), ('gpio', True), ('run', 20_000_000)]


@pytest.mark.parametrize('budget', [0, 500_000, 31_000_000])
def test_event_hold_budget_is_checked_and_input_released(budget):
    cam, events = adapter('kind_2')
    with pytest.raises(ValueError, match='between 1M and 30M'):
        cam.press('KEY', hold=budget, held_until=lambda: False)
    assert events == [('gpio', False), ('gpio', True)]


@pytest.mark.parametrize('source,bank,pin', [(5,0,5), ((11 << 16) | 5,11,5)])
def test_encoded_gpio_bank_and_pin_release_on_timeout(source, bank, pin):
    cam, events = adapter('kind_2')
    cam.rows['KEY']['source'] = source
    physical = []
    cam.board.native.xpp_gpio_input = lambda node,b,p,high: physical.append((node,b,p,high))
    with pytest.raises(TimeoutError):
        cam.press('KEY', hold=1_000_000, held_until=lambda: False)
    assert physical == [('gpio',bank,pin,False), ('gpio',bank,pin,True)]
