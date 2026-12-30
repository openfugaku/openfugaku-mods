"""A choice redraw waits for the stock cursor to return to its owner row."""
import json
import os
from pathlib import Path
import unittest
from elftools.elf.elffile import ELFFile

from . import test_pages as base


class DeferredChoiceRedrawTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        supplied = os.environ.get('X70_MENU_DEFERRED_REDRAW_BUILD')
        cls.build = Path(supplied) if supplied else base.modtest.runtime(base.LIB / 'tests/deferred-redraw-probe')
        cls.manifest = json.loads((cls.build / 'manifest.json').read_text())
        with (cls.build / 'mods.elf').open('rb') as stream:
            cls.symbols = {
                symbol.name: symbol['st_value']
                for symbol in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()
            }

    def setUp(self):
        base.PagesTests.setUp(self)
        self.queued = []
        self.h.stub(self.symbols['x70_menu_post'],
                    lambda context: self.queued.append(context.arg(0)) or 0,
                    label='Observe deferred UI callback delivery')
    call = base.PagesTests.call
    init = base.PagesTests.init
    put = base.PagesTests.put
    get = base.PagesTests.get
    var = base.PagesTests.var
    node = base.PagesTests.node
    event = base.PagesTests.event
    def tearDown(self):
        self.h.board.close()

    def open_choice(self):
        if not self.initialized:
            self.init()
        shooting = self.symbols['ui_shooting_menu_node']
        row = next(row for row in range(64)
                   if self.call('x70_menu_row_item', shooting, row) == self.symbols['deferred_page'])
        self.put(0xc90900, shooting)
        self.put(0xc90908, row)
        self.put(0xc9090c, row)
        self.put(0xc90910, row + 1)
        self.put(0xc90918, row + 1)
        self.put(0xc9091c, row + 1)
        self.put(0xc91c60, 1)
        self.put(0xc91c68, 1)
        self.event(0x10)
        self.assertEqual(self.get(0xc90900), self.node('deferred_page'))
        self.event(0x10)
        self.assertEqual(self.get(0xc90900), self.node('deferred_choice'))

    def pending(self):
        return self.get(self.symbols['choice_redraw_pending'])

    def change_choice(self, value):
        self.call('deferred_changed', value)
        self.assertEqual(self.var('deferred_value'), value)
        self.assertEqual(self.var('deferred_changes'), 1)
        self.assertEqual(self.pending(), self.symbols['deferred_choice'])

    def test_stock_parent_rebuilds_its_scene_instead_of_replaying_the_popup(self):
        self.init()
        self.put(0xc90900, 0xa9cc2c)
        self.put(0xc91c68, 1)
        node = self.node('deferred_stock_choice')
        self.put(0xc90900, node)
        self.call('deferred_stock_changed', 1)
        self.assertEqual(self.pending(), self.symbols['deferred_stock_choice'])
        owner = self.get(node + 0x14)
        self.put(0xc90900, owner)
        rows = self.get(owner + 0x18)
        index = next(index for index in range(64)
                     if self.get(rows + index * 8) == 0x121)
        self.put(0xc90908, index)
        commands = []
        self.h.stub(self.symbols['overlay_current_event_id'], 0x186,
                    label='Declared current stock movie-menu scene')
        self.h.stub(self.symbols['ui_notify_record_event'],
                    lambda context: commands.append((context.arg(0), context.arg(1))) or 0,
                    label='Observe native scene command queue')
        self.assertEqual(len(self.queued), 1)
        self.call(self.queued[0])
        self.assertEqual(self.pending(), 0)
        self.assertEqual(commands, [(0x40e, 0)])

    def test_request_waits_for_popup_close_and_drains_once_on_owner_row(self):
        self.open_choice()
        before = self.commands.count(0x410)

        self.change_choice(1)
        self.assertNotEqual(self.pending(), 0)

        # A snapshot while the popup remains current is not its close edge.
        self.call('x70_menu_snapshot_report_destination')
        self.assertNotEqual(self.pending(), 0)
        self.assertEqual(self.commands.count(0x410), before)

        self.event(0x11)
        self.assertEqual(self.get(0xc90900), self.node('deferred_page'))
        self.assertEqual(self.pending(), 0)
        self.assertEqual(self.commands.count(0x410), before + 1)

        # The one-shot request cannot issue a second redraw on a later snapshot.
        self.call('x70_menu_snapshot_report_destination')
        self.assertEqual(self.commands.count(0x410), before + 1)

    def test_callback_after_returned_owner_snapshot_drains_once_on_ui_queue(self):
        self.open_choice()
        self.event(0x11)
        owner = self.node('deferred_page')
        self.assertEqual(self.get(0xc90900), owner)
        self.assertEqual(
            self.call('x70_menu_row_item', owner, self.get(0xc90908)),
            self.symbols['deferred_choice'],
        )
        before = self.commands.count(0x410)

        # The stock choice callback can arrive after its popup already
        # returned to the still-selected owner row. No later snapshot is
        # required: the posted UI callback finishes this late request.
        self.call('deferred_changed', 1)
        self.assertEqual(self.pending(), self.symbols['deferred_choice'])
        self.assertEqual(self.commands.count(0x410), before)
        self.assertEqual(len(self.queued), 1)
        self.call(self.queued[0])
        self.assertEqual(self.pending(), 0)
        self.assertEqual(self.commands.count(0x410), before + 1)
        self.call('x70_menu_snapshot_report_destination')
        self.assertEqual(self.commands.count(0x410), before + 1)

    def test_callback_after_returned_owner_row_refuses_different_row(self):
        self.open_choice()
        self.event(0x11)
        owner = self.node('deferred_page')
        self.put(0xc90908, 1)
        self.assertEqual(
            self.call('x70_menu_row_item', owner, self.get(0xc90908)),
            self.symbols['deferred_other'],
        )
        before = self.commands.count(0x410)

        self.call('deferred_changed', 1)
        self.assertEqual(self.pending(), 0)
        self.call('x70_menu_snapshot_report_destination')
        self.assertEqual(self.commands.count(0x410), before)

    def test_request_is_discarded_if_close_does_not_select_its_owner_row(self):
        self.open_choice()
        self.change_choice(1)

        # Model the completed stock transition to a sibling row. The snapshot
        # hook must not redraw for a choice whose owner row is no longer active.
        self.put(0xc90900, self.node('deferred_page'))
        self.put(0xc90908, 1)
        before = self.commands.count(0x410)
        self.call('x70_menu_snapshot_report_destination')
        self.assertEqual(self.pending(), 0)
        self.assertEqual(self.commands.count(0x410), before)
