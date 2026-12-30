"""The stock key-scanner callback a guest call rides on (guest_calls.py), for the bodies that scope one on their
board. X70 1.10's is the testbed's own (inputs.py); a body without an entry here has none."""
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
# Active timer callback fields observed at strict REC boot. The timer setup
# registers key_scan_prepare at 25 ms on every body. The X-T10's record has the
# X70's (0xca7d00) and the X-E2S's layout: magic 0x25093503, period 0x19,
# 0x3a98, and the callback 0x2c bytes after the record's first copy of it.
# X100T 1.11's key_scan_prepare (0x009442b8) is in three RAM words at REC; 0x00CA37DC, beside
# the 0x7536 timer id, is the one a guest call rides on (0x00CA37B0 and
# 0x00D0FD14 never run the stub). X30 1.03's (0x00943188) is in three words at REC in the same layout: 0x00CE0328,
# beside the 0x7536 timer id, runs the stub.
CALLBACK_WORDS = {'xe2-411': 0x00CBFFBC, 'xe2s-111': 0x00CC8CBC, 'xt10-131': 0x00CC8BDC, 'x100t-111': 0x00CA37DC,
                  'x30-103': 0x00CE0328}


def scratch(firmware_id, image, root=ROOT):
    """The scanner stub's block and the UI-task trampoline's after it (guest_calls.task_call): the tail of a
    mod region of the target that the image build leaves unused, or None."""
    from .guest_calls import TASK_BLOCK
    from .inputs import BLOCK

    target = json.loads((root / 'decomp/mods/targets' / f'{firmware_id}.json').read_bytes())
    if target['firmware_sha256'] != image['firmware_sha256']:
        raise ValueError('Scanner scratch arena differs from the image firmware')
    used = [(int(region['address'], 0), region['size']) for region in image['regions']]
    for region in target['regions']:
        end = int(region['address'], 0) + int(region['size'], 0)
        base = end - BLOCK - TASK_BLOCK
        if base >= int(region['address'], 0) and all(base >= addr + length or end <= addr for addr, length in used):
            return base
    return None


def scoped(firmware_id, stock_symbols, image, root=ROOT):
    """A board's `scoped_scanner_context` for an image build of `firmware_id`: (stub block or None, callback
    word, stock scanner). `stock_symbols` are the firmware facts' mod_symbols, `image` the build's manifest."""
    if firmware_id not in CALLBACK_WORDS:
        raise LookupError(f'{firmware_id}: no scanner callback word is known, so no guest call can run there')
    scanner = stock_symbols['key_scan_prepare']['address']
    return (scratch(firmware_id, image, root), CALLBACK_WORDS[firmware_id],
            scanner if isinstance(scanner, int) else int(scanner, 0))
