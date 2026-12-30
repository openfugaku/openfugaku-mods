"""Video-only SD card presentation backed by a drained native card snapshot."""
from emulator.viewer.native_menu import TICKS_PER_SECOND
from tools.emulator.prepare.card import CardFiles


POLL_TICKS = TICKS_PER_SECOND // 10
SETTLE_TICKS = 15 * TICKS_PER_SECOND


def _le16(data, offset):
    return int.from_bytes(data[offset:offset + 2], 'little')


def _le32(data, offset):
    return int.from_bytes(data[offset:offset + 4], 'little')


def card_labels(camera):
    """(boot-sector label, root-folder label entry or None) from raw sectors."""
    medium = CardFiles.for_board(camera.board).medium()
    partition = _le32(medium.sector(0), 0x1c6)
    boot = medium.sector(partition)
    assert boot[0x1fe:0x200] == b'\x55\xaa', 'Missing formatted volume boot signature'
    if boot[3:11] == b'EXFAT   ':
        heap, shift = _le32(boot, 0x58), boot[0x6d]
        root = partition + heap + (_le32(boot, 0x60) - 2) * (1 << shift)
        directory = medium.sector(root)
        for offset in range(0, 512, 32):
            if directory[offset] == 0x83:
                count = directory[offset + 1]
                return None, directory[offset + 2:offset + 2 + 2 * count].decode('utf-16-le')
        return None, None
    fat32 = _le16(boot, 0x11) == 0
    label = boot[0x47:0x52] if fat32 else boot[0x2b:0x36]
    first = partition + _le16(boot, 0x0e) + boot[0x10] * (_le32(boot, 0x24) if fat32 else _le16(boot, 0x16))
    if fat32:
        first += (_le32(boot, 0x2c) - 2) * boot[0x0d]
    directory = medium.sector(first)
    entry = None
    for offset in range(0, 512, 32):
        if directory[offset] == 0:
            break
        if directory[offset + 11] & 0x3f == 0x08:
            entry = directory[offset:offset + 11].decode('ascii').rstrip()
    # Stock fs_format_fat32 clears the BPB label's eleven bytes when unnamed.
    return '' if label == bytes(11) else label.decode('ascii').rstrip(), entry



def _dcim_rows(entries, highlight):
    """Keep the selected photo and its parents; fill the short tree with recent files."""
    rows = []
    def visit(children, depth=0):
        for entry in children:
            directory = entry['kind'] == 'directory'
            rows.append(dict(name=entry['name'], path=entry['path'], depth=depth,
                             directory=directory, bytes=entry['bytes']))
            if directory:
                visit(entry['children'], depth + 1)
    visit([entry for entry in entries if entry['name'].upper() == 'DCIM'])
    by_path = {row['path']: row for row in rows}
    kept = set()
    def parents(path):
        parts = path.strip('/').split('/')
        return {'/' + '/'.join(parts[:i]) for i in range(1, len(parts) + 1)} & by_path.keys()
    if highlight:
        assert highlight in by_path, highlight
        kept.update(parents(highlight))
    for row in reversed(rows):
        proposed = kept | parents(row['path'])
        if len(proposed) <= 6:
            kept = proposed
    return [row for row in rows if row['path'] in kept]


def show_sd_card(camera, guide, *, photo=None, formatted=False):
    card = _settled_card(camera)
    tree = card.tree()
    boot, root = card_labels(camera)
    highlight = None if photo is None else '/' + photo['path'].removeprefix('C:/').lstrip('/')
    rows = _dcim_rows(tree['entries'], highlight)
    snapshot = dict(label=root or (boot if boot != 'NO NAME' else '') or '', rows=rows, highlight=highlight)
    if highlight is not None:
        assert any(row['path'] == highlight and not row['directory'] for row in rows), highlight
    overlay = guide.format_card(snapshot) if formatted else guide.show_card(snapshot)
    assert overlay.visible and overlay.paths == tuple(row['path'] for row in rows)
    guide.report.setdefault('sd_card_presentations', []).append(dict(
        revision=tree['revision'], video_seconds=guide.recording.seconds, **snapshot))
    return overlay


def _settled_card(camera):
    """The card after the guest's SD writes finish.

    REC returns to idle while a settings or photo write can still run, and a
    single idle poll can land between two transfers of one write. Read the
    tree only after three consecutive idle samples with one revision. A wait
    predicate runs at guest stops, and an idle camera publishes none, so step
    guest time between samples instead of waiting for one.
    """
    card = CardFiles.for_board(camera.board)
    deadline = camera.board.virtual_ticks + SETTLE_TICKS
    samples = []
    while True:
        state = card.state()
        if not state['present']:
            return card
        samples.append((state['revision'], state['busy']))
        del samples[:-3]
        if (len(samples) == 3 and not any(busy for _, busy in samples)
                and len({revision for revision, _ in samples}) == 1):
            return card
        if camera.board.virtual_ticks >= deadline:
            raise RuntimeError('Virtual SD card did not settle before presentation: '
                               + repr(samples))
        if state['busy']:
            camera.wait_until(lambda: not card.state()['busy'],
                              'virtual SD card transfer completion', seconds=15,
                              track_frames=False)
        else:
            target = min(camera.board.virtual_ticks + POLL_TICKS, deadline)
            camera.wait_until(lambda: camera.board.virtual_ticks >= target,
                              'virtual SD card settle sample', until_tick=target,
                              seconds=POLL_TICKS / TICKS_PER_SECOND + 1,
                              track_frames=False)


def hide_sd_card(guide):
    guide.hide_card()
