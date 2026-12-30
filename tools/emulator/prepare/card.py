"""Thin client of the Rust session's native SD medium and FAT view."""
import io
import json
from collections.abc import Mapping

MAX_FILE_BYTES = 64 * 1024 * 1024
# One range read of a file stream: large enough that a movie's index and a
# picture each come in one call, small against the whole-file bound.
STREAM_CHUNK_BYTES = 4 * 1024 * 1024

class CardUnavailable(ValueError):
    pass

class CardBusy(ValueError):
    pass

class CardChanged(ValueError):
    pass

class InvalidFile(ValueError):
    pass


def storage_kind(model):
    """The `native_storage_nodes` key a native node fills, or None.

    `sd-host` names the node that holds the body's SD card slot. That is the SD host, unless the
    body wires its slot to a card bridge on the SATA host: then the bridge holds the card and the
    SD host is left with an empty slot."""
    kind = model.get('kind')
    if kind == 'sata-host' and 'card_bridge' in (model.get('options') or {}):
        return 'sd-card-bridge'
    return kind if kind in ('sd-host', 'sdio-host', 'nand') else None


def storage_nodes(named_models):
    """`native_storage_nodes` for (name, model) pairs, first node of each kind."""
    nodes = {}
    for name, model in named_models:
        kind = storage_kind(model)
        if kind is not None:
            nodes.setdefault(kind, name)
    bridge = nodes.pop('sd-card-bridge', None)
    if bridge is not None:
        nodes['sd-host'] = bridge
    return nodes


def normalize_files(files):
    from fujimod._native.emulator import normalize_card_files
    return normalize_card_files(list(files))


def normalize_preload_files(files):
    """Validate caller-owned path/byte pairs and normalize them for a new FAT card."""
    if not isinstance(files, Mapping):
        raise ValueError('Preboot card files must map paths to bytes')
    values = []
    for name, data in files.items():
        if type(name) is not str or type(data) is not bytes:
            raise ValueError('Preboot card files require text paths and bytes')
        values.append((name, data))
    return sorted(normalize_files(values))



def _check_range(offset, length):
    if type(offset) is not int or type(length) is not int or offset < 0 or not 1 <= length <= MAX_FILE_BYTES:
        raise ValueError('Card range reads require an offset of 0 or more and 1..64 MiB')


class CardFileStream(io.RawIOBase):
    """One card file as a raw read-only stream; every read is one range read of the card."""

    def __init__(self, files, path, size, revision=None):
        if type(size) is not int or size < 0:
            raise ValueError('A card file stream requires the file size in bytes')
        self.files, self.path, self.size, self.revision = files, path, size, revision
        self.position = 0

    def readable(self):
        return True

    def seekable(self):
        return True

    def tell(self):
        return self.position

    def seek(self, offset, whence=io.SEEK_SET):
        base = {io.SEEK_SET: 0, io.SEEK_CUR: self.position, io.SEEK_END: self.size}.get(whence)
        if base is None or type(offset) is not int or base + offset < 0:
            raise ValueError('Invalid seek in a card file stream')
        self.position = base + offset
        return self.position

    def readinto(self, buffer):
        length = min(len(buffer), self.size - self.position, STREAM_CHUNK_BYTES)
        if length <= 0:
            return 0
        data = self.files.read_range(self.path, self.position, length, revision=self.revision)
        if len(data) != length:
            raise InvalidFile(f'{self.path}: a range read returned {len(data)} of {length} bytes')
        buffer[:length] = data
        self.position += length
        return length


