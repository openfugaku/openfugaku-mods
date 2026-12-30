"""Each body's declared REC transition offset is the one its stock code stores to."""
import json
import struct

import pytest

from tools import firmware_registry as registry

TARGETS = registry.ROOT / 'decomp/mods/targets'
# X70 machine 24 actions 14 and 18 (0x00f93ea4, 0x00f94080) and their twins:
# strheq r0, [r3, #offset] and strh r2, [r3, #offset] on record_transition_state.
STORES = {
    'x70-110': (0x00f93ed0, 0x00f940a0),
    'x30-103': (0x00fd1198, 0x00fd1370),
    'x100t-111': (0x00f94a44, 0x00f94c14),
}
STOREQ_R0, STORE_R2 = 0x01c300b0, 0xe1c320b0


def stock_word(regions, address):
    base, data = next((base, data) for base, data in regions if base <= address < base + len(data))
    return struct.unpack_from('<I', data, address - base)[0]


@pytest.mark.parametrize('firmware', sorted(STORES))
def test_the_target_names_the_offset_stock_stores_to(firmware):
    regions = registry.regions(registry.load(firmware))
    declared = int(json.loads((TARGETS / f'{firmware}.json').read_text())['camera_record_transition_offset'], 0)
    immediate = (declared & 0xf0) << 4 | declared & 0xf
    assert [stock_word(regions, address) for address in STORES[firmware]] == [STOREQ_R0 | immediate, STORE_R2 | immediate]
