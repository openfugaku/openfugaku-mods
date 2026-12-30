#!/usr/bin/env python3
"""Generate lib/menu-driver's checked stock layout values for one target."""
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[3]

from decomp.mods.lib.resources.stock_choice_inputs import generate_target_facts, run_generator  # noqa: E402

FACTS = {'menu_driver_playback_busy_offset': ('MENU_DRIVER_PLAYBACK_BUSY_OFFSET', 8, 2**32 - 8, 8)}


def generate(out, firmware_id):
    return generate_target_facts(out, firmware_id, facts_dir=HERE / 'target-facts', facts=FACTS,
                                 output='menu_driver_facts.generated.h', guard='MENU_DRIVER_FACTS_GENERATED_H',
                                 generator=__file__)


if __name__ == '__main__':
    run_generator(generate)
