#!/usr/bin/env python3
"""SHOOTING MENU anchor of IMAGE QUALITY: its setting ID and row key on the selected body. A body where one is not located loses only this library."""
from decomp.mods.lib.menu_shooting.anchors import write_anchors  # noqa: E402
from decomp.mods.lib.resources.stock_choice_inputs import run_generator  # noqa: E402

ANCHORS = (('QUALITY', 'UI_SETP_QUALITY'),)


def generate(out, firmware_id):
    return write_anchors(out, firmware_id, ANCHORS, 'menu_shooting_quality.h', __file__)


if __name__ == '__main__':
    run_generator(generate)
