"""Passively record Focal renderer data from an XPP emulator run."""

from contextlib import contextmanager
import struct

from capstone import Cs, CS_ARCH_ARM, CS_MODE_ARM, CS_MODE_THUMB
from capstone.arm_const import ARM_INS_BL, ARM_INS_BLX
from elftools.elf.elffile import ELFFile

from tools.focalized_ui.xpp_confirmation_fixture import (
    _DIALOG_BYTES, _MENU_NODE_BYTES, write_fixture,
)
from tools.focalized_ui.xpp_glyph_fixture import PAGE, PAGES, _COUNT_OFFSET, encode


_MENU_CALLERS = (
    'MenuListPage', 'Focalized_MenuRows_next',
    'Focalized_MenuRows_fill', 'Focalized_MenuRows_rewind', 'MenuRows',
    'Focalized_resolveNode', 'Focalized_MenuRows_value',
)
_MENU_ROUTINES = ('FM_Menu_getNode', 'FM_Menu_getChildNode', 'FM_Action_get')
_CACHED_ALIAS = 0x40000000
_GLYPH_CACHE_BUFFER = 4  # FM_FOCAL_BUFFER_GLYPH_CACHE


class XppCapture:
    def __init__(self, path, *, page_id=None):
        self.page_id = page_id
        self.page = None
        self.children = {}
        self.actions = {}
        self.cache_address = 0
        self.pending = {}
        self.return_points = set()
        with path.open('rb') as binary:
            elf = ELFFile(binary)
            table = {symbol.name: symbol for symbol in elf.get_section_by_name('.symtab').iter_symbols()}
            routines = ('FM_FocalHost__reserve', 'FM_FocalHostProvider_release')
            callers = ('create_storage',)
            self.dialog_address = None
            if page_id is not None:
                routines += _MENU_ROUTINES
                callers += _MENU_CALLERS
                dialog = table['xpp_focal_confirm_dialog']
                if dialog['st_size'] != _DIALOG_BYTES:
                    raise ValueError('unsupported XPP confirmation object size')
                self.dialog_address = dialog['st_value']
            self.routines = {table[name]['st_value'] & ~1: name for name in routines}
            self.glyph_probe = table['FM_FocalRenderer_glyphFrameProbe']['st_value']
            self.assets_pending = table['FM_FocalRenderer_presentedAssetsPending']['st_value']
            for name in callers:
                if name not in table:
                    continue
                symbol = table[name]
                pointer = symbol['st_value']
                address = pointer & ~1
                section = elf.get_section(symbol['st_shndx'])
                offset = address - section['sh_addr']
                code = section.data()[offset:offset + symbol['st_size']]
                decoder = Cs(CS_ARCH_ARM, CS_MODE_THUMB if pointer & 1 else CS_MODE_ARM)
                decoder.skipdata = True
                self.return_points.update(
                    ins.address + ins.size for ins in decoder.disasm(code, address)
                    if ins.id in (ARM_INS_BL, ARM_INS_BLX))

    @contextmanager
    def observe(self, board):
        """Drive the board normally inside this scope, collecting only reads."""
        native_run = board.run
        points = self.return_points | self.routines.keys()
        points = sorted(points | {pc | _CACHED_ALIAS for pc in points})

        def run(limit):
            end = board.instructions + limit
            while board.instructions < end:
                stopped = native_run(end - board.instructions)
                event = board.native.instruction_event()
                if event is None:
                    return stopped
                core, pc = event
                try:
                    self._observe(board, core, pc & ~_CACHED_ALIAS)
                finally:
                    board.native.instruction_resume(core, pc)
            return False

        for core in (0, 1):
            board.native.instruction_points(core, points)
        board.run = run
        try:
            yield
        finally:
            board.run = native_run
            for core in (0, 1):
                board.native.instruction_points(core, [])
            self.pending.clear()

    def _observe(self, board, core, pc):
        from fujimod.emulator import registers as r

        cpu = board.cpus[core]
        name = self.routines.get(pc)
        if name is not None:
            arg = cpu.reg_read(r.R0)
            if name == 'FM_FocalHostProvider_release':
                if arg == self.cache_address:
                    self.cache_address = 0
                return
            ret = cpu.reg_read(r.LR) & ~(_CACHED_ALIAS | 1)
            if ret not in self.return_points or (core, ret) in self.pending:
                return
            if (name in ('FM_Menu_getNode', 'FM_Menu_getChildNode') and arg != self.page_id or
                    name == 'FM_FocalHost__reserve' and arg != _GLYPH_CACHE_BUFFER):
                return
            self.pending[core, ret] = name, arg, cpu.reg_read(r.R1), cpu.reg_read(r.R2)
            return
        pending = self.pending.pop((core, pc), None)
        if pending is None:
            return
        name, arg, second, third = pending
        result = cpu.reg_read(r.R0)
        if name == 'FM_FocalHost__reserve':
            self.cache_address = result
        elif result == 0:
            if name == 'FM_Menu_getNode':
                self.page = bytes(board.read_memory(second, _MENU_NODE_BYTES, core))
            elif name == 'FM_Menu_getChildNode':
                self.children[second] = bytes(board.read_memory(third, _MENU_NODE_BYTES, core))
            else:
                self.actions[arg] = bytes(board.read_memory(second, 12, core))

    def glyphs_ready(self, board):
        sequence, blanks, glyphs = struct.unpack('<III', board.read_physical(self.glyph_probe, 12))
        return bool(self.cache_address and sequence and glyphs and not blanks and
                    board.read_physical(self.cache_address, 4) != bytes(4) and
                    board.read_physical(self.assets_pending, 4) == bytes(4))

    def _glyph_cache(self, board):
        if not self.glyphs_ready(board):
            raise ValueError('the XPP frame glyphs are still pending')
        cache = board.read_physical(self.cache_address, _COUNT_OFFSET + 4)
        pages_address, = struct.unpack_from('<I', cache)
        if not pages_address:
            raise ValueError('the XPP glyph cache has no external coverage pages')
        pages = board.read_physical(pages_address, PAGES * PAGE * PAGE)
        return cache, pages

    def glyph_fixture(self, board):
        """Encode glyphs from the paused render session's coverage pages."""
        return encode(*self._glyph_cache(board))

    def write_confirmation(self, board, output, **layout):
        """Write the browser inputs while the settled confirmation is visible."""
        if self.dialog_address is None:
            raise ValueError('this capture was started for renderer data only')
        if self.page is None:
            raise ValueError(f'no observed page {self.page_id:#x}')
        cache, pages = self._glyph_cache(board)
        dialog = board.read_physical(self.dialog_address, _DIALOG_BYTES)
        write_fixture(self.page, self.children, self.actions, dialog, cache, pages,
                      output, page_id=self.page_id, **layout)
