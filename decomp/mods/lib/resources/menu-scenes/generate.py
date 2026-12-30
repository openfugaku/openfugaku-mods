#!/usr/bin/env python3
"""Emit core menu scene IDs, event-row geometry and card selection kind from the selected stock enums."""
from hashlib import sha256
from pathlib import Path

from decomp.mods.lib.resources.stock_choice_inputs import StockInputs, StockInputError, run_generator


# Every scene stock shows in REC with no menu open: live view with and
# without information, the information panel, both viewfinder orientations
# and each shooting mode's variant (SR AUTO, SP, panorama, multiple exposure).
REC_SHOOTING_PREFIXES = ('UILIB_SUB_SCR_RECSTART', 'UILIB_SUB_SCR_RECMODE')


def rec_shooting_ranges(names):
    """The REC shooting scenes as inclusive (first, last) ranges of consecutive IDs."""
    shooting = sorted(value for name, value in names.items() if name.startswith(REC_SHOOTING_PREFIXES))
    if not shooting:
        raise ValueError('No REC shooting scenes')
    ranges = []
    for value in shooting:
        if ranges and value == ranges[-1][1] + 1:
            ranges[-1][1] = value
        else:
            ranges.append([value, value])
    return [tuple(pair) for pair in ranges]


def generate(out, firmware_id):
    from tools import firmware_registry
    from tools.bringup.locators.corpus import Corpus
    from tools.bringup.locators import event_data, menu_layout, xt1_scene_dispatch

    firmware = StockInputs(firmware_id)
    try:
        names = menu_layout.enum_names(Corpus(firmware_id), 'UILIB_SUB_SCR_SETUP')
        source = menu_layout.enum_names(Corpus('x70-110'), 'UILIB_SUB_SCR_SETUP')
        scenes = {'SETUP': names['UILIB_SUB_SCR_SETUP'],
                  'CARD': names['UILIB_SUB_SCR_NEWSOUNDSETCHILD'],
                  'RECSTART': names['UILIB_SUB_SCR_RECSTART'],
                  'RECMODE': names['UILIB_SUB_SCR_RECMODE'],
                  'RECMENU': names['UILIB_SUB_SCR_RECMENU'],
                  'RECQMENU': names['UILIB_SUB_SCR_RECQMENU'],
                  'DRVMENU': names['UILIB_SUB_SCR_DRVMENU']}
        for role, name in [('FORMAT_CONFIRM', 'UILIB_SUB_SCR_FORMATOK'),
                           ('PC_SAVE_SETUP', 'UILIB_SUB_SCR_WLAN_PC_SAVE_SET_MENU')]:
            if name in names:
                scenes[role] = names[name]
        shooting = rec_shooting_ranges(names)
        source_setup = source['UILIB_SUB_SCR_SETUP']
        source_recmenu = source['UILIB_SUB_SCR_RECMENU']
        card_selection = menu_layout.enum_names(Corpus(firmware_id), 'UI_MENU_KIND_SETUP')['UI_MENU_KIND_SETUP_SOUND']
        _, rows = event_data.table(Corpus(firmware_id))
        _, source_rows = event_data.table(Corpus('x70-110'))
        view, commands = event_data.commands(Corpus(firmware_id))
        card_command = view.words(commands['address'] + (scenes['CARD'] - 1) * commands['stride'], 1)[0]
        named = menu_layout.enum_names(Corpus(firmware_id), 'UI_LIB_SETUP_SOUND')['UI_LIB_SETUP_SOUND']
        if card_command != named:
            raise ValueError('Card scene command is not UI_LIB_SETUP_SOUND')
    except (ValueError, KeyError) as error:
        raise StockInputError('Native core menu scene contract unavailable: ' + str(error)) from error
    out.mkdir(parents=True, exist_ok=True)
    (out / 'menu_scenes_target.h').write_text(
        '/* Generated from checked selected-firmware native scene and menu-kind names. */\n'
        '#ifndef FUJIMOD_MENU_SCENES_TARGET_H\n#define FUJIMOD_MENU_SCENES_TARGET_H\n'
        + ''.join(f'#define FUJIMOD_SCENE_{key} {value:#x}u\n' for key, value in scenes.items())
        + '#define FUJIMOD_SCENE_REC_SHOOTING(scene) (' + ' || '.join(
            f'((scene) >= {first:#x}u && (scene) <= {last:#x}u)' for first, last in shooting) + ')\n'
        + f'#define FUJIMOD_SCENE_SETUP_SOURCE {source_setup:#x}u\n'
        + f'#define FUJIMOD_SCENE_RECMENU_SOURCE {source_recmenu:#x}u\n'
        + f'#define FUJIMOD_MENU_CARD_SELECTION_INDEX {card_selection:#x}u\n'
        + f'#define FUJIMOD_EVENT_ROW_BYTES {rows["stride"]:#x}u\n'
        + f'#define FUJIMOD_EVENT_ROW_DRAW {rows["draw_offset"]:#x}u\n'
        + f'#define FUJIMOD_EVENT_ROW_BYTES_SOURCE {source_rows["stride"]:#x}u\n'
        + f'#define FUJIMOD_EVENT_ROW_DRAW_SOURCE {source_rows["draw_offset"]:#x}u\n'
        + f'#define FUJIMOD_SCENE_CARD_COMMAND {card_command:#x}u\n'
        + f'#define FUJIMOD_EVENT_COMMAND_OFFSET {commands["offset"]:#x}u\n'
        + f'#define FUJIMOD_EVENT_COMMAND_BYTES {commands["stride"]:#x}u\n'
        + f'#define FUJIMOD_EVENT_COMMAND_COUNT {commands["count"]:#x}u\n'
        + '#endif\n')
    for module in (menu_layout, event_data, xt1_scene_dispatch):
        path = Path(module.__file__)
        firmware.inputs[str(path.resolve().relative_to(firmware_registry.ROOT))] = sha256(path.read_bytes()).hexdigest()
    return firmware.inputs


if __name__ == '__main__':
    run_generator(generate)
