#!/usr/bin/env python3
"""The selected body's DYNAMIC RANGE, HIGHLIGHT TONE and SHADOW TONE setting IDs and SHOOTING MENU row keys, and the
caption of the DYNAMIC RANGE row, whose artwork a page that shows the row reuses."""
from hashlib import sha256
from pathlib import Path

ROOT = Path(__file__).resolve().parents[6]
from decomp.mods.lib.menu_shooting.anchors import write_anchors  # noqa: E402
from decomp.mods.lib.menu_shooting.dynamic_range.generate import ANCHORS  # noqa: E402
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs, StockInputError, run_generator  # noqa: E402
from decomp.mods.lib.stock_rows import generate as stock_rows  # noqa: E402


def generate(out, firmware_id):
    firmware = StockInputs(firmware_id)
    row = stock_rows.located(firmware, stock_rows.shooting_rows(firmware), 'UI_SETP_DRANGE')
    if row is None:
        raise StockInputError(f'{firmware_id}: SHOOTING MENU has no DYNAMIC RANGE row')
    inputs = dict(firmware.inputs)
    inputs.update(write_anchors(out, firmware_id, ANCHORS, 'stock_tone_range_rows.h', __file__) or {})
    for path in (Path(__file__).resolve(), Path(stock_rows.__file__).resolve(),
                 ROOT / 'decomp/mods/lib/resources/stock_choice_inputs.py'):
        inputs[str(path.relative_to(ROOT))] = sha256(path.read_bytes()).hexdigest()
    out.mkdir(parents=True, exist_ok=True)
    (out / 'stock_tone_range.generated.h').write_text(
        '/* Generated from the selected firmware SHOOTING MENU table. */\n'
        '#ifndef FM_STOCK_TONE_RANGE_TARGET_H\n#define FM_STOCK_TONE_RANGE_TARGET_H\n'
        f'#define FM_STOCK_TONE_RANGE_CAPTION {row["caption"]:#x}u\n'
        '#endif\n')
    return inputs


if __name__ == '__main__':
    run_generator(generate)
