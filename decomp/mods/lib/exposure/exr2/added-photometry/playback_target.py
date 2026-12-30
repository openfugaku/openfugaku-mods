"""Derive playback's scalar field from the selected, eligible native getter.

This validates the complete ARM getter shape and its mapped session pointer.
It does not qualify the JPEG importer, resource roles or access-gate behavior.
"""
from hashlib import sha256
from pathlib import Path
import struct

from decomp.mods.lib.resources.stock_choice_inputs import StockInputs, StockInputError, registry
from tools import function_bounds
from tools.bringup.locators.firmware_image import FirmwareImage

HERE = Path(__file__).resolve().parent

GETTER = 'overlay_menu_option194_matches'
FIXED = {
    0: 0xe92d4818, 1: 0xe28db00c, 2: 0xe1a04000,
    4: 0xe3500001, 5: 0x0a000007, 8: 0xe5933000,
    10: 0xe1500004, 11: 0x13a00000, 12: 0x03a00001,
    13: 0xe8bd8818, 14: 0xe3a00000, 15: 0xe8bd8818,
}


def selected_stock(firmware_id):
    stock = StockInputs(firmware_id)
    if GETTER not in stock.rows:
        raise StockInputError('Highlight playback lacks the selected native getter: ' + firmware_id)
    return stock


def verify(view, entry, session):
    if view.arch != 'arm32' or view.function_ranges(entry) != ((entry, entry + 64),):
        raise StockInputError('Highlight playback getter needs its complete 64-byte ARM body')
    raw = view.read(entry, 64)
    words = struct.unpack('<16I', raw)
    if any(words[index] != word for index, word in FIXED.items()):
        raise StockInputError('Highlight playback getter control/data flow differs')
    if words[3] >> 24 != 0xeb:
        raise StockInputError('Highlight playback getter native gate call differs')
    if words[6] & 0xfff0f000 != 0xe3003000 or words[7] & 0xfff0f000 != 0xe3403000:
        raise StockInputError('Highlight playback session materialization differs')
    immediate = lambda word: ((word >> 16) & 15) << 12 | (word & 0xfff)
    if immediate(words[6]) | (immediate(words[7]) << 16) != session:
        raise StockInputError('Highlight playback getter does not read the mapped menu session')
    if words[9] & 0xfffff000 != 0xe5930000 or words[9] & 3:
        raise StockInputError('Highlight playback mode is not an aligned unsigned word load')
    return dict(firmware=view.entry['id'], unit=view.unit, getter=entry,
                menu_session=session, offset=words[9] & 0xfff,
                body_sha256=sha256(raw).hexdigest(),
                scope='Native scalar field only; no JPEG/resource/access-gate qualification')


def playback_field(stock):
    row = stock.rows.get(GETTER)
    if row is None:
        raise StockInputError('Highlight playback needs an eligible native getter')
    unit = row.get('other_unit', 'main')
    entry = int(row['other_address'], 0)
    return verify(FirmwareImage(stock.firmware_id, unit=unit), entry,
                  stock.symbol('menu_session'))


def input_paths(stock):
    unit = stock.rows[GETTER].get('other_unit', 'main')
    mapped = registry.mapped_manifest(stock.entry, unit)
    return (Path(__file__), registry.unit_path(stock.entry, 'mapped', unit) / 'manifest.json',
            *function_bounds.input_files(stock.entry),
            Path(function_bounds.__file__),
            *(registry.ROOT / section['file'] for section in mapped['sections']))
