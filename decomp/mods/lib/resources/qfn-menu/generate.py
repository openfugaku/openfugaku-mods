#!/usr/bin/env python3
"""Bind the selected native Fn panel report-query boundary set."""
from pathlib import Path
from hashlib import sha256
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs, StockInputError, run_generator


def generate(out, firmware_id):
    from tools.bringup.locators.corpus import Corpus
    from tools.bringup.locators.menu_functions import inspect, query_entries
    from tools.bringup.locators import menu_functions, menu_scenes
    from tools import firmware_registry
    from tools.bringup.locators.menu_scenes import menu_roots
    import json
    import re
    firmware = StockInputs(firmware_id)
    try:
        presentation = menu_roots(Corpus(firmware_id))['FN_PRESENTATION']
    except ValueError as error:
        raise StockInputError('Native Fn presentation enum unavailable: ' + str(error)) from error
    queries = firmware.profile.get('native_fn_queries')
    if (not isinstance(queries, dict) or not queries
            or any(not isinstance(name, str) or not re.fullmatch(r'[A-Za-z_]\w*', name) for name in queries)
            or any(type(root) is not int for root in queries.values())
            or set(queries.values()) - {presentation, firmware.menu_roots['fn_view_root']}):
        raise StockInputError('Native Fn queries require a complete selected boundary set')
    report = firmware.symbol('ui_menu_collect_current_report')
    proofs = {}
    declared = set()
    for name, root in queries.items():
        row = firmware.rows.get(name)
        if row is None or row['kind'] != 'function':
            raise StockInputError('Native Fn report query unavailable: ' + name)
        corpus = Corpus(firmware_id, unit=row.get('other_unit', 'main'))
        entry = int(row['other_address'], 0)
        declared.add((row.get('other_unit', 'main'), entry))
        try:
            proofs[name] = inspect(corpus, 'query', dict(address=entry,
                ranges=json.loads(row['other_ranges'])), [report], query_root=root)
            proofs[name].update(entry=entry, unit=corpus.unit, ranges=json.loads(row['other_ranges']),
                sha256=sha256(b''.join(corpus.read(lo, hi-lo) for lo, hi in json.loads(row['other_ranges']))).hexdigest())
        except ValueError as error:
            raise StockInputError('Native Fn query differs: ' + name + ': ' + str(error)) from error
    corpus = Corpus(firmware_id, families=object())
    actual = set().union(*(query_entries(corpus, report, root)
        for root in {presentation, firmware.menu_roots['fn_view_root']}))
    if declared != actual:
        raise StockInputError('Native Fn query boundary set differs from complete ROM scan')
    for module in [menu_functions, menu_scenes, menu_scenes.menu_layout]:
        path = Path(module.__file__).resolve()
        firmware.inputs[str(path.relative_to(firmware_registry.ROOT))] = sha256(path.read_bytes()).hexdigest()
    if presentation not in queries.values():
        raise StockInputError('Native Fn presentation query is required')
    out.mkdir(parents=True, exist_ok=True)
    (out / 'fn_panel_queries.c').write_text(
        '/* Generated from checked selected-firmware native report queries. */\n'
        '#include "api.h"\n#include "x70mod.h"\n#include "x70_qfn_backend.h"\n'
        + ''.join(f'FM_HOOK_CALL({name}, ui_menu_collect_current_report, 1, x70_qfn_fn_panel_query);\n'
                  for name in queries))
    (out / 'fn_panel_query_proofs.json').write_text(json.dumps(proofs, indent=2) + '\n')
    return firmware.inputs


if __name__ == '__main__':
    run_generator(generate)
