"""SHOOTING MENU anchors: a stock setting's ID and the row key that opens it, per body.

Row keys are per-body item IDs (DYNAMIC RANGE: X70 0x18, X100T 0x17), so mods
anchor rows by the stock setting a row opens, not by an X70 key. Each anchor
group is its own generator library (menu-shooting/dynamic-range,
menu-shooting/quality): a body where one anchor is not located loses only the
library, and the mods, that need it.
"""
from hashlib import sha256
import importlib.util
from pathlib import Path
import sys

from decomp.mods.lib.resources.stock_choice_inputs import StockInputs, StockInputError  # noqa: E402

HERE = Path(__file__).resolve()
ROOT = HERE.parents[4]
# By path: another library's `generate` module may already be imported.
_GENERATE = importlib.util.spec_from_file_location('menu_shooting_generate', HERE.with_name('generate.py'))
_generate = importlib.util.module_from_spec(_GENERATE)
_GENERATE.loader.exec_module(_generate)
shooting_rows = _generate.shooting_rows


def setting_id(stock, name):
    by_name = {value: code for code, value in stock.setting_names.items()}
    setting = by_name.get(name)
    if type(setting) is not int:
        raise StockInputError('Shooting menu anchor setting is not located: ' + name)
    return setting


def setting_row_key(stock, rows, name):
    """The stock row key of the only shooting-menu row whose node reports setting `name`."""
    descriptor = stock.fact('menu_tree')['descriptor']
    setting = setting_id(stock, name)
    children = stock.symbol('ui_shooting_menu_children')
    found = [stock.word(children + row * 8) for row in range(rows)
             if stock.word(children + row * 8 + 4)
             and stock.word(stock.word(children + row * 8 + 4) + descriptor['fields']['setting_id']) == setting]
    if len(found) != 1:
        raise StockInputError(f'Shooting menu anchor {name} is not located: '
                              f'{len(found)} rows open it')
    return found[0]


def write_anchors(out, firmware_id, anchors, header, generator):
    """Write `header` with SHOOTING_SETTING_<macro> and SHOOTING_KEY_<macro> for each anchor."""
    stock = StockInputs(firmware_id)
    rows = shooting_rows(stock)
    lines = []
    for macro, name in anchors:
        lines.append(f'/* {name}: stock setting ID and its SHOOTING MENU row key. */\n'
                     f'#define SHOOTING_SETTING_{macro} {setting_id(stock, name):#x}\n'
                     f'#define SHOOTING_KEY_{macro} {setting_row_key(stock, rows, name):#x}\n')
    guard = 'FUJIMOD_' + Path(header).stem.upper() + '_H'
    out.mkdir(parents=True, exist_ok=True)
    (out / header).write_text(
        '/* Generated from the selected body\'s stock shooting-menu child table. */\n'
        f'#ifndef {guard}\n#define {guard}\n' + ''.join(lines) + '#endif\n')
    for path in (HERE, Path(generator).resolve(), HERE.parent / 'generate.py'):
        stock.inputs[str(path.relative_to(ROOT))] = sha256(path.read_bytes()).hexdigest()
    return stock.inputs
