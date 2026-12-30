"""Focalized UI's exclusive display session state: ownership, lifecycle and frames presented."""
from pathlib import Path
import struct


GL_CLOSED, GL_OPENING, GL_RUNNING, GL_CLOSING, GL_FAILED = range(5)
GL_STATS_FLIPS_OFFSET = 16


_MEMBER_NAMES = ('stats', 'session_state', 'targets', 'flip')
_MEMBER_OFFSETS = struct.Struct('<4I')


def _symbol_table(elf):
    """Read only the GL display symbols from the linked ELF symbol table."""
    table = elf.get_section_by_name('.symtab')
    if table is None:
        raise ValueError('Focalized UI build lacks a symbol table')
    if elf.elfclass == 32:
        symbol = struct.Struct(('<' if elf.little_endian else '>') + 'IIIBBH')
    elif elf.elfclass == 64:
        symbol = struct.Struct(('<' if elf.little_endian else '>') + 'IBBHQQ')
    else:
        raise ValueError('Focalized UI build uses an unsupported ELF class')
    if table['sh_entsize'] != symbol.size:
        raise ValueError('Focalized UI build has an unexpected symbol entry size')
    raw = table.data()
    if len(raw) % symbol.size:
        raise ValueError('Focalized UI build has a truncated symbol table')
    strings = elf.get_section(table['sh_link']).data()
    required = {b'FM_FocalRenderer_display', b'FM_GLDisplay_memberOffsets', b'compositor',
                b'FM_FocalRenderer_presentedAssetsPending'}
    values = {}
    for offset in range(0, len(raw), symbol.size):
        row = symbol.unpack_from(raw, offset)
        name_offset = row[0]
        if elf.elfclass == 32:
            value, size, shndx = row[1], row[2], row[5]
        else:
            value, size, shndx = row[4], row[5], row[3]
        if not name_offset:
            continue
        if name_offset >= len(strings):
            raise ValueError('Focalized UI build has an invalid symbol name offset')
        end = strings.find(b'\0', name_offset)
        if end < 0:
            raise ValueError('Focalized UI build has an unterminated symbol name')
        name = strings[name_offset:end]
        if name in required:
            values[name.decode('ascii')] = (value, size, shndx)
            if values.keys() >= {name.decode('ascii') for name in required}:
                break
    return values


def _member_addresses(offsets, display, compositor, assets_pending):
    """Resolve the observed members from a display base and its offset table."""
    return {
        **{name: display + offset for name, offset in zip(_MEMBER_NAMES, offsets, strict=True)},
        'compositor': compositor,
        'FM_FocalRenderer_presentedAssetsPending': assets_pending,
    }


def _offsets_from_elf(elf, values):
    address, size, shndx = values['FM_GLDisplay_memberOffsets']
    if size < _MEMBER_OFFSETS.size:
        raise ValueError('Focalized UI build has a truncated display member table')
    section = elf.get_section(shndx)
    start = address - section['sh_addr']
    return _MEMBER_OFFSETS.unpack_from(section.data(), start)


def _display_addresses(elf):
    values = _symbol_table(elf)
    offsets = _offsets_from_elf(elf, values)
    return _member_addresses(offsets, values['FM_FocalRenderer_display'][0],
                             values['compositor'][0],
                             values['FM_FocalRenderer_presentedAssetsPending'][0])


