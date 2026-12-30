"""Compiled policy regression for the AF movie-entry bank left in stock state."""
import argparse
import json
import os
from pathlib import Path
import unittest

from elftools.elf.elffile import ELFFile

ROOT = Path(__file__).resolve().parents[4]
from decomp.mods.lib.tests import modtest
from tools.emulator.prepare.camera_run import resolve
from tools.emulator.prepare.harness import FirmwareHarness
from tools.firmware_registry import firmware_for_source


class ModeRefresh(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.shared('x70-release')

    def setUp(self):
        self.manifest = json.loads((self.build/'manifest.json').read_text())
        with (self.build/'mods.elf').open('rb') as stream:
            self.symbols = {symbol.name: symbol['st_value'] for symbol in
                            ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}
        self.harness = FirmwareHarness(profile=resolve(firmware_for_source(__file__)).firmware,
            sections=('kernel0', 'section4', 'section5'), ram_fixture=(),
            payloads=[(int(region['address'], 16), (self.build/region['file']).read_bytes())
                      for region in self.manifest['regions']])
        self.events, self.refreshed = [], []
        self.event_status = 0
        def event(context):
            self.events.append((context.arg(0), context.arg(1)))
            return self.event_status
        self.harness.stub(0x8faf8c, event, label='Observe queued UI event; no UI execution')
        self.harness.stub(self.symbols['FM_Development_refreshMovieLog'],
            lambda context: self.refreshed.append(self.word('ui_input_settings')) or 0,
            label='Observe queued policy refresh without image hardware')
        self.call('f_log_ask_for_film', ())

    def word(self, name):
        return int.from_bytes(self.harness.read(self.symbols[name], 4), 'little')

    def call(self, name, arguments):
        result = self.harness.call(self.symbols[name], arguments, max_instructions=100000,
                                   record_stores=True)
        self.assertTrue(result['returned'] and not result['failure'], result['failure'])
        return result['return_value']

    def test_movie_transition_refreshes_after_publishing_the_new_mode(self):
        for enabled, previous, mode, queued in ((0, 33, 44, False), (1, 33, 44, True),
                                               (1, 44, 33, True), (1, 33, 35, False),
                                               (1, 44, 44, False)):
            self.call('f_log_set_enabled', (enabled,))
            self.call('ui_input_set_record_mode', (previous,))
            self.events.clear()
            self.call('film_movie_publish_record_mode', (mode,))
            self.assertEqual(self.word('ui_input_settings'), mode)
            self.assertEqual(self.word('f_log_enabled'), enabled)
            self.assertEqual(len(self.events), int(queued))
            if queued:
                self.call('x70_menu_internal_posted', self.events[0])
                self.assertEqual(self.refreshed[-1], mode)
        for address, expected in ((0x911334, 0xebffa7a6), (0x1045cb8, 0xebe2d545)):
            hook = next(word for word in self.manifest['words'] if int(word['address'], 16) == address)
            self.assertEqual(int(hook['old'], 16), expected)

    def test_enqueue_failure_is_reported_without_changing_the_new_mode(self):
        self.call('f_log_set_enabled', (1,))
        self.call('ui_input_set_record_mode', (33,))
        self.event_status = 1
        self.call('film_movie_publish_record_mode', (44,))
        self.assertEqual(self.word('ui_input_settings'), 44)
        self.assertEqual(self.word('f_log_mode_refresh_status'), 0xfffffffb)
        self.assertEqual(self.refreshed, [])


if __name__ == '__main__':
    unittest.main(verbosity=2)
