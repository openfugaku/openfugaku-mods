"""The live-fit tool preserves the still recipe values and FML1 node data."""

import json
from zlib import crc32

import pytest

from decomp.mods.lib.luts.tools.add_live_fit import HEADER, NODES, add_fit


RECIPE = b'{"name":"Synthetic","base":"provia","matrix":[1024,0,0,0,1024,0,0,0,1024]}'
NODES_BYTES = bytes(range(4)) * NODES
TABLE = HEADER.pack(b'FML1', crc32(RECIPE), crc32(NODES_BYTES), NODES) + NODES_BYTES


def fit():
    return dict(matrix_q10=[[1000, 20, 4], [-20, 1024, 20], [40, -40, 1024]],
                points_u14=[[channel + point * 400 for point in range(28)] for channel in (0, 30, 60)])


def test_update_pair_and_preserve_still_data():
    values = fit()
    output, companion = add_fit(RECIPE, TABLE, {'looks': {'test': {'fit': {'V2': values}}}}, 'test')
    document = json.loads(output)
    live = document.pop('live')
    assert document == json.loads(RECIPE)
    assert live['matrix'] == [1000, 20, 4, -20, 1024, 20, 40, -40, 1024]
    assert [live[key] for key in ('red', 'green', 'blue')] == values['points_u14']
    assert HEADER.unpack_from(companion) == (b'FML1', crc32(output), crc32(NODES_BYTES), NODES)
    assert companion[HEADER.size:] == NODES_BYTES


def test_rejects_bad_companion_and_bad_live_fit():
    with pytest.raises(ValueError, match='does not match'):
        add_fit(RECIPE + b' ', TABLE, fit())
    values = fit()
    values['points_u14'][0][0] = 16384
    with pytest.raises(ValueError, match='0..16383'):
        add_fit(RECIPE, TABLE, values)
