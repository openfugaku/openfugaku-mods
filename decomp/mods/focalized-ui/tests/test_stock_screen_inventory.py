"""Regressions from the runtime stock-screen inventory's replay boundaries."""
import importlib
from contextlib import nullcontext
from types import SimpleNamespace

import pytest

InventoryWalker = importlib.import_module('decomp.mods.focalized-ui.tests.stock_screen_inventory').InventoryWalker
coverage_failures = importlib.import_module('decomp.mods.focalized-ui.tests.stock_screen_inventory').coverage_failures
handoff_ready = importlib.import_module('decomp.mods.focalized-ui.tests.stock_screen_inventory').handoff_ready
stock_entry_counts = importlib.import_module('decomp.mods.focalized-ui.tests.stock_screen_inventory').stock_entry_counts


def protocol(flow='STOCK_SHOWN', **changes):
    from tools.focalized_ui.stock_flow import stock_flow_protocol
    phases = stock_flow_protocol('x70-110')
    words = dict(Focalized_sessionPhase=3, FM_FocalHost__overflowRead=8, FM_FocalHost__overflowWrite=8,
                 Focalized_stockRun=phases.phases[flow])
    words.update(changes)
    return SimpleNamespace(word=words.__getitem__,
        render_probe=lambda: dict(current_page=0x188, menu_pointer=0xa9cc2c))


@pytest.mark.parametrize('pending', [
    'STOCK_IDLE', 'STOCK_POSITIONING', 'STOCK_PRESSING',
])
def test_quiet_stock_replay_frame_is_not_the_requested_destination(pending):
    assert not handoff_ready(protocol(pending))
    assert handoff_ready(protocol())


def test_stock_requires_an_entered_phase_and_gl_requires_consumed_input():
    assert not handoff_ready(protocol('STOCK_POSITIONING'))
    assert not handoff_ready(protocol(Focalized_sessionPhase=4))
    assert not handoff_ready(protocol(Focalized_sessionPhase=2, FM_FocalHost__overflowWrite=9))
    assert handoff_ready(protocol(Focalized_sessionPhase=2))


def test_skipping_checkpoint_restore_does_not_swallow_a_failure():
    walker = InventoryWalker.__new__(InventoryWalker)
    walker.camera = SimpleNamespace(
        board=SimpleNamespace(checkpoint=lambda: object()),
        pause_menu_probes=nullcontext,
    )
    with pytest.raises(RuntimeError, match='native input failed'):
        with walker.checkpoint() as restore:
            restore['needed'] = False
            raise RuntimeError('native input failed')


def test_back_must_restore_parent_values_before_retaining_the_round_trip():
    parent = dict(identity=('node', 0xa93fe0), screen_kind='list',
                  raw_items=[dict(value=0x77, current_value=1)])
    child = dict(identity=('node', 0xa96b18), screen_kind='editor', raw_items=[])
    current = [child]
    keys = []

    def back(key):
        keys.append(key)
        current[0] = parent

    walker = InventoryWalker.__new__(InventoryWalker)
    walker.camera = SimpleNamespace(
        board=object(), focalized_ui_menu=SimpleNamespace(open=lambda board: True),
        menu=lambda: current[0], _focalized_ui_navigate=back,
    )
    assert walker.return_parent(parent)
    assert keys == ['back']
    changed = {**parent, 'raw_items': [dict(value=0x77, current_value=2)]}
    current[0] = changed
    assert not walker.return_parent(parent)


def test_mf_assist_native_list_does_not_require_cursor_descent():
    camera = protocol()
    camera.render_probe = lambda: dict(current_page=0x187, menu_pointer=0xa96800)
    assert handoff_ready(camera)


