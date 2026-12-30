"""X-T3 SD card images: carry the emulated slot 1 card from one boot to the next.

A boot starts with the card the board profile declares (formatted, empty) or with a raw image
exported by an earlier boot. The card is read out of the board only at rest and is written to a
new file; an existing image is never replaced. The firmware sees only the card; nothing is
patched into its memory.

    python -m tools.sd_boot.sd_card_image run --limit 800000000 --export card-b.img
    python -m tools.sd_boot.sd_card_image run --limit 800000000 --sd-image card-b.img
"""
from __future__ import annotations

import argparse
import dataclasses
import json
from pathlib import Path
import sys

from fujimod.emulator.media import load_card_image, write_card_image

FIRMWARE_ID = 'xt3-511'
CLOCK = (24, 1)
QUANTUM = 64
STEP = 50_000_000


def declared_sectors(profile, host_base=None):
    """Capacity of the card the profile declares for the SD host at `host_base` (default: first)."""
    cards = profile.board['sd_cards']
    card = cards[0] if host_base is None else next(c for c in cards if c['host_base'] == host_base)
    return card['card']['sectors']


def card_media(profile, image):
    """The board's `card_media` input for a raw image: slot 1 (host 0) holds the image."""
    medium, report = load_card_image(image, sectors=declared_sectors(profile))
    return [(0, medium)], report


def export(board, path, host=0):
    """Write the card in the host-th slot to a new raw image and describe it."""
    medium = board.card_medium(host)
    report = write_card_image(medium, path)
    report['tree'] = json.loads(medium.tree())
    return report


def strict_board(sd_image=None):
    """The strict X-T3 board with native timing; the card comes from `sd_image` when given."""
    from emulator.boards.boot_profile import resolve_boot
    from tools.emulator.prepare.armv7a import RustApplicationBoard
    profile = resolve_boot(FIRMWARE_ID, configuration_id=FIRMWARE_ID)
    board_dict = dict(profile.board)
    board_dict['execution_clock'] = {'instructions_per_tick': CLOCK}
    profile = dataclasses.replace(profile, board=board_dict)
    media, loaded = ([], None) if sd_image is None else card_media(profile, sd_image)
    board = RustApplicationBoard(firmware_profile=profile, storage_profile='profile',
                                 camera_settings={'setup': 'done', 'language': 'en'},
                                 discovery=False, quantum=QUANTUM, card_media=media)
    return board, loaded


def run(board, limit):
    """Run `limit` more instructions; any board failure is raised."""
    end = board.instructions + limit
    while board.instructions < end:
        board.run(min(STEP, end - board.instructions))
        if board.failure:
            raise RuntimeError(f'board failure: {board.failure}')


def sd_reads(board):
    """Byte ranges of each SD host's medium the firmware has read, from the host's own record."""
    reads = []
    kinds = dict.fromkeys(device['kind'] for device in board.state()['bus']['devices'])
    for saved in (state for kind in kinds for state in board.device_states(kind)):
        host = saved.get('host') if isinstance(saved, dict) else None
        if isinstance(host, dict) and 'reads' in host and 'card' in host:
            reads.append([tuple(r) for r in host['reads']['ranges']])
    return reads


def sectors_read(board, lbas, host=0):
    """The subset of `lbas` of the host-th SD host's medium the firmware has read."""
    ranges = sd_reads(board)[host]
    return sorted(lba for lba in lbas if any(lo <= lba * 512 < hi for lo, hi in ranges))


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = parser.add_subparsers(dest='command', required=True)
    cmd = sub.add_parser('run', help='boot the strict X-T3 and optionally export its card')
    cmd.add_argument('--limit', type=int, required=True, help='instructions to run')
    cmd.add_argument('--sd-image', type=Path, help='raw image to insert instead of the declared empty card')
    cmd.add_argument('--export', type=Path, help='new raw image file for the card at the end')
    args = parser.parse_args(argv)
    board, loaded = strict_board(args.sd_image)
    start = board.card_medium(0).sparse_sectors()
    run(board, args.limit)
    result = dict(instructions=board.instructions, loaded=loaded)
    end = board.card_medium(0)
    result['sectors_changed'] = sorted(lba for lba, data in end.sparse_sectors().items() if start.get(lba) != data)
    result['tree'] = json.loads(end.tree())
    result['sectors_read'] = sectors_read(board, sorted(end.sparse_sectors()))
    if args.export is not None:
        result['export'] = export(board, args.export)
    json.dump(result, sys.stdout, indent=1)
    print()


if __name__ == '__main__':
    main()
