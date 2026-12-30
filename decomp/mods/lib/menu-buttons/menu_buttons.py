#!/usr/bin/env python3
"""Use the selected body's located BUTTON/DIAL menu, without stock ID defaults."""
from pathlib import Path

HERE = Path(__file__).resolve().parent
from decomp.mods.lib.menu import located_list
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs, StockInputError, run_generator


def contract(firmware):
    if located_list.buttons_in_setup(firmware):
        return located_list.contract(firmware, 'setup', 'SET-UP')
    return located_list.contract(firmware, 'button_dial', 'BUTTON/DIAL')


def generate(out, firmware_id):
    firmware = StockInputs(firmware_id)
    out.mkdir(parents=True, exist_ok=True)
    constants = contract(firmware)
    constants['REUSES_SETUP'] = int(located_list.buttons_in_setup(firmware))
    (out / 'menu_buttons_target.h').write_text(
        located_list.header('menu_buttons', 'FUJIMOD_BUTTON_MENU', constants))
    return firmware.inputs


if __name__ == '__main__':
    run_generator(generate)
