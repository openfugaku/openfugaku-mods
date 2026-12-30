"""An active native SD transfer is unfinished persisted-option evidence."""
import json
from types import SimpleNamespace
from unittest.mock import Mock

import pytest

from tools.emulator.prepare.card import CardBusy
from tools.walkthroughs.__main__ import walkthroughs


@pytest.fixture(scope='module')
def predicates():
    guides = dict(walkthroughs(['snap-focus'], target='x70-110'))
    return (guides['snap-focus/distance/off'].function.__globals__['_saved'],
            guides['snap-focus/bindings/stock_focus_lock'].function.__globals__['saved_binding'])


@pytest.mark.parametrize('binding', [False, True])
def test_busy_card_waits_for_the_actual_saved_value(predicates, binding):
    snap, saved_binding = predicates
    valid = dict(snap_focus=dict(enabled=True, distance_m=1.5),
                 controls=dict(dial=dict(ae_af_lock=dict(action='stock'))))
    wrong = dict(snap_focus=dict(enabled=True, distance_m=2),
                 controls=dict(dial=dict(ae_af_lock=dict(action='snap_focus'))))
    camera = SimpleNamespace(card_file=Mock(side_effect=[CardBusy('DMA pending'),
        json.dumps(valid).encode(), json.dumps(wrong).encode()]),
        word=lambda name: 0)
    check = (lambda: saved_binding(camera, 'ae_af_lock', 'stock')) if binding else (lambda: snap(camera, 3, -57))
    assert check() is False
    assert check() is True
    assert check() is False
    assert camera.card_file.call_count == 3


@pytest.mark.parametrize('binding', [False, True])
def test_unexpected_card_errors_remain_failures(predicates, binding):
    snap, saved_binding = predicates
    camera = SimpleNamespace(card_file=Mock(side_effect=RuntimeError('unmodeled storage')))
    with pytest.raises(RuntimeError, match='unmodeled storage'):
        if binding:
            saved_binding(camera, 'ae_af_lock', 'stock')
        else:
            snap(camera, 3, -57)
