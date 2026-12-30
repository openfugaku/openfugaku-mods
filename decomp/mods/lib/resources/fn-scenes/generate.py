#!/usr/bin/env python3
"""Emit checked native Fn scene IDs and canvas-template evidence."""
from hashlib import sha256
from pathlib import Path
import json
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs, StockInputError, run_generator


def generate(out, firmware_id):
    from tools import firmware_registry
    from tools.bringup.locators.corpus import Corpus
    from tools.bringup.locators import menu_scenes
    firmware = StockInputs(firmware_id)
    corpus = Corpus(firmware_id)
    try:
        names = menu_scenes.names(corpus)
        parts = menu_scenes.parts(corpus)
        template, proof = menu_scenes.fn_templates(corpus)
        reference = Corpus('x70-110')
        source, _ = menu_scenes.fn_templates(reference)
        scenes = {key: names[menu_scenes.SCENES[key]] for key in ('FN', 'Q_ASSIGNMENT', 'REC')}
        # Hook source and target event rows have independent named ordinals.
        scenes['FN_SOURCE'] = menu_scenes.names(reference)[menu_scenes.SCENES['FN']]
        roots = menu_scenes.menu_roots(corpus)
    except (ValueError, KeyError) as error:
        raise StockInputError('Native Fn scene/template contract unavailable: ' + str(error)) from error
    # Bodies whose named Fn callback constructs native stack packets (X30, and
    # X100T with the same renderer layout). Their canonical style views may
    # differ only in these two reviewed resource IDs: background and
    # X_REC_CUS_SET_BAR (the title is enum-checked).
    # X-T10 1.31 keeps the X70 template except its background ID: 0xff00012e is
    # byte-identical to the X70's 0xff000134 (100x60 vector, 480 bytes), renumbered;
    # its X_REC_CUS_SET_BAR is the X70's 0xd2d.
    stack_packet_ids = {'x30-103': [0xff00028f, 0xc6f], 'x100t-111': [0xff000289, 0xc94],
                        'xt10-131': [0xff00012e, 0xd2d]}
    if firmware_id in stack_packet_ids:
        source_ids = [int.from_bytes(source[offset:offset + 4], 'little') for offset in (4, 96)]
        target_ids = [int.from_bytes(template[offset:offset + 4], 'little') for offset in (4, 96)]
        if source_ids != [0xff000134, 0xd2d] or target_ids != stack_packet_ids[firmware_id]:
            raise StockInputError('Native Fn canvas resource-role contract differs')
        normalized = bytearray(template)
        for offset in (4, 96):
            normalized[offset:offset + 4] = source[offset:offset + 4]
        template = bytes(normalized)
    if template != source:
        raise StockInputError('Native Fn canvas sprite layout differs from the compiled frontend')
    transient = [names[name] for name in menu_scenes.FN_TRANSIENT_ROLES if name in names]
    out.mkdir(parents=True, exist_ok=True)
    (out / 'fn_scenes_target.h').write_text(
        '/* Generated from checked selected-firmware native scene names. */\n'
        '#ifndef FUJIMOD_FN_SCENES_TARGET_H\n#define FUJIMOD_FN_SCENES_TARGET_H\n'
        + ''.join(f'#define FUJIMOD_SCENE_{key} {value:#x}u\n' for key, value in scenes.items())
        + ''.join(f'#define FUJIMOD_PART_{key} {value:#x}u\n' for key, value in parts.items())
        + ''.join(f'#define FUJIMOD_MENU_{key} {value:#x}u\n' for key, value in roots.items())
        + '#define FUJIMOD_FN_TRANSIENT_SCENES(X) ' + ' '.join(f'X({value:#x}u)' for value in transient) + '\n'
        + '#endif\n')
    (out / 'fn_template_proof.json').write_text(json.dumps(proof, indent=2) + '\n')
    for path in [Path(menu_scenes.__file__), Path(menu_scenes.menu_layout.__file__)]:
        firmware.inputs[str(path.resolve().relative_to(firmware_registry.ROOT))] = sha256(path.read_bytes()).hexdigest()
    return firmware.inputs


if __name__ == '__main__':
    run_generator(generate)
