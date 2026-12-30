#!/usr/bin/env python3
"""The editor while the catalog of SD card films (lib/films/files) is unknown,
strict Rust DriverHarness; no camera.

The loader's own run executes against lib/cardio. The stock storage requests
are asynchronous service boundaries: each is stubbed to queue its request, and
the test answers through the callback the request carries, as the storage task
would. The loader itself is checked in lib/films/files/tests.
"""
import struct
import unittest

from elftools.elf.elffile import ELFFile

from decomp.mods.lib.tests import card_film_fixture as cards
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs

WAIT, LISTING, READING, READ_FILE, DONE, FAILED = range(6)
UNKNOWN = -2
CURSOR_ENTRY = 0x24  # FsDirectoryCursorEntryOffset in storage/fs/fs_directory_cursor.h
SERVICES = ('storage_send_request_packet', 'storage_open_file_async', 'storage_read_async_wrapper',
            'storage_entry_async', 'storage_submit_handle')


def signed(value):
    return struct.unpack('<i', struct.pack('<I', value))[0]


class Catalog(unittest.TestCase):
    setUpClass = classmethod(cards.CardFixture.setUpClass.__func__)
    fixtures, addr, poke = cards.CardFixture.fixtures, cards.CardFixture.addr, cards.CardFixture.poke

    def card(self, f):
        """Declared card state and service boundaries for one fixture."""
        with (f.build / 'mods.elf').open('rb') as stream:
            f.elf = {}
            source = None
            # Both builds contain other modules with these local symbol names.
            owners = {'started': 'files.c', 'run': 'files.c', 'preview_end': 'film_editor.c'}
            for symbol in ELFFile(stream).get_section_by_name('.symtab').iter_symbols():
                if symbol['st_info']['type'] == 'STT_FILE':
                    source = symbol.name
                elif symbol.name not in owners or source == owners[symbol.name]:
                    f.elf[symbol.name] = symbol['st_value']
        f.queue = []
        for name in SERVICES:
            def enqueue(context, name=name):
                args = [context.arg(i) for i in range(4)]
                if name == 'storage_send_request_packet':   # struct storage_command: payload at +8
                    args = [struct.unpack('<I', f.h.read(args[0] + 8, 4))[0]]
                f.queue.append((name, args))
                return 0
            f.h.stub(f.elf[name], enqueue, label='asynchronous service boundary: ' + name)
        f.h.stub(f.elf['storage_current_drive_wrapper'], ord('C'), label='mounted drive')
        f.media_status = 0
        f.h.stub(f.elf['storage_check_media_ready'], lambda c: f.media_status,
                 label='declared media readiness')
        f.h.stub(f.elf['dispatch_current_task'], 7, label='requesting task')
        # The loader's one-shot poll (lib/films/files) is a timer service
        # boundary; these tests advance the loader through its periodic tick.
        f.h.stub(f.elf['ui_sys_start_timer'], 1, label='one-shot poll timer boundary')
        f.h.stub(f.elf['ui_sys_stop_timer'], 0, label='one-shot poll timer boundary')
        f.work = []
        def schedule(context):
            f.work.append((context.arg(0), 0))
            return 1
        def schedule_after(context):
            f.work.append((context.arg(0), context.arg(1)))
            return 1
        f.h.stub(f.elf['FM_Work_schedule'], schedule, label='deferred work boundary')
        f.h.stub(f.elf['FM_Work_scheduleAfter'], schedule_after, label='deferred work boundary')
        # lib/cardio's watchdog reads the stock tick clock while a job is live.
        f.h.stub(f.elf['dispatch_elapsed_milliseconds'], 0x10000, label='stock tick clock (ms)')
        device = f.device = f.h.alloc(0x200)
        f.put(device + 0x114, 1)                                  # media present
        f.put(f.elf['storage_context_slot'], device)
        f.put(StockInputs('x70-110').fact('ui_mode'), 3)          # REC
        f.h.write(f.elf['ui_current_operation_status'] + 2 * 70, struct.pack('<H', 4))  # idle live view
        self.poke(f, f.elf['started'], struct.pack('<I', 1))      # FM_BootScreenOn was delivered
        # The queued request enters the storage task. lib/directory then
        # walks its own FAT cursor synchronously, including the media gate
        # between entries. Supply only the stock filesystem operations.
        for name in ('fs_parse_directory_path', 'fs_get_volume_write_state', 'fs_find_fat_path'):
            f.h.stub(f.elf[name], 0, label='mounted FAT directory: ' + name)

        def scan(context):
            if not f.files:
                return 1
            stem, extension = f.files.pop(0).split('.')
            entry = struct.pack('<8s3sB20x', stem.ljust(8).encode('ascii'),
                                extension.encode('ascii'), 0x20)
            context.write(context.arg(0) + CURSOR_ENTRY, entry)
            return 0

        f.h.stub(f.elf['fs_scan_fat_directory'], scan, label='next FAT entry')
        f.h.stub(f.elf['storage_translate_file_status'], lambda c: f.end_status,
                 label='stock directory status translation')

    def tick(self, f):
        f.call(f.elf['run'])

    def pop(self, f, name):
        actual, args = f.queue.pop(0)
        self.assertEqual(actual, name)
        return args

    def listing(self, f, *names, status=6):
        """Serve one queued scan, ending at exhaustion or a declared error."""
        payload = self.pop(f, 'storage_send_request_packet')[0]
        f.files = list(names)
        f.end_status = status
        f.call(f.get(payload), (0 if names else status,))
        self.assertEqual(f.files, [])

    def ready(self, f):
        return f.call(f.elf['FM_FilmFiles_ready'])

    def free_id(self, f):
        return signed(f.call(f.elf['FM_FilmFiles_newId']))

    def host_boundaries(self, f):
        """Observe host transitions without running the stock graphics task."""
        calls = dict(close=[], busy=[], bind=[], rows=[], go=[])
        for symbol, key, argument in (
                ('x70_canvas_host_close', 'close', 0),
                ('x70_canvas_host_busy', 'busy', 1),
                ('bind_list', 'bind', 0),
                ('x70_canvas_host_set_rows', 'rows', 2),
                ('x70_canvas_host_goto_row', 'go', 1)):
            f.h.stub(f.elf[symbol],
                     lambda c, key=key, argument=argument: calls[key].append(c.arg(argument)) or 0,
                     label='observe editor host boundary: ' + symbol)
        return calls

    def test_return_to_list_waits_for_catalog_and_retries(self):
        for f in self.fixtures():
            with self.subTest(build=f.build):
                self.card(f)
                calls = self.host_boundaries(f)
                for state in (WAIT, LISTING, READING, FAILED):
                    self.poke(f, f.elf['FM_filmFiles'], struct.pack('<I', state))
                    f.call(f.elf['to_list'])
                    self.assertEqual(calls['close'], [])
                    self.assertEqual(calls['bind'], [])
                    self.assertEqual(calls['busy'][-1], 1)
                    self.assertEqual(f.get(f.elf['list_pending']), 1)
                # Complete an actual empty listing, then the editor's timer
                # must finish its pending return without another user action.
                self.poke(f, f.elf['FM_filmFiles'], struct.pack('<I', WAIT))
                self.tick(f)
                self.listing(f)
                self.tick(f)
                f.call(f.elf['film_editor_tick'])
                self.assertEqual(calls['close'], [])
                self.assertEqual(calls['bind'], [0])
                self.assertEqual(calls['busy'][-1], 0)
                self.assertEqual(calls['go'], [1])  # SCREEN(LIST)
                self.assertEqual(f.get(f.elf['list_pending']), 0)

    def test_discard_closes_when_the_catalog_is_unavailable(self):
        for f in self.fixtures():
            with self.subTest(build=f.build):
                self.card(f)
                calls = self.host_boundaries(f)
                f.h.stub(f.elf['preview_end'], 0, label='preview restoration UI boundary')
                for state in (WAIT, LISTING, READING, FAILED):
                    self.poke(f, f.elf['FM_filmFiles'], struct.pack('<I', state))
                    self.assertEqual(self.ready(f), 0)
                    # Struct-return ABI: hidden result pointer, then the
                    # host event (screen 7 / DISCARD row 2).
                    event, result = f.h.alloc(28), f.h.alloc(12)
                    f.h.write(event, struct.pack('<7I', 0, 7, 2, 0, 1, 0, 0))
                    self.poke(f, f.elf['film_editor'], struct.pack('<i', 6))  # EXIT
                    f.call(f.elf['on_activate'], (result, event))
                    self.assertEqual(len(calls['close']), 1)
                    self.assertEqual(calls['busy'], [], 'DISCARD must not wait behind busy')
                    self.assertEqual(f.get(f.elf['film_editor']), 0)  # LIST, overlay closed
                    self.assertEqual(f.get(f.elf['list_pending']), 0)
                    self.assertEqual(self.free_id(f), UNKNOWN)
                    calls['close'].clear()

    def test_entry_waits_before_binding_the_catalog(self):
        for f in self.fixtures():
            with self.subTest(build=f.build):
                self.card(f)
                calls = self.host_boundaries(f)
                f.h.stub(f.elf['x70_canvas_open_host'], 0, label='mount editor host boundary')
                f.h.stub(f.elf['x70_menu_close'], 0, label='stock menu close boundary')
                f.h.stub(f.elf['x70_picker_ready'], 1, label='picker first highlight boundary')
                # The declared command's run does what activate did.
                f.call(f.elf['editor_run'], (0,))
                for _ in range(3):
                    f.call(f.elf['film_editor_tick'])
                self.assertEqual(calls['close'], [])
                self.assertEqual(calls['bind'], [], 'Do not snapshot a partially loaded catalog')
                self.assertEqual(calls['busy'][-1], 1)
                self.assertEqual(f.get(f.elf['entry_list_pending']), 1)
                self.tick(f)
                self.listing(f)
                self.tick(f)
                f.call(f.elf['film_editor_tick'])
                self.assertEqual(calls['close'], [])
                self.assertEqual(calls['bind'], [0])
                self.assertEqual(calls['busy'][-1], 0)
                self.assertEqual(f.get(f.elf['entry_list_pending']), 0)

if __name__ == '__main__':
    unittest.main()