class FocalizedUIDisplay:
    """Observe GL's published session and presented-frame counter."""

    def __init__(self, addresses):
        observed = (*_MEMBER_NAMES, 'compositor', 'FM_FocalRenderer_presentedAssetsPending')
        missing = set(observed) - set(addresses)
        if missing:
            raise ValueError('Focalized UI build lacks display symbols: '+', '.join(sorted(missing)))
        self.symbols = {name: int(addresses[name]) for name in observed}
        self._observed_ownership = 0
        self._observed_session_state = None
        self._session_generation = 0

    @classmethod
    def from_build(cls, build, manifest):
        selected = {row['name'] for row in manifest.get('mods', [])}
        if 'focalized-ui' not in selected:
            return None
        availability = {row['name']: row['available']
                        for row in manifest.get('availability', [])}
        if availability.get('focalized-ui') is not True:
            return None
        from elftools.elf.elffile import ELFFile
        path = Path(build)/'mods.elf'
        with path.open('rb') as stream:
            addresses = _display_addresses(ELFFile(stream))
        return cls(addresses)

    @classmethod
    def member_addresses(cls, symbols, board, display='FM_FocalRenderer_display'):
        """Read a display's member addresses from an installed runtime image."""
        offsets = _MEMBER_OFFSETS.unpack(board.read_memory(
            int(symbols['FM_GLDisplay_memberOffsets']), _MEMBER_OFFSETS.size, 0))
        return _member_addresses(offsets, int(symbols[display]),
                                 int(symbols['compositor']),
                                 int(symbols['FM_FocalRenderer_presentedAssetsPending']))

    @classmethod
    def from_symbols(cls, symbols, board, display='FM_FocalRenderer_display'):
        """Construct from the resolved symbols returned by an emulator test install."""
        return cls(cls.member_addresses(symbols, board, display))

    @staticmethod
    def _word(board, address):
        return int.from_bytes(board.read_memory(address, 4, 0), 'little')

    def session_state(self, board):
        return self._word(board, self.symbols['session_state'])

    def _observe_session_state(self, board):
        state = self.session_state(board)
        ownership = self._word(board, self.symbols['compositor'])
        if ownership and not self._observed_ownership:
            self._session_generation += 1
        self._observed_ownership = ownership
        self._observed_session_state = state
        return state

    def session_generation(self, board):
        """Track exclusive sessions from GL's published lifecycle state."""
        self._observe_session_state(board)
        return self._session_generation

    def minimum_frame_count(self, board, frames, generation):
        """Reset a prior frame baseline after GL closes and opens a new session."""
        if generation != self.session_generation(board):
            return 0
        return frames

    def owns_display(self, board):
        self._observe_session_state(board)
        return self._word(board, self.symbols['compositor']) in (1, 2, 3)

    def assets_pending(self, board):
        """Whether the last presented frame contains missing assets."""
        return self._word(board, self.symbols['FM_FocalRenderer_presentedAssetsPending']) != 0

    def frame_count(self, board):
        """Count displayed frames; a rendered back buffer is still pending."""
        stats = board.read_memory(self.symbols['stats'], GL_STATS_FLIPS_OFFSET + 4, 0)
        return int.from_bytes(stats[GL_STATS_FLIPS_OFFSET:GL_STATS_FLIPS_OFFSET + 4], 'little')

    def retained_scanout(self, board, scanout):
        """Prove that the retained renderer wrote the selected front buffer."""
        # FM_GLDisplay_presentRetained exports directly to the shown target,
        # then queues that same target for the next flip. Ordinary rendering
        # acquires a target other than the shown one.
        width, height, buffers, frames, flips = struct.unpack(
            '<5I', board.read_memory(self.symbols['stats'], 20, 0))
        flip = self._word(board, self.symbols['flip'])
        shown, pending = flip & 3, (flip >> 3) & 3
        if not frames or flips or not flip & 4 or shown >= min(buffers, 2) or pending != shown:
            return None
        target = self._word(board, self.symbols['targets'] + shown * 4) & 0x3fffffff
        planes = [plane for plane in scanout.get('graphics', []) if plane.get('visible', True)]
        if not target or len(planes) != 1:
            return None
        plane = planes[0]
        if (plane.get('source') == hex(target) and plane.get('origin') == [0, 0]
                and plane.get('layer') == 1 and plane.get('channel') == 0
                and plane.get('alpha_field') == 128 and plane.get('width') == width
                and plane.get('height') == height and plane.get('stride_bytes') == width * 4):
            return plane['source']
        return None

    def presented_after(self, board, frames):
        """GL is running and has presented a frame after `frames`."""
        return (self.owns_display(board) and self._observe_session_state(board) == GL_RUNNING
                and self.frame_count(board) > frames)