class CardFiles:
    def __init__(self, board):
        self.board = board
        self.name = board.native_storage_nodes['sd-host']

    @classmethod
    def for_board(cls, board):
        if 'sd-host' not in getattr(board, 'native_storage_nodes', {}):
            # An XP4 application board has no named SD host: its card is slot 0 (`card_medium`).
            if callable(getattr(board, 'card_medium', None)) and hasattr(board, 'cpus'):
                return Xp4CardFiles(board)
            raise CardUnavailable('The selected board has no native SD host')
        return cls(board)

    def state(self):
        return json.loads(self.board.native.card_state(self.name))

    def _check(self, revision):
        state = self.state()
        if not state['present']:
            raise CardUnavailable('No virtual SD card is inserted')
        if state['busy']:
            raise CardBusy('Virtual SD transfer is in progress')
        if revision is not None:
            if type(revision) is not int or not 0 <= revision < 1 << 64:
                raise ValueError('Card revision must be an unsigned 64-bit integer')
            if revision != state['revision']:
                raise CardChanged('Virtual SD contents changed since the requested revision')

    def tree(self, *, revision=None):
        self._check(revision)
        from fujimod._native.emulator import NativeError
        try:
            return json.loads(self.board.native.card_tree(self.name, revision))
        except NativeError as error:
            raise InvalidFile(str(error)) from error

    def read(self, path, *, revision=None, max_bytes=64 * 1024 * 1024):
        self._check(revision)
        if type(max_bytes) is not int or not 1 <= max_bytes <= 64 * 1024 * 1024:
            raise ValueError('Card file reads require a byte bound of 1..64 MiB')
        from fujimod._native.emulator import NativeError
        try:
            return self.board.native.card_read(self.name, path, revision, max_bytes)
        except NativeError as error:
            raise InvalidFile(str(error)) from error

    def read_range(self, path, offset, length, *, revision=None):
        """`length` bytes of a file from `offset`; the range must lie in the file. A file larger
        than `read` accepts is read this way, piece by piece."""
        self._check(revision)
        _check_range(offset, length)
        from fujimod._native.emulator import NativeError
        try:
            return self.board.native.card_read_range(self.name, path, offset, length, revision)
        except NativeError as error:
            raise InvalidFile(str(error)) from error

    def open(self, path, size, *, revision=None):
        """A seekable binary stream over a file of `size` bytes (its size in `tree`), read in
        ranges as the consumer asks. Pass the listing's revision: a card that changes meanwhile
        then fails the next read with CardChanged instead of mixing two versions."""
        return io.BufferedReader(CardFileStream(self, path, size, revision), STREAM_CHUNK_BYTES)

    def medium(self):
        return self.board.native.card_medium(self.name)

    def set_inserted(self, present):
        if type(present) is not bool:
            raise ValueError('Card presence requires a boolean')
        protected = self.state().get('protected', False)
        self.board.native.card_contacts(self.name, present, protected)

    def retain(self, medium, present, protected):
        self.board.native.card_retain(self.name, medium, present, protected)

    def format(self, options, files=()):
        self.board.native.card_format(self.name, json.dumps(options), dict(normalize_files(files)))


class Xp4CardFiles(CardFiles):
    """Read-only view of the card in an XP4 application board's first SD slot.

    The board hands out a copy of the medium and refuses while a transfer is running, which reads here as
    busy. Only observation is offered; nothing changes the card or the guest."""

    def __init__(self, board):
        self.board, self.name = board, None

    def medium(self):
        from fujimod._native.emulator import NativeError
        try:
            return self.board.card_medium(0)
        except (NativeError, ValueError, RuntimeError) as error:
            raise CardBusy(str(error)) from error

    def state(self):
        try:
            return dict(present=True, busy=False, revision=self.medium().revision, protected=False)
        except CardBusy:
            return dict(present=True, busy=True, revision=None, protected=False)

    def tree(self, *, revision=None):
        medium = self.medium()
        if revision is not None and revision != medium.revision:
            raise CardChanged('Virtual SD contents changed since the requested revision')
        from fujimod._native.emulator import NativeError
        try:
            return dict(revision=medium.revision, entries=json.loads(medium.tree()))
        except NativeError as error:
            raise InvalidFile(str(error)) from error

    def read(self, path, *, revision=None, max_bytes=64 * 1024 * 1024):
        medium = self.medium()
        if revision is not None and revision != medium.revision:
            raise CardChanged('Virtual SD contents changed since the requested revision')
        from fujimod._native.emulator import NativeError
        try:
            return bytes(medium.read(path, max_bytes=max_bytes))
        except NativeError as error:
            raise InvalidFile(str(error)) from error

    def read_range(self, path, offset, length, *, revision=None):
        medium = self.medium()
        if revision is not None and revision != medium.revision:
            raise CardChanged('Virtual SD contents changed since the requested revision')
        _check_range(offset, length)
        from fujimod._native.emulator import NativeError
        try:
            return bytes(medium.read_range(path, offset, length))
        except NativeError as error:
            raise InvalidFile(str(error)) from error

    def set_inserted(self, present):
        raise CardUnavailable('An XP4 card view is read-only')

    def retain(self, medium, present, protected):
        raise CardUnavailable('An XP4 card view is read-only')

    def format(self, options, files=()):
        raise CardUnavailable('An XP4 card view is read-only')


def retain_card_media(previous, fresh):
    old = getattr(previous, 'native_storage_nodes', {}).get('sd-host')
    new = getattr(fresh, 'native_storage_nodes', {}).get('sd-host')
    if not old and not new:
        return
    if not old or not new:
        raise CardUnavailable('Power cycle changed the selected virtual card topology')
    source = CardFiles.for_board(previous)
    CardFiles.for_board(fresh).retain(source.medium(), source.state()['present'], source.state()['protected'])


def files_for_restart(board, additions):
    incoming = normalize_files(additions)
    access = CardFiles.for_board(board)
    tree = access.tree()
    files = {}
    total = 0
    def visit(entries):
        nonlocal total
        for entry in entries:
            if entry['kind'] == 'directory':
                visit(entry['children'])
            else:
                total += entry['bytes']
                if total > MAX_FILE_BYTES:
                    raise ValueError('Retained card files exceed the restart byte bound')
                files[entry['path'].removeprefix('/')] = access.read(entry['path'], revision=tree['revision'])
    visit(tree['entries'])
    files.update(incoming)
    return normalize_files(files.items()), tree['revision'] + 1
