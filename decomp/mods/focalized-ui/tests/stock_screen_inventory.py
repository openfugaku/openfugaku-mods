"""Inventory GL/stock ownership by executing native menu input on the Rust board.

Run with a committed image containing focalized_ui and its required controls::

  .venv/bin/python decomp/mods/focalized-ui/tests/stock_screen_inventory.py \
      --build FOCALIZED_IMAGE_DIRECTORY --source-head SOURCE_COMMIT \
      --out decomp/mods/focalized-ui/out/stock-screen-inventory-FRESH

Reports and frame images are regenerable and remain under ignored out/.
A checkpoint restores the whole board, including media, before sibling actions.
No firmware globals, cursor positions, or menu actions are patched or called.
"""
from __future__ import annotations

import argparse
from collections import Counter
from contextlib import contextmanager
import hashlib
import io
import json
from pathlib import Path
import struct
import subprocess
import tarfile
import traceback

ROOT = Path(__file__).resolve().parents[4]

from emulator.viewer.camera import Camera
from tools.walkthroughs.inventory import Inventory
from tools.walkthroughs.menu_tree import MenuTreeWalker
from fujimod.walkthroughs import Guide, ref


def verify_source_head(inventory, revision):
    """Bind GL source claims to Git blobs, preserving concurrent working edits."""
    if (inventory.manifest['target'] != 'x70-110' or inventory.manifest['mode'] != 'image'):
        raise ValueError('This inventory requires an X70 1.10 Focalized UI image')
    head = subprocess.check_output(['git', 'rev-parse', revision], cwd=ROOT).decode().strip()
    archive = subprocess.check_output(['git', 'archive', head, 'decomp/mods/focalized-ui'], cwd=ROOT)
    with tarfile.open(fileobj=io.BytesIO(archive)) as tree:
        hashes = {member.name: hashlib.sha256(tree.extractfile(member).read()).hexdigest()
                  for member in tree.getmembers() if member.isfile()}
    sources = next(row['sources'] for row in inventory.manifest['availability']
                   if row['name'] == 'focalized-ui')
    mismatched = [name for name, digest in sources.items()
                  if hashes.get('decomp/mods/focalized-ui/' + name) != digest]
    if mismatched:
        raise ValueError('Build differs from Focalized UI source at ' + head + ': ' + ', '.join(mismatched))
    return head


def stock_entry_counts(records):
    """Count row occurrences, retaining transient commits and failed draws.

    Equal labels can have different keys (SLIDE SHOW). Context variants and
    confirmation/progress frames do not create additional MENU entries.
    """
    latest = {}
    roots = (0x1, 0x29, 0xf0, 0xe3, 0x17b, 0x17c)
    for record in records:
        source = record.get('source') or {}
        if source.get('context') or 'follow-up' in record['path']:
            continue
        identity = (record['area'], record['path'], source.get('node'), source.get('key'))
        previous = latest.get(identity)
        # A failed continuation cannot erase the already captured opener.
        if record['owner'] == 'unresolved' and previous is not None and previous['owner'] in ('gl', 'stock'):
            continue
        latest[identity] = record
    entries = []
    for identity, record in latest.items():
        if record['owner'] == 'unresolved':
            scene = int(record['scene'], 16)
            stock = scene not in roots and any(
                not draw['gl_owns'] and scene in draw['scenes'] for draw in record.get('draw_calls', []))
        else:
            stock = record['owner'] == 'stock' or bool(record.get('stock_commits'))
        if stock:
            entries.append(identity)
    return dict(sorted(Counter(entry[0] for entry in entries).items()))


def coverage_failures(records):
    """Unavailable actionable rows remain failures until a context enters them."""
    entered = {record['path'] for record in records if record['owner'] in ('gl', 'stock')}
    return [record for record in records if record['owner'] == 'unresolved' or (
        record['owner'] == 'disabled' and (record.get('source') or {}).get('action_kind') != 4
        and record['path'] not in entered)]


