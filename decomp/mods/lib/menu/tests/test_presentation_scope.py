"""Alternative list presentation preserves native cursors and alias contexts."""
import unittest
from elftools.elf.elffile import ELFFile
from . import test_pages as base


class PresentationScopeTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = base.modtest.runtime(str(base.LIB/'tests/presentation-probe'))
        cls.manifest = base.modtest.load_manifest(cls.build)
        with (cls.build/'mods.elf').open('rb') as stream:
            cls.symbols = {s.name:s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}
    setUp = base.PagesTests.setUp
    tearDown = base.PagesTests.tearDown
    call = base.PagesTests.call
    put = base.PagesTests.put
    get = base.PagesTests.get
    var = base.PagesTests.var
    node = base.PagesTests.node

    def test_shared_scopes_activate_refresh_and_release_without_native_navigation(self):
        # A presenter runs the opener's activate itself (x70_menu_activate),
        # and only a page that paints itself (.draw) stays on stock's card.
        self.call('x70_menu_shooting_init')
        self.call('FM_Presentation_testInit')
        self.assertEqual(self.var('x70_menu_status'), 0)
        first, second = (self.symbols['presented_' + name] for name in ('first', 'second'))
        self.assertEqual(self.call('x70_menu_page_presentable', first), 1)
        self.assertEqual(self.call('x70_menu_page_presentable', self.symbols['native_page']), 0)
        before = self.h.read(0xc90900, 0x136c)
        posts = list(self.posts)
        detail = self.symbols['presented_detail']
        for context, opener in ((1, first), (2, second)):
            generation = self.call('x70_menu_page_presentation_generation')
            inactive = self.var('presentation_inactive')
            self.assertEqual(self.call('x70_menu_activate', opener, 0), 0)  # OPEN
            self.assertEqual(self.call('x70_menu_page_present', opener), 0)
            self.assertEqual(self.call('x70_menu_page_focus'), 0)
            self.call('x70_menu_page_present_focus', detail)
            self.assertEqual(self.call('x70_menu_page_focus'), detail)
            self.assertEqual(self.call('x70_menu_page_context'), context)
            self.assertEqual(self.call('x70_menu_page_opener'), opener)
            self.assertEqual(self.call('x70_menu_page_present', opener), 0xfffffff0)
            self.call('presentation_apply', context + 1)
            self.assertEqual(self.get(self.symbols['presentation_values'] + context * 4), context + 1)
            self.call('presentation_hide')
            self.assertEqual(self.call('presentation_detail_visible'), 0)
            self.assertGreater(self.call('x70_menu_page_presentation_generation'), generation)
            other = second if opener == first else first
            self.assertEqual(self.call('x70_menu_page_present_end', other), 0xffffffea)
            self.assertEqual(self.call('x70_menu_page_context'), context)
            self.assertEqual(self.call('x70_menu_page_present_end', opener), 0)
            self.assertEqual(self.call('x70_menu_page_context'), 0)
            self.assertEqual(self.var('presentation_inactive'), inactive + 1)
        self.assertEqual(self.var('presentation_entries'), 6)
        self.assertEqual(self.h.read(0xc90900, 0x136c), before)
        self.assertEqual(self.posts, posts)
