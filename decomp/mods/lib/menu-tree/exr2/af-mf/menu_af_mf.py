#!/usr/bin/env python3
"""Stock AF/MF SETTING row count for the selected body (X70 eight rows, X100T nine)."""
from pathlib import Path

HERE = Path(__file__).resolve().parent
from decomp.mods.lib.menu import located_list
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs, StockInputError, run_generator

SYMBOLS = ('ui_af_mf_setting_node', 'ui_af_mf_setting_children', 'ui_af_mf_setting_records')


def contract(firmware):
    node, children, records = (firmware.symbol(name) for name in SYMBOLS)
    words = firmware.native_node(node)
    if words[6:8] != (children, records):
        raise StockInputError('AF/MF SETTING node does not own the mapped child/record tables')
    descriptor = firmware.fact('menu_tree')['descriptor']
    rows = located_list._stock_rows(firmware, children, descriptor)
    if not rows:
        raise StockInputError('AF/MF SETTING menu has no rows')
    graph_rows = firmware.graph.nodes.get(node, {}).get('rows')
    if graph_rows is not None and len(graph_rows) != len(rows):
        raise StockInputError('AF/MF SETTING rows differ from the located menu graph')
    return dict(STOCK_ROWS=len(rows))


def generate(out, firmware_id):
    firmware = StockInputs(firmware_id)
    out.mkdir(parents=True, exist_ok=True)
    (out / 'menu_af_mf_target.h').write_text(
        located_list.header('menu_af_mf', 'FUJIMOD_AF_MF_MENU', contract(firmware)))
    return firmware.inputs


if __name__ == '__main__':
    run_generator(generate)
