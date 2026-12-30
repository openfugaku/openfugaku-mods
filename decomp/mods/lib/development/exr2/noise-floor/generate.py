#!/usr/bin/env python3
"""The setting ID of NOISE REDUCTION on the selected body."""
from hashlib import sha256
from pathlib import Path

ROOT = Path(__file__).resolve().parents[6]
from decomp.mods.lib.menu_stock_choices.noise import generate as noise_rows  # noqa: E402
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs, run_generator  # noqa: E402


def generate(out, firmware_id):
    firmware = StockInputs(firmware_id)
    setting = noise_rows.setting_id(firmware)
    inputs = dict(firmware.inputs)
    for path in (Path(__file__).resolve(), Path(noise_rows.__file__).resolve(),
                 ROOT / 'decomp/mods/lib/resources/stock_choice_inputs.py'):
        inputs[str(path.relative_to(ROOT))] = sha256(path.read_bytes()).hexdigest()
    out.mkdir(parents=True, exist_ok=True)
    (out / 'noise_floor_setting.generated.h').write_text(
        '/* Generated from the selected firmware setting-name facts. */\n'
        '#ifndef NOISE_FLOOR_SETTING_GENERATED_H\n#define NOISE_FLOOR_SETTING_GENERATED_H\n'
        f'#define NOISE_REDUCTION_SETTING {setting:#x}u\n'
        '#endif\n')
    return inputs


if __name__ == '__main__':
    run_generator(generate)
