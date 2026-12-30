"""Observe framework logging during real menu input; never inject log records."""
import importlib.util
from pathlib import Path
import struct
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.per_theme import in_stock_style


_LOG = Path(__file__).resolve().parents[2]/'lib/log'
_spec = importlib.util.spec_from_file_location('walkthrough_log_decode', _LOG/'decode.py')
_decode = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_decode)


def _snapshot(camera, decoder):
    # Both emulated CPUs are stopped for host observation. This is a RAM
    # inspection, not the future report worker or an on-camera export path.
    block = struct.unpack('<I', camera.board.read_memory(camera.symbols['FM_Log_state'], 4, 0))[0]
    lock, last, count, capacity = struct.unpack('<4I', camera.board.read_memory(block, 16, 0))
    assert lock == 0, 'Recorder still has an active writer at the observation boundary'
    assert count <= capacity
    raw = b''.join(camera.board.read_memory(block+16+(seq-1)%capacity*40, 40, 0)
                   for seq in range(last-count+1, last+1))
    return last, raw, list(decoder.records(raw))


def _require_event(records, event, **fields):
    for record in records:
        if record['event'] == event and all(record.get(key) == value for key, value in fields.items()):
            return record
    raise AssertionError(f'Missing {event} event matching {fields!r}; '
                         f'observed action records: {records!r}')


# Focalized UI applies a row's action itself, without the stock menu callback this reads.
@in_stock_style
@walkthrough('Framework event log: a menu action and its callback')
def menu_callback(camera, guide):
    decoder = _decode.Build(camera.inventory.build/'mods.elf')
    try:
        with guide.step('Open Aspect Ratio',
                        'Drawing and value queries track the active callback without adding event history.', hold=2):
            camera.open_menu_item('shape_aspect_item')
        last, _, _ = _snapshot(camera, decoder)

        with guide.step('Choose another ratio',
                        'DOWN moves the stock menu selection. MENU/OK invokes the mod through the framework.', hold=2):
            camera.press('down', navigation=True)
        with guide.step('Apply the ratio',
                        'The framework records Choice_Commit, MenuCallback_Enter, and MenuCallback_Exit.', hold=3):
            camera.press('menu')
        _, _, records = _snapshot(camera, decoder)
        recent = [record for record in records if record['sequence'] > last]
        guide.report['log_observations'] = dict(
            source='Passive emulator RAM inspection; on-camera report export is not implemented',
            after_sequence=last, action_records=recent)
        # The row is a projected action: the callback the framework records is
        # the projection's apply, so only the row and the pairing are required.
        entered = _require_event(recent, 'MenuCallback_Enter', owner='shape_aspect_item')
        exited = _require_event(recent, 'MenuCallback_Exit', owner='shape_aspect_item',
                                callback=entered['callback'], invocation=entered['sequence'])
        _require_event(recent, 'Choice_Commit', owner='shape_aspect_item')
        guide.report['log_observations'].update(
            callback_entry=entered['sequence'], callback_exit=exited['sequence'])

        # The apply also saves SETTINGS.JSN; let that write finish so only
        # drawing remains between the two snapshots.
        def saved():
            block = struct.unpack('<I', camera.board.read_memory(camera.symbols['FM_Log_state'], 4, 0))[0]
            lock = struct.unpack('<I', camera.board.read_memory(block, 4, 0))[0]
            if lock:
                return False
            _, _, current = _snapshot(camera, decoder)
            return any(record['event'] == 'SettingsSave_End' and record['sequence'] > last
                       for record in current)
        camera.wait_until(saved, 'settings save after the apply', seconds=10)
        before, _, _ = _snapshot(camera, decoder)
        with guide.step('Redraw without filling the log',
                        'Repeated settled captures do not append callback-query records. The captured binary and decoded text accompany this video.', hold=3):
            camera.capture()
            camera.capture()
        after, raw, records = _snapshot(camera, decoder)
        assert after == before, ('Idle drawing unexpectedly appended event history',
                                 [record for record in records if record['sequence'] > before])
        guide.report['log_observations']['idle_sequence'] = after
        (guide.output/'fujimod-log.bin').write_bytes(raw)
        lines = ['Emulator RAM snapshot; no camera report/export UI was used.']
        text = _decode.TextLines()
        for record in records:
            if record['event'] == 'Log_Text':
                lines.extend(_decode.format_text(line) for line in text.add(record))
                continue
            lines.append('{sequence:5} {where} {event} {owner} '
                         'a={argument0:#x} b={argument1:#x} '
                         'callback={callback} invocation={invocation}'.format(**record))
        lines.extend(_decode.format_text(line) for line in text.flush())
        (guide.output/'fujimod-log.txt').write_text('\n'.join(lines)+'\n')
    finally:
        decoder.close()
