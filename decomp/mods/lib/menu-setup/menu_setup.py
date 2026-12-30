#!/usr/bin/env python3
"""SET-UP binding capacity: on bodies without a BUTTON/DIAL root it also owns the button rows."""
from pathlib import Path

HERE = Path(__file__).resolve().parent
from decomp.mods.lib.menu import located_list
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs, run_generator


def generate(out, firmware_id):
    firmware = StockInputs(firmware_id)
    out.mkdir(parents=True, exist_ok=True)
    if located_list.buttons_in_setup(firmware):
        # menu-buttons reuses this binding for BUTTON/DIAL rows, so it takes the located-list capacity.
        capacity = f"{located_list.contract(firmware, 'setup', 'SET-UP')['CAPACITY']:#x}u"
    else:
        # SET-UP also holds Companion beside Fujimod, in addition to
        # the menu style, development tools and HDMI recording rows.
        capacity = '(X70_MENU_EXTRA + 1)'
    (out / 'menu_setup_target.h').write_text(
        '/* Generated from the selected body: rows the SET-UP binding may hold. */\n'
        '#ifndef FUJIMOD_MENU_SETUP_TARGET_H\n#define FUJIMOD_MENU_SETUP_TARGET_H\n'
        f'#define FUJIMOD_MENU_SETUP_CAPACITY {capacity}\n'
        '#endif\n')
    return firmware.inputs


if __name__ == '__main__':
    run_generator(generate)
