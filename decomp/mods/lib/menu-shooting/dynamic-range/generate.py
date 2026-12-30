#!/usr/bin/env python3
"""SHOOTING MENU anchors of DYNAMIC RANGE, HIGHLIGHT TONE and SHADOW TONE: setting IDs and row keys of the selected body. A body where one is not located loses only this library."""
from decomp.mods.lib.menu_shooting.anchors import write_anchors  # noqa: E402
from decomp.mods.lib.resources.stock_choice_inputs import run_generator  # noqa: E402

ANCHORS = (('DRANGE', 'UI_SETP_DRANGE'), ('HIGHLIGHT', 'UI_SETP_HIGHLIGHT'), ('SHADOW', 'UI_SETP_SHADOW'))


def generate(out, firmware_id):
    return write_anchors(out, firmware_id, ANCHORS, 'menu_shooting_dynamic_range.h', __file__)


if __name__ == '__main__':
    run_generator(generate)
