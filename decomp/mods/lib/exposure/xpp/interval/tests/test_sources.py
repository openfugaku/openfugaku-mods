"""Exposure in an interval timer run on the X-T20 2.11: the source spells no
firmware address that the target document or header records."""
import json
import re
from pathlib import Path

from tools import firmware_registry as registry

PART = Path(__file__).resolve().parents[1]
FIRMWARE = 'xt20-211'
TARGETS = registry.ROOT / 'decomp/mods/targets'


def test_no_source_spells_a_firmware_address():
    symbols = json.loads((TARGETS / f'{FIRMWARE}.json').read_text())['symbols']
    header = (TARGETS / f'{FIRMWARE}.h').read_text()
    addresses = {int(symbols[name], 16) for name in (
        'metering_scene_report_call', 'metering_adjust_scene_report', 'metering_scene_forces_primary',
        'setp_get_body', 'ae_result', 'shutter_dial_group_key')}
    addresses |= {int(m, 16) for m in re.findall(
        r'#define XPP_METERING_(?:SCENE_REPORT_CALL2|CAPTURE_SOLVE_CALL|CAPTURE_SOLVE_TARGET) (0x[0-9a-fA-F]+)u', header)}
    patterns = [re.compile(r'(?<![0-9a-fA-F])0x0?%x\b' % address) for address in addresses]
    patterns += [re.compile(r'(?<![0-9a-fA-F])0?%x\b' % address) for address in addresses]
    comment = re.compile(r'/\*.*?\*/|//[^\n]*', re.S)
    for source in PART.rglob('*.c'):
        text = comment.sub('', source.read_text())
        for pattern in patterns:
            assert not pattern.search(text), f'{source}: firmware address {pattern.pattern}'
