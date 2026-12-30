"""The stock rows lib/menu restates (xp4/custom_save.c) against the X-T3 5.11 image: the rows of the
slot page, their end key, and the table words the library repoints."""
import json
from pathlib import Path
import re
import struct

import pytest

HERE = Path(__file__).resolve().parent
SOURCE = (HERE.parent / 'custom_save.c').read_text()
TARGET = HERE.parents[3] / 'targets/xt3-511.json'


@pytest.fixture(scope='module')
def image():
    try:
        from decomp.tools.mod_sd_card_a7 import body_for_target
        return body_for_target('xt3-511').card().stock_image('xt3-511')
    except Exception as error:      # firmware not materialized
        pytest.skip(str(error))


def test_restated_rows_are_the_stock_rows(image):
    symbols = {name: int(value, 16) for name, value in json.loads(TARGET.read_text())['symbols'].items()}
    rows_at = symbols['custom_save_param_rows']
    stock = []
    for index in range(32):
        key, child = struct.unpack_from('<II', image, rows_at + 8 * index)
        if key == 0x7ffffffe:
            break
        stock.append((key, child))
    body = SOURCE[SOURCE.index('xpp_menu_custom_save_rows['):SOURCE.index('xpp_menu_custom_save_resources')]
    restated = [(int(key, 16), int(child, 16)) for key, child in re.findall(r'\{(0x[0-9a-f]+), (0x[0-9a-f]+|0)\}', body)]
    assert restated == stock
    assert len(stock) == int(re.search(r'STOCK_ROWS = (\d+)', SOURCE).group(1))


def test_records_follow_the_rows_and_the_header_points_at_both(image):
    symbols = {name: int(value, 16) for name, value in json.loads(TARGET.read_text())['symbols'].items()}
    header = symbols['custom_save_param_table']
    rows, resources = struct.unpack_from('<II', image, header + 0x14)
    assert (rows, resources) == (symbols['custom_save_param_rows'], symbols['custom_save_param_resources'])
    labels = [struct.unpack_from('<12I', image, resources + 0x30 * i)[2] for i in range(15)]
    assert labels[0] == 0x6fb and labels[-1] == 0x704
