"""Exact X-E2 installed-update backup as a separate preexecution NAND input.

This is mixed firmware/generated provenance, never captured camera calibration.
No guest instructions, signature synthesis or individual field edits participate.
"""
from dataclasses import dataclass
from hashlib import sha256
import json

FIXTURE = 'firmware-fixed-backup-bank'
FIRMWARE = 'xe2-411'
FIRMWARE_SHA256 = 'd324e1475dd99d5ebace3bf689262df671829adb32262ba13cd9b0743ca99bb7'
LAYOUT_SHA256 = '4225e94de2418085496f505bbbd3ffd5ab8b643fc687092730c98df52c3ec66a'
PREFIX_SHA256 = 'eb072a9ba1bde8ede9c19d0e348a6b97a883c70ce67497f95408e6e08c628cdb'
EXPECTED_SHA256 = '3f3df89a06dc180638b880d0244ffc85aa74cf0f1bf9c746e5c4d6f32d0164c4'
FLASH_OFFSET, PREFIX_BYTES, BANK_BYTES, BLOCK_BYTES = 0xe0000, 0x42000, 0x420000, 0x20000
DESTINATION = 931 * BLOCK_BYTES


def _hash(data):
    return sha256(data).hexdigest()


def _requested(layout, requested):
    for name, value in requested.items():
        if layout['settings'].get(name, {}).get('store') == 'bank' and (name, value) != ('debug', 'off'):
            raise ValueError('Fixed-backup bank refuses unreviewed requested bank settings')


def prepare(document, profile, layout, requested):
    """Validate the immutable source before constructing any native devices."""
    if (document.get('firmware_id') != FIRMWARE or profile.firmware_id != FIRMWARE
            or document.get('firmware_sha256') != FIRMWARE_SHA256):
        raise ValueError('Fixed-backup bank requires the exact checked X-E2 firmware')
    canonical = json.dumps(layout, sort_keys=True, separators=(',', ':')).encode()
    if _hash(canonical) != LAYOUT_SHA256:
        raise ValueError('Fixed-backup bank settings layout differs')
    _requested(layout, requested)
    from tools import firmware_registry
    entry = firmware_registry.load(FIRMWARE)
    source = entry['source']
    path = firmware_registry.source_path(entry)
    if (source['sha256'] != FIRMWARE_SHA256 or path.stat().st_size != source['size']
            or firmware_registry.file_sha256(path) != FIRMWARE_SHA256
            or source['size'] - len(profile.flash_storage) != 604):
        raise ValueError('Fixed-backup bank update source differs')
    prefix = bytes(profile.flash_storage[FLASH_OFFSET:FLASH_OFFSET + PREFIX_BYTES])
    if len(prefix) != PREFIX_BYTES or _hash(prefix) != PREFIX_SHA256:
        raise ValueError('Fixed-backup bank installed-flash prefix differs')
    provenance = dict(kind=FIXTURE, firmware_id=FIRMWARE, firmware_sha256=FIRMWARE_SHA256,
        bank_source='installed-flash-update-fixed-backup-prefix-and-generated-tail',
        layout_sha256=LAYOUT_SHA256, source=layout['source'], bank=layout['bank'],
        source_window=dict(flash_offset=FLASH_OFFSET, bytes=PREFIX_BYTES,
            dat_bias=604, dat_offset=604 + FLASH_OFFSET, sha256=PREFIX_SHA256),
        expected_prefix_sha256=EXPECTED_SHA256, destination_offset=DESTINATION,
        update_source=dict(path=source['path'], size=source['size'], sha256=source['sha256']),
        profile_source='verified-update-generated-profile-records', profile=layout['profile'],
        reference_sections={}, requested=dict(requested),
        limits='Pristine all-good installed-update source; no captured camera or physical calibration claim. '
               'Full stock prefix includes accelerometer CFG9811=65; no host recalibration.')
    return Prepared(prefix, layout, provenance)


@dataclass
class Prepared:
    prefix: bytes
    layout: dict
    provenance: dict

    def install(self, board):
        """Replace one checked whole prefix; verify preservation before retention."""
        if board.instructions != 0 or board.virtual_ticks != 0:
            raise ValueError('Fixed-backup input requires the strict zero execution boundary')
        requested = dict(board._factory_options.get('camera_settings') or {})
        _requested(self.layout, requested)
        before = board.nand.medium()
        expected = bytes(before.read(DESTINATION, PREFIX_BYTES))
        if _hash(expected) != EXPECTED_SHA256:
            raise ValueError('Fixed-backup bank generated prefix differs')
        tail = bytes(before.read(DESTINATION + PREFIX_BYTES, BANK_BYTES - PREFIX_BYTES))
        if any(tail):
            raise ValueError('Fixed-backup bank generated tail differs from stock clear')
        # Includes padded FF bank extent and whole independent profile blocks.
        preserved = [(DESTINATION + PREFIX_BYTES, 40 * BLOCK_BYTES - PREFIX_BYTES)]
        preserved += [(row['block'] * BLOCK_BYTES, BLOCK_BYTES)
                      for row in self.layout['profile']['records'].values()]
        blocks = list(range(931, 971)) + [row['block'] for row in self.layout['profile']['records'].values()]
        rows = [row for block in blocks for row in (block * 64, block * 64 + 63)]
        old_windows = [_hash(before.read(offset, size)) for offset, size in preserved]
        old_spare = [bytes(before.spare(row)) for row in rows]
        after = before.replace_input(DESTINATION, expected, self.prefix)
        if (bytes(after.read(DESTINATION, PREFIX_BYTES)) != self.prefix
                or old_windows != [_hash(after.read(offset, size)) for offset, size in preserved]
                or old_spare != [bytes(after.spare(row)) for row in rows]):
            raise ValueError('Fixed-backup input replacement changed preserved bank/profile/OOB data')
        board.nand.retain(after)
        return dict(self.provenance, requested=requested, virtual_ticks=board.virtual_ticks,
                    instructions=board.instructions, generated_tail_sha256=_hash(tail),
                    preserved_windows=[dict(offset=o, bytes=s, sha256=h)
                                       for (o, s), h in zip(preserved, old_windows)],
                    preserved_spare_sha256=_hash(b''.join(old_spare)), preserved_spare_rows=rows)