def handoff_ready(c):
    phase = c.word('Focalized_sessionPhase')
    if phase in (1, 4):
        return False
    if phase == 2:
        return c.word('FM_FocalHost__overflowRead') == c.word('FM_FocalHost__overflowWrite')
    if phase == 3:
        from tools.focalized_ui.stock_flow import stock_flow_protocol
        flow = stock_flow_protocol('x70-110')
        phase = flow.read(c)
        if phase in flow.pending:
            return False
        if phase in flow.entered:
            return True
        # MF ASSIST keeps its opener/cursor while owning native input. A
        # drained non-root page is a destination even without cursor descent.
        probe = c.render_probe()
        roots = (0x00a9cc2c, 0x00a93fe0, 0x00a7c2c8, 0x00a9018c)
        return (probe['current_page'] not in (0xe3, 0x17b, 0x17c)
                or probe['menu_pointer'] not in roots)

    return True


class InventoryWalker(MenuTreeWalker):
    def __init__(self, camera, output, match=None, handoffs_only=False, exclude=()):
        self.camera, self.output = camera, output
        self.match = [match] if isinstance(match, str) else list(match or ())
        self.handoffs_only = handoffs_only
        self.exclude = exclude
        self.areas = []
        self.extra_states_only = False
        self.records = []
        self.draws = []
        self.stock_commits = []
        self.stack = []
        self.points = {}
        # Event table: 28-byte rows, handler[1] is the scene's draw callback.
        table = camera.symbols['overlay_event_table']
        raw = camera.board.read_memory(table, 0x200 * 28)
        for scene in range(1, 0x201):
            address = struct.unpack_from('<I', raw, (scene - 1) * 28 + 8)[0]
            if 0x1900000 <= address < 0x2000000:
                self.points.setdefault(address, []).append(scene)
        self.commit_pc = camera.symbols['observe_stock_commit']
        self.points.setdefault(self.commit_pc, [])
        for address in self.points:
            for alias in (0, 0x40000000):
                camera._probes.setdefault(address + alias, [])
                camera.__dict__.setdefault('_observation_probes', {})[address + alias] = [
                    lambda cpu, address=address: self.draw_hit(address, cpu)]
        for core in (0, 1):
            camera.board.native.instruction_points(core, sorted(camera._probes))

    def draw_hit(self, address, cpu):
        if address == self.commit_pc:
            from fujimod.emulator import registers
            c = self.camera
            engine = cpu.reg_read(registers.R0)
            lcd_engine = c.osd_memory.lcd_instance()
            if (engine == lcd_engine and cpu.reg_read(registers.R1) == 1
                    and not c.focalized_ui_display.owns_display(c.board)):
                scene = hex(c.word(0x018d10c8) & 0xffff)
                if not self.stock_commits or self.stock_commits[-1]['scene'] != scene:
                    self.stock_commits.append(dict(scene=scene,
                        instructions=c.board.instructions, phase=c.word('Focalized_sessionPhase'),
                        engine=engine, lcd_engine=lcd_engine))
            return
        self.draws.append(dict(pc=hex(address & 0x3fffffff),
            scenes=self.points[address & 0x3fffffff],
            gl_owns=self.camera.focalized_ui_display.owns_display(self.camera.board),
            current_scene=hex(self.camera.word(0x018d10c8) & 0xffff)))

    def save(self):
        counts = Counter((r['area'], r['owner']) for r in self.records)
        report = dict(schema=1, head=self.head, build={},
            firmware_sha256=self.camera.inventory.manifest['firmware_sha256'],
            execution=self.camera.execution_provenance(),
            scope=dict(areas=self.areas, extra_states_only=self.extra_states_only,
                       match=self.match, exclude=list(self.exclude), handoffs_only=self.handoffs_only),
            counts={f'{area}:{owner}': count for (area, owner), count in sorted(counts.items())},
            stock_entry_counts=stock_entry_counts(self.records),
            complete=not coverage_failures(self.records),
            records=self.records)
        (self.output / 'inventory.json').write_text(json.dumps(report, indent=2) + '\n')

    @contextmanager
    def checkpoint(self):
        """Restore guest/device/media state and reconnect host input adapters."""
        c = self.camera
        with c.pause_menu_probes():
            checkpoint = c.board.checkpoint()
        restore = {'needed': True}
        try:
            yield restore
        finally:
            if restore['needed']:
                c.session._close_remote()
                if c._remote_camera is not None:
                    c._remote_camera.close()
                    c._remote_camera = None
                with c.pause_menu_probes():
                    c.board.restore_checkpoint(checkpoint)
                c.board.failure = None
                c.session = c._menu_session(c.board, c._session_options)
                c.session._advance = c._advance
                for name in ('_references', '_focalized_ui_published', '_qualified_capture',
                             '_last_osd_diagnostic', '_playback_transfers'):
                    c.__dict__.pop(name, None)
                c._input_packet = None
                c._input_scope = False
                c.arm_menu_evidence()
                for address in self.points:
                    for alias in (0, 0x40000000):
                        c._probes.setdefault(address + alias, [])
                for core in (0, 1):
                    c.board.native.instruction_points(core, sorted(c._probes))

    def press(self, key):
        c = self.camera
        self.draws.clear()
        self.stock_commits.clear()
        c.press(key, navigation=True, capture=False)
        ready = lambda: handoff_ready(c)
        # The display can be quiet between native replay keys. Wait for GL's
        # replay protocol, then the composed frame, and recheck after drawing.
        for _ in range(32):
            c.wait_until(ready, 'completed native handoff protocol after ' + key,
                         seconds=15, track_frames=False)
            c._capture(allow_selection_change=True)
            if ready():
                return
        raise AssertionError('Handoff did not remain complete after drawing')

    def observe(self, path, *, source=None, error=None):
        c = self.camera
        owner = 'gl' if c.focalized_ui_display.owns_display(c.board) else 'stock'
        p = c.render_probe()
        record = dict(area=path[0], path=' > '.join(path), owner=owner,
            scene=hex(p['current_page']), session_phase=c.word('Focalized_sessionPhase'),
            gl_owned=owner == 'gl', gl_flips=c.focalized_ui_display.frame_count(c.board),
            draw_calls=list(self.draws), stock_commits=list(self.stock_commits), source=source)
        if error is not None:
            record.update(owner='unresolved', error=str(error), traceback=traceback.format_exc(),
                protocol={name: c.word(name) for name in ('Focalized_sessionPhase', 'session_error')})
            if c.board.failure is None:
                from tools.walkthroughs.display import capture_display
                frame = capture_display(c, 'lcd')
                if frame is not None:
                    diagnostic = f'unsettled-{len(self.records):04d}.png'
                    (self.output / diagnostic).write_bytes(frame.png())
                    record['diagnostic_image'] = diagnostic
        else:
            menu = c.menu()
            record.update(node=hex(menu['pointer']), kind=menu['screen_kind'],
                          setting=menu['setting_id'])
            if owner == 'stock':
                # Use the same completed composition gate as walkthrough images.
                frame = c._capture(allow_selection_change=True)
                png = frame.png()
                image = f'frame-{len(self.records):04d}.png'
                (self.output / image).write_bytes(png)
                record.update(image=image, frame_sha256=hashlib.sha256(png).hexdigest(),
                              draw_calls=list(self.draws))
        self.records.append(record)
        print(record['owner'], record['path'], record['scene'], flush=True)
        self.save()
        return record

    def select(self, index):
        c = self.camera
        for _ in range(512):
            menu = c.menu()
            if menu['cursor'] == index:
                return
            if menu['cursor'] is None:
                raise AssertionError('No row cursor')
            columns = max(1, menu.get('columns', 1))
            row, column = divmod(menu['cursor'], columns)
            target_row, target_column = divmod(index, columns)
            if row != target_row:
                key = 'down' if row < target_row else 'up'
            else:
                key = 'right' if column < target_column else 'left'
            if c.focalized_ui_menu.open(c.board) and menu.get('screen_kind') != 'grid':
                c._focalized_ui_navigate(key)
            else:
                self.press(key)
        raise AssertionError(f'Cannot select row {index}')

    def page_identity(self, menu):
        return (*super().page_identity(menu), self.camera.render_probe()['current_page'])

    def rows(self, menu):
        c = self.camera
        description = c.focalized_ui_menu.describe(c.board)
        menu['_inventory_depth'] = description.depth if description is not None else 0
        rows = []
        for index, status in enumerate(menu['item_statuses']):
            if status == 3:
                continue
            try:
                row = c.menu_row(index)
                if menu['owner'] == 'focalized-ui':
                    from tools.focalized_ui.row_query import app_row
                    rendered = app_row(c.board, c.symbols, index, option=menu['screen_kind'] in
                        ('popup', 'window', 'checklist', 'live_picker'))
                    assert rendered is not None
                    row['action_kind'] = int(rendered.action_kind)
                label = row.get('label') or f"key {row['value']:#x}"
            except (ValueError, RuntimeError, AssertionError):
                row = menu['raw_items'][index]
                refs = c._menu_references()
                stock = refs.stock.row(menu['pointer'], row['value'])
                label = refs.resources.caption(stock['record'])[0] or f"key {row['value']:#x}"
            if menu['setting_id'] == 0x173:
                names = {0: 'AUTO', 1: 'CUSTOM', 3: 'COLOR TEMPERATURE',
                         4: 'DAYLIGHT', 5: 'SHADE', 6: 'FLUORESCENT LIGHT 1',
                         7: 'FLUORESCENT LIGHT 2', 8: 'FLUORESCENT LIGHT 3',
                         9: 'INCANDESCENT', 10: 'UNDERWATER'}
                label = names.get(row['value'], label)
            rows.append((index, status, row, label))
        return rows

    def includes(self, path, menu, row):
        label = ' > '.join(path)
        if any(label.startswith(prefix) for prefix in self.exclude):
            return False
        if self.match and not any(label.startswith(prefix) or prefix.startswith(label) for prefix in self.match):
            return False
        return not (self.handoffs_only and row.get('action_kind') == 0
                    and not (menu['setting_id'] == 0x173 and menu['screen_kind'] == 'live_picker')
                    and row['child_pointer'] not in (0x00a95e00,))

    def disabled(self, path, source):
        self.records.append(dict(area=path[0], path=' > '.join(path), owner='disabled', source=source))
        self.save()

    def after_open(self, path, record, source):
        if record['owner'] == 'stock':
            self.stock_followups(path, record, source)
        after = self.camera.menu()
        if after['focus'] == 'fields' and after['setting_id'] == 0x179:
            self.press('ok')
            self.observe([*path, 'START WAITING TIME'], source=source)
            self.press('ok')
            self.observe([*path, 'START'], source=source)

    def descend(self, before, after, row):
        description = self.camera.focalized_ui_menu.describe(self.camera.board)
        if description is not None and description.depth < before.get('_inventory_depth', 0):
            return False
        if (after['owner'] == 'focalized-ui' and after['screen_kind'] in ('popup', 'window', 'live_picker')
                and after['setting_id'] not in (0x173, 0x58) and row.get('action_kind') != 6):
            return False
        return super().descend(before, after, row)

    def finish_entry(self, before, record, restore):
        if (record is not None and record['owner'] == 'gl' and record['kind'] != 'live_picker'
                and before['screen_kind'] not in ('popup', 'window', 'live_picker', 'checklist')):
            restore['needed'] = not self.return_parent(before)

    def return_parent(self, before):
        """Use BACK for unmodified GL pages, preserving translated code caches.

        Actions and stock screens still restore the complete checkpoint. Compare
        all published parent values before retaining this native round trip.
        """
        c = self.camera
        for _ in range(32):
            if not c.focalized_ui_menu.open(c.board):
                return False
            current = c.menu()
            if current['identity'] == before['identity'] and current['screen_kind'] == before['screen_kind']:
                return current['raw_items'] == before['raw_items']
            c._focalized_ui_navigate('back')
        return False

    def stock_followups(self, path, record, source):
        """Native confirmation/progress paths whose cursor is retained metadata.

        Scene IDs are from ui_names_tail.c; no guest state is changed to reach
        them. The enclosing checkpoint restores card writes and settings.
        """
        recipes = {
            0x110: ('up', 'ok'),       # ERASE FRAME
            0x113: ('up', 'ok'),       # ERASE ALL
            0x12f: ('ok', 'back'),     # mark one frame, finish selection
            0x130: ('ok', 'back'),
            0x12a: ('ok', 'up', 'ok'), # CROP -> confirmation -> saved copy
            0x128: ('down', 'ok'),     # IMAGE ROTATE
            0x133: ('up', 'ok'),       # SET ALL protection
            0x135: ('up', 'ok'),       # RESET ALL protection
            0x13a: ('up',),          # DPOF copy-count editing
            0x13d: ('up', 'ok'),      # DPOF reset confirmation
            0x137: ('ok',),           # protection on one frame
            0x143: ('up', 'ok'),       # RED EYE REMOVAL
            0x146: ('up', 'ok'),       # RESIZE
            0x19e: ('up', 'ok'),       # FORMAT confirmation
            0x19f: ('ok', 'up', 'ok'), # FORMAT -> confirmation -> progress
            0x1b9: ('ok',),           # registered PC -> deletion confirmation
        }
        for index, key in enumerate(recipes.get(int(record['scene'], 16), ())):
            previous = self.camera.render_probe()['current_page']
            self.press(key)
            current = self.camera.render_probe()['current_page']
            if current != previous:
                self.observe([*path, f'follow-up {index + 1} ({key.upper()})'], source=source)

    def choose(self, reference, *, key=None, label=None):
        """Apply one declared choice through its native GL input path."""
        c = self.camera
        c.select_menu_item(reference)
        self.press('ok')
        menu = c.menu()
        choices = [(i, c.menu_row(i)) for i in range(len(menu['raw_items']))]
        matches = [(i, row) for i, row in choices
                   if (row['value'] == key if key is not None else row['label'] == label)]
        assert len(matches) == 1, (reference, key, label, choices)
        index, selected = matches[0]
        self.select(index)
        self.press('ok')
        return selected

    def shooting_contexts(self):
        """Exercise conditional AF and scene rows with modeled body controls."""
        c = self.camera
        af = c._menu_references().stock.roots[49]
        for focus in ('afs', 'afc'):
            for key in (0, 3, 2):
                path = ['SHOOTING', 'AUTOFOCUS SETTING', f'FOCUS AREA [{focus.upper()}, AF MODE {key}]']
                with self.checkpoint():
                    try:
                        c.set_focus_mode(focus)
                        selected = self.choose(ref(menu=49, key=5), key=key)
                        label = ''.join(ch for ch in selected['label'] if not 0xe000 <= ord(ch) <= 0xf8ff)
                        path[-1] = f'FOCUS AREA [{focus.upper()}, {label}]'
                        c.select_menu_item(ref(menu=49, key=0))
                        self.press('ok')
                        c.wait_until(lambda: c.render_probe()['current_page'] in (0xcd, 0xcf, 0xd1, 0xd3),
                                     'native AF area scene', seconds=15, track_frames=False)
                        c._capture(allow_selection_change=True)
                        self.observe(path, source=dict(node=hex(af), key=0, context=True))
                        self.press('right')
                        self.observe([*path, 'MOVE FRAME'], source=dict(node=hex(af), key=0, context=True))
                    except Exception as error:
                        self.observe(path, error=error, source=dict(context=True))
        with self.checkpoint():
            path = ['SHOOTING', 'AUTOFOCUS SETTING', 'EYE DETECTION AF']
            try:
                self.choose(ref(menu=49, key=6), label='ON')
                c.return_to_shooting()
                c.select_menu_item(ref(menu=49, key=7))
                self.press('ok')
                self.observe(path, source=dict(node=hex(af), key=7, context=True))
            except Exception as error:
                self.observe(path, error=error, source=dict(context=True))
        with self.checkpoint():
            path = ['SHOOTING', 'SCENE POSITION']
            try:
                c.set_control_position('auto_mode_selector_lever', 'AUTO', lambda:
                    c.word('ui_input_settings') == 1 and not c.word(0xcbd3ec)
                    and not c.word(0xcbf3a0))
                c.select_menu_item(ref(menu='ui_shooting_menu_node', key=0x34))
                self.press('ok')
                self.observe(path, source=dict(node=hex(c.address('shooting')), key=0x34, context=True))
            except Exception as error:
                self.observe(path, error=error, source=dict(context=True))
        with self.checkpoint():
            path = ['SHOOTING', 'ADVANCED FILTER']
            try:
                self.press('drive')
                from emulator.testbed.guest_calls import guest_call
                # Matching DRVMENU renderer 0x01b0c358 reads this translated
                # selection; key 0xf is its Adv. row (setting 0x268).
                def selected_drive():
                    return guest_call(c.board, c.symbols['ui_translate_setting_value'], 1, 7, 0x268)
                for _ in range(32):
                    if selected_drive() == 0xf:
                        break
                    self.press('down')
                else:
                    raise AssertionError('Native DRIVE did not select Adv.')
                self.press('ok')
                if c.menu_active():
                    self.press('ok')
                c.return_to_shooting()
                c.select_menu_item(ref(menu='ui_shooting_menu_node', key=0x8b))
                self.press('ok')
                self.observe(path, source=dict(node=hex(c.address('shooting')), key=0x8b, context=True))
            except Exception as error:
                self.observe(path, error=error, source=dict(context=True))

    def run(self, areas, *, extra_states_only=False):
        c = self.camera
        self.areas = list(areas)
        self.extra_states_only = extra_states_only
        # The caller verifies this head against the build before booting.
        assert self.head
        if extra_states_only:
            self.shooting_contexts()
            self.save()
            return not coverage_failures(self.records)
        with self.checkpoint():
            if 'SHOOTING' in areas:
                c._focalized_ui_enter_root(c.address('shooting'))
                self.walk(['SHOOTING'])
        if 'SHOOTING' in areas and not self.match and not self.handoffs_only:
            self.shooting_contexts()
        with self.checkpoint():
            if 'SET-UP' in areas:
                c._focalized_ui_enter_root(c.address('setup'))
                self.walk(['SET-UP'])
        with self.checkpoint():
            if 'Q' in areas:
                self.press('q')
                self.observe(['Q'])
        if 'PLAYBACK' in areas:
            # Guest saves both JPEG and RAF; all playback actions see real media.
            print('Preparing native JPEG+RAF playback media', flush=True)
            c.select_menu_item(ref(menu='ui_shooting_menu_node', key=0x3d))
            self.press('ok')
            menu = c.menu()
            target = next(r['index'] for r in menu['raw_items'] if r['value'] == 2)
            self.select(target)
            self.press('ok')
            c.return_to_shooting()
            c.set_focus_mode('mf')
            print('Saving native JPEG+RAF photo', flush=True)
            photo = c.take_photo()
            raw = c.card_file(photo['path'].rsplit('.', 1)[0] + '.RAF')
            assert raw.startswith(b'FUJIFILMCCD-RAW ')
            print('Entering native playback', flush=True)
            c.enter_playback(photo)
            playback_root = c._menu_references().stock.roots[0x37]
            self.press('menu')
            c.wait_until(lambda: c.focalized_ui_menu.open(c.board) and
                c.menu()['pointer'] == playback_root,
                'GL playback root after MENU', seconds=15, track_frames=False)
            self.walk(['PLAYBACK'])
        self.save()
        return not coverage_failures(self.records)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build', required=True, type=Path)
    parser.add_argument('--out', required=True, type=Path)
    parser.add_argument('--extra-states-only', action='store_true', help='Only run conditional shooting states')
    parser.add_argument('--source-head', default='HEAD', help='Git revision whose GL sources built this image')
    parser.add_argument('--exclude', action='append', default=[], help='Exclude a row path prefix for a split run')
    parser.add_argument('--handoffs-only', action='store_true',
                        help='Recheck native branches, editors and their containing GL pages')
    parser.add_argument('--match', action='append', help='Only enter this row path and its descendants')
    parser.add_argument('--area', action='append', choices=('SHOOTING', 'SET-UP', 'PLAYBACK', 'Q'))
    args = parser.parse_args()
    inventory = Inventory(args.build.resolve())
    source_head = verify_source_head(inventory, args.source_head)
    output = args.out.resolve()
    guide = Guide(None, output, identity={}, title='Stock screen inventory', video=False)
    camera = Camera.open(inventory, output)
    guide.camera = camera
    guide._preparing = True
    camera.start_recording(guide)
    walker = InventoryWalker(camera, output, args.match, args.handoffs_only, args.exclude)
    walker.head = source_head
    try:
        passed = walker.run(args.area or ['SHOOTING', 'SET-UP', 'PLAYBACK', 'Q'],
                            extra_states_only=args.extra_states_only)
    finally:
        camera.session._close_remote()
        camera.board.close()
    print(json.dumps(dict(stock_entry_counts=stock_entry_counts(walker.records),
                          failing_checks=len(coverage_failures(walker.records)))), flush=True)
    return 0 if passed else 1


if __name__ == '__main__':
    raise SystemExit(main())
