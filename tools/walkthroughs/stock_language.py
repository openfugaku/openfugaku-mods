"""The stock LANGUAGE list, found in a target's checked menu graph."""


def reads_menu_roots(target):
    """Whether `language_route` can read the target's menu roots. An X-Processor Pro
    table keys each root by its kind, which only `emulator/viewer/xpp/menus.py` reads."""
    from decomp.mods.lib.resources.stock_choice_inputs import StockInputs
    return StockInputs(target).fact('menu_tree').get('roots_layout') != 'keyed'


def language_route(target):
    """The stock menu and row key whose list edits UI_SETP_LANGUAGE, and the
    stock resources that located it."""
    from decomp.mods.lib.resources.stock_choice_inputs import StockInputs
    stock = StockInputs(target)
    graph, setting = stock.graph, stock.fact('menu_setting_names')['UI_SETP_LANGUAGE']
    rows = [(pointer, row) for pointer, node in graph.nodes.items() for row in node['rows']
            if row['child'] in graph.nodes and graph.nodes[row['child']]['setting'] == setting]
    assert len(rows) == 1, ('The stock menu graph must open one LANGUAGE list', target, len(rows))
    pointer, row = rows[0]
    return graph.nodes[pointer]['code'], row['key'], stock
