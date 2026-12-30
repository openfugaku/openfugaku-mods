#!/usr/bin/env python3
"""Use the selected body's located SAVE DATA SET-UP menu, without stock ID defaults."""
from pathlib import Path

HERE = Path(__file__).resolve().parent
from decomp.mods.lib.menu import located_list
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs, StockInputError, run_generator


def contract(firmware):
    value, _, reuses_setup = located_list.save_data(firmware)
    value['REUSES_SETUP'] = int(reuses_setup)
    return value


def generate(out, firmware_id):
    firmware = StockInputs(firmware_id)
    out.mkdir(parents=True, exist_ok=True)
    (out / 'menu_save_data_target.h').write_text(
        located_list.header('menu_save_data', 'FUJIMOD_SAVE_DATA_MENU', contract(firmware)))
    return firmware.inputs


if __name__ == '__main__':
    run_generator(generate)