def test_entry_counts_keep_equal_captions_and_transient_native_commits():
    records = [dict(area='PLAYBACK', path='PLAYBACK > SLIDE SHOW > NORMAL',
                    source=dict(node='0xa80dc8', key=key), owner='stock') for key in (0, 1)]
    records.append({**records[0], 'path': records[0]['path'] + ' > follow-up 1 (OK)'})
    records.append(dict(area='SHOOTING', path='SHOOTING > CUSTOM 1 > SAVE',
                        owner='gl', stock_commits=[dict(scene='0x116')]))
    records.append(dict(area='SET-UP', path='SET-UP > CONNECTION INFO', owner='unresolved',
                        scene='0x16a', draw_calls=[dict(gl_owns=False, scenes=[0x16a])]))
    records.append(dict(area='PLAYBACK', path='PLAYBACK > RAW CONVERSION > FILM',
                        owner='unresolved', scene='0x17b', stock_commits=[dict(scene='0x17b')],
                        draw_calls=[dict(gl_owns=False, scenes=[0x17b])]))
    records.append(dict(area='SHOOTING', path='SHOOTING > FOCUS AREA [AF-C]',
                        owner='stock', source=dict(context=True)))
    assert stock_entry_counts(records) == {'PLAYBACK': 2, 'SET-UP': 1, 'SHOOTING': 1}


def test_qualified_recheck_replaces_an_intermediate_frame_but_not_a_good_opener():
    base = dict(area='SET-UP', path='SET-UP > EDIT/SAVE QUICK MENU',
                source=dict(node='0xa81364', key=4))
    assert stock_entry_counts([{**base, 'owner': 'stock'}, {**base, 'owner': 'gl'}]) == {}
    assert stock_entry_counts([{**base, 'owner': 'stock'},
        {**base, 'owner': 'unresolved', 'scene': '0xe3'}]) == {'SET-UP': 1}


def test_unavailable_action_is_not_a_pass_and_heading_needs_no_activation():
    disabled = dict(path='PLAYBACK > PC AUTO SAVE', owner='disabled', source=dict(action_kind=3))
    heading = dict(path='SET-UP > UNLOCKED CONTROLS', owner='disabled', source=dict(action_kind=4))
    assert coverage_failures([disabled, heading]) == [disabled]
    eye = {**disabled, 'path': 'SHOOTING > EYE DETECTION AF'}
    assert not coverage_failures([eye, {**eye, 'owner': 'gl'}])


def test_grid_selection_reaches_the_adjacent_column_through_native_right():
    cursor = [0]
    keys = []

    def move(key):
        keys.append(key)
        cursor[0] += {'right': 1, 'left': -1, 'down': 4, 'up': -4}[key]

    walker = InventoryWalker.__new__(InventoryWalker)
    walker.camera = SimpleNamespace(
        board=object(), focalized_ui_menu=SimpleNamespace(open=lambda board: True),
        menu=lambda: dict(cursor=cursor[0], columns=4, screen_kind='grid'),
        _focalized_ui_navigate=lambda key: pytest.fail('Grid arrows must not wait for a child node'))
    walker.press = move
    walker.select(1)
    assert keys == ['right'] and cursor[0] == 1
    walker.select(5)
    assert cursor[0] == 5 and keys[-1] == 'down'


def test_transient_stock_commit_must_belong_to_the_lcd_output():
    from fujimod.emulator import registers
    engine = [0]
    walker = InventoryWalker.__new__(InventoryWalker)
    walker.commit_pc = 0x1000
    walker.stock_commits = []
    walker.camera = SimpleNamespace(
        board=SimpleNamespace(instructions=100),
        osd_memory=SimpleNamespace(lcd_instance=lambda: 1),
        focalized_ui_display=SimpleNamespace(owns_display=lambda board: False),
        word=lambda name: 0x116 if name == 0x018d10c8 else 4,
    )
    cpu = SimpleNamespace(reg_read=lambda reg: engine[0] if reg == registers.R0 else 1)
    walker.draw_hit(0x1000, cpu)
    assert not walker.stock_commits
    engine[0] = 1
    walker.draw_hit(0x1000, cpu)
    assert [commit['scene'] for commit in walker.stock_commits] == ['0x116']
