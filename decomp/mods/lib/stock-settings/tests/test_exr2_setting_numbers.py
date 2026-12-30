"""EXR II bodies number the same setting differently (MF ASSIST AND PEAKING is
0x21e on the X70 and 0x21c on the X-E2, where 0x21e is the aperture), so code
they share names a setting instead of writing its number."""
import re
from pathlib import Path

LIB = Path(__file__).resolve().parents[2]
SHARED = ('action-provider-stock', 'resources/qfn-stock', 'resources/qfn-stock-menu', 'stock-settings/exr2')
NUMBERED = re.compile(r'\bui_(?:apply_setting|setting_current_value|setting_availability)\(\s*0x[0-9a-f]+'
                      r'|\bsetting(?:_id)?\s*[!=]=\s*0x[0-9a-f]+', re.I)


def test_shared_sources_name_stock_settings():
    found = [f'{path.relative_to(LIB)}:{number}: {line.strip()}'
             for directory in SHARED for path in sorted((LIB / directory).rglob('*.c'))
             if not {'tests', 'xpp', 'xp4', 'xp5'} & set(path.relative_to(LIB).parts)
             for number, line in enumerate(path.read_text().splitlines(), 1) if NUMBERED.search(line)]
    assert not found, 'use FM_STOCK_SETTING_* (stock-settings/exr2/generate.py):\n' + '\n'.join(found)
