"""A body that keeps no committed peer slice has no committed peers.

`function_peers.read` raises FileNotFoundError for a target registry directory
without a slice. Committed-symbol lookup was the one consumer that turned that
into a build crash (the X-T30 2.01 page-key generator died on it); every other
consumer already reads it as "no peers", so a body without a slice must answer
None here too.
"""
import sys
from pathlib import Path
from unittest.mock import patch

from decomp.mods.lib.resources.stock_choice_inputs import StockInputs


def target_without_rows():
    """A symbol-map target whose checked rows place nothing it is asked for."""
    target = StockInputs.__new__(StockInputs)
    target.entry = {'id': 'test-100', 'cpu': {'arch': 'arm32'}}
    target._ledger = None
    target._matching_symbols = None
    target._resolved_target = (None, None, {})
    return target


def test_a_body_without_a_committed_peer_slice_has_no_paired_symbol():
    target = target_without_rows()
    with patch('tools.function_peers.read', side_effect=FileNotFoundError('no slice')), \
         patch('decomp.tools.mod_port.maps.build.read_symbols', return_value={'app_fill_bytes': 0x009BF874}):
        assert target.committed_symbol('app_fill_bytes') is None


def test_a_paired_symbol_still_comes_from_the_committed_slice():
    from tools import function_peers

    target = target_without_rows()
    peer = function_peers.FunctionPeer('main', 0x009BF874, 'main', 0x01125230)
    bounds = [type('Row', (), {'entry': 0x01125230, 'body_ranges': '01125230-0112524f'})()]
    with patch('tools.function_peers.read', return_value=(peer,)), \
         patch('decomp.tools.mod_port.maps.build.read_symbols', return_value={'app_fill_bytes': 0x009BF874}), \
         patch('tools.function_bounds.read', return_value=bounds):
        row = target.committed_symbol('app_fill_bytes')
    assert row['other_address'] == '0x1125230'
    assert row['evidence'] == 'tools.function_peers'
