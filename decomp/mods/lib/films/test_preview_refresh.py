"""Same-ID refresh publishes complete recipe groups through native builders."""
import unittest

from elftools.elf.elffile import ELFFile

from decomp.mods.lib.tests import card_film_fixture as cards


class PreviewRefresh(cards.CardFixture, unittest.TestCase):
    def test_pending_refresh_survives_other_films_and_publishes_all_groups(self):
        for f in self.fixtures():
            self.load(f, 0, 200, '200.JSN',
                                '{"name":"Chrome","base":"classic-chrome"}')
            self.publish(f, 1)
            f.dev = f.h.alloc(0x2000)
            f.options(200)
            serialized = f.dev + 0x268
            configuration = serialized + 0x101c
            reference = f.h.alloc(0x180, data=bytes([31]) * 0x180)
            for address in (0x109aca4, 0x109ad44, 0x109af18, 0x109b7c8):
                f.call(address, (f.dev, reference))
            expected = f.h.read(reference, 0x180)
            with (f.build / 'mods.elf').open('rb') as stream:
                symbol, = ELFFile(stream).get_section_by_name('.symtab').get_symbol_by_name(
                    'film_publish_recipe_refresh')
                publish = symbol['st_value']
                stream.seek(0)
                symbol, = ELFFile(stream).get_section_by_name('.symtab').get_symbol_by_name(
                    'film_refresh_cached_recipe')
                refresh_cache = symbol['st_value']
            sent = []
            # The driver boundary observes the prepared request; native stock
            # serialization above and the mod's publication run unmodified.
            f.h.stub(0x1096354, lambda context: sent.append(
                (context.arg(0), context.arg(1))) or 0)
            f.h.write(configuration, bytes([31]) * 0x180)
            f.call(publish, (serialized, 0x20000))
            self.assertEqual(sent[-1], (serialized, 0x20000))
            self.assertEqual(f.h.read(configuration, 0x180), bytes([31]) * 0x180)
            request = self.addr(f, 'film_request_recipe_refresh')
            pending = self.addr(f, 'film_recipe_refresh_pending')
            f.call(request, (200,))
            self.assertEqual(f.call(pending, (200,)), 1)
            snapshot = f.h.alloc(0x100)
            f.put(snapshot + 0x58, 200)
            f.put(0x17977fc, 200)  # dcf_status_snapshot.value_58: unchanged ID
            f.h.write(0x15f8447, b'\x20')  # preserve unrelated change flags
            f.h.write(0x15f8450, b'\x00')  # normal processing admission disabled
            f.call(refresh_cache, (snapshot,))
            self.assertEqual(f.h.read(0x15f8447, 1), b'\x20')
            f.h.write(0x15f8450, b'\x80')
            f.call(refresh_cache, (snapshot,))
            self.assertEqual(f.h.read(0x15f8447, 1), b'\x21')
            self.assertEqual(f.call(pending, (200,)), 1)
            f.options(0)
            f.call(publish, (serialized, 0x20000))
            self.assertEqual(sent[-1], (serialized, 0x20000))
            self.assertEqual(f.call(pending, (200,)), 1)
            f.options(200)
            f.call(publish, (serialized, 0x20000))
            self.assertEqual(sent[-1], (serialized, 0x01720000))
            self.assertEqual(f.h.read(configuration, 0x180), expected)
            self.assertEqual(f.call(pending, (200,)), 0)

    def test_request_made_during_publication_stays_pending(self):
        for f in self.fixtures():
            self.load(f, 0, 200, '200.JSN', '{"name":"Chrome","base":"classic-chrome"}')
            self.publish(f, 1)
            with (f.build/'mods.elf').open('rb') as stream:
                symbols = {s.name: s['st_value'] for s in
                           ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}
            request, pending = symbols['film_request_recipe_refresh'], symbols['film_recipe_refresh_pending']
            refresh = symbols['refresh_film']
            f.dev = f.h.alloc(0x2000)
            f.options(200)
            f.call(request, (200,))
            # Another edit of the same film lands while the old recipe is being published.
            edits = [1]
            f.h.stub(0x1096354, lambda context: edits.pop() and context.write(
                refresh, (context.u32(refresh) + 0x10000).to_bytes(4, 'little')) if edits else 0)
            f.call(symbols['film_publish_recipe_refresh'], (f.dev + 0x268, 0))
            self.assertEqual(f.call(pending, (200,)), 1)
            f.call(symbols['film_publish_recipe_refresh'], (f.dev + 0x268, 0))
            self.assertEqual(f.call(pending, (200,)), 0)

    def test_visibility_refresh_matches_effective_scan_identity(self):
        facts = self.consts()
        field = facts['FILM_NATIVE_VALUE_ADDRESS']
        for f in self.fixtures():
            symbols = f._mod_symbols(('film_publish_recipe_refresh', 'film_recipe_refresh_pending',
                                      'film_set_hidden', 'refresh_processing', 'x70_menu_post',
                                      'ui_input_settings', 'ui_apply_record_params_after_avout'))
            publish = symbols['film_publish_recipe_refresh']
            pending = symbols['film_recipe_refresh_pending']
            refresh = symbols['refresh_processing']
            posted, applied = [], []
            f.h.stub(symbols['x70_menu_post'], lambda cpu: posted.append(cpu.arg(0)) or 0,
                     label='Record UI callbacks for the catalog change')
            f.h.stub(symbols['ui_apply_record_params_after_avout'],
                     lambda cpu: applied.append(cpu.u32(field)) or 0,
                     label='Observe the live processing request and stored film')
            f.h.stub(0x1096354, 0, label='Observe publication without the image pipeline consumer')
            f.dev = f.h.alloc(0x2000)
            f.put(symbols['ui_input_settings'], 0x23)
            for offset, mono in enumerate((7, 9, 8, 10)):
                acros = facts['FILM_ACROS_FIRST'] + offset
                # Drain the boot post on ACROS. Stock can then select MONOCHROME
                # without publishing a catalog. Hiding it maps back to the same
                # ACROS ID, but the live processing still needs to change.
                f.put(field, acros)
                self.assertEqual(f.call(symbols['film_set_hidden'], (mono, 0)), 0)
                f.call(refresh)
                self.assertEqual(applied, [])
                f.put(field, mono)
                for hide in (1, 0):
                    posted.clear()
                    self.assertEqual(f.call(symbols['film_set_hidden'], (mono, hide)), 0)
                    self.assertEqual(posted.count(refresh), 1)
                    f.call(refresh)
                    self.assertEqual(applied, [mono])
                    applied.clear()
                    self.assertEqual(f.get(field), mono)
                    self.assertEqual(f.call(pending, (mono,)), 1)
                    f.options(0)
                    f.call(publish, (f.dev + 0x268, 0))
                    self.assertEqual(f.call(pending, (mono,)), 1)
                    f.options(mono)
                    if hide:
                        self.assertEqual(f.get(f.dev + 0x114), acros)
                    f.call(publish, (f.dev + 0x268, 0))
                    self.assertEqual(f.call(pending, (mono,)), 0)

            # Movie mode suppresses the stock rebuild. Returning to stills
            # restores the selection without a catalog publication. Showing
            # that variant again must undo the mapping applied on return.
            mono = 10
            f.put(symbols['ui_input_settings'], 0x2c)
            posted.clear()
            self.assertEqual(f.call(symbols['film_set_hidden'], (mono, 1)), 0)
            self.assertEqual(posted.count(refresh), 1)
            f.call(refresh)
            self.assertEqual(applied, [])
            self.assertEqual(f.call(pending, (mono,)), 0)
            f.put(symbols['ui_input_settings'], 0x23)
            f.options(mono)
            self.assertEqual(f.get(f.dev + 0x114), facts['FILM_ACROS_FIRST'] + 3)
            posted.clear()
            self.assertEqual(f.call(symbols['film_set_hidden'], (mono, 0)), 0)
            self.assertEqual(posted.count(refresh), 1)
            f.call(refresh)
            self.assertEqual(applied, [mono])
            self.assertEqual(f.get(field), mono)
            self.assertEqual(f.call(pending, (mono,)), 1)


if __name__ == '__main__':
    unittest.main()
