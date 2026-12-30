#!/usr/bin/env python3
"""Select the native RESET confirmation scene and request command."""
from hashlib import sha256
import json
from pathlib import Path
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs,StockInputError,run_generator

# Stock bitmaps the review draws, by X70 1.10 index. A target uses the one
# resource whose descriptor and payload bytes are identical to the reference.
BITMAPS = {
    'UNSELECTED_BUTTON': 0x2ef,
    'RIGHT_ARROW': 0x3e1,
    'SCROLL_DOWN': 0x4e4,
    'SCROLL_UP': 0x4fb,
}

# Stock RESET/NO CARD texts the dialog substitutes, by X70 1.10 text ID. A
# target uses its caption with identical string bytes (stock_text.py).
TEXTS = {'TITLE': 0x915, 'QUESTION': 0x917, 'SECOND_LINE': 0x918, 'NO_CARD': 0xbc6}


def bitmaps(corpus):
    from tools.bringup.locators import menu_layout
    keys = ('width','height','kind','payload_size','payload_sha256')
    reference = menu_layout.reference_resources(corpus)['records']
    records = menu_layout.resources(corpus)['records']
    ids = {}
    for name, index in BITMAPS.items():
        source = reference[index]
        if not source.get('payload_sha256'):
            raise ValueError(f'Reference dialog bitmap {index:#x} has no bounded payload')
        matches = [r for r in records if r.get('payload_sha256') and all(r.get(k)==source[k] for k in keys)]
        if len(matches) != 1:
            raise ValueError(f'Dialog bitmap {index:#x} has {len(matches)} identical target payloads')
        ids[name] = matches[0]['id'] & 0xffffff
    return ids


# X70 1.10's BACK help text. Stock COPYMODE ends its body by selecting palette
# 1 and drawing this help resource; the target's text ID is read at that site.
BACK_HELP_TEXT = 0x4e3


def _help_text(corpus):
    from tools.bringup.locators import menu_scenes
    view, body, _ = menu_scenes.callback_entry(corpus, 'UILIB_SUB_SCR_COPYMODE')
    code = view.instructions(body, 0x100)
    ends = [i for i, ins in enumerate(code) if ins.mnemonic == 'pop']
    if not ends:
        raise ValueError('COPYMODE body has no bounded return')
    code = code[:ends[-1] + 1]
    sites = [code[i + 2].operands[1].imm for i in range(len(code) - 4)
             if (code[i].mnemonic, code[i].op_str) == ('mov', 'r0, #1') and code[i + 1].mnemonic == 'bl'
             and code[i + 2].mnemonic in ('mov', 'movw') and code[i + 2].op_str.startswith('r0, #')
             and code[i + 3].mnemonic == 'bl' and code[i + 4].mnemonic == 'pop']
    if len(sites) != 1:
        raise ValueError(f'COPYMODE body has {len(sites)} help-text sites')
    return sites[0]


def back_help_text(corpus):
    from tools.bringup.locators.corpus import Corpus
    if _help_text(Corpus('x70-110', families=corpus.families)) != BACK_HELP_TEXT:
        raise ValueError('Reference COPYMODE help text differs')
    return _help_text(corpus)


def generate(out,firmware_id):
    from tools.bringup.locators.corpus import Corpus
    from tools.bringup.locators import menu_layout,menu_scenes
    from tools import firmware_registry
    firmware=StockInputs(firmware_id);corpus=Corpus(firmware_id)
    import importlib.util
    module_path=Path(__file__).with_name('action_inputs.py')
    spec=importlib.util.spec_from_file_location('menu_dialog_action_inputs',module_path)
    action_inputs=importlib.util.module_from_spec(spec);spec.loader.exec_module(action_inputs)
    try:
        action_offset,action_proof=action_inputs.action_layout(firmware)
    except (KeyError,ValueError) as error:
        raise StockInputError('Native RESET action field unavailable: '+str(error)) from error
    firmware.inputs[str(module_path.resolve().relative_to(firmware_registry.ROOT))]=sha256(module_path.read_bytes()).hexdigest()
    try:
        _,callback,proof=menu_scenes.callback_entry(corpus,'UILIB_SUB_SCR_RESETOK')
        if callback!=action_proof['function']['address']:
            raise ValueError('RESET action field differs from the checked scene callback')
        scene=proof['scene']
        command=menu_layout.enum_names(corpus,'UI_LIB_RESET_OK')['UI_LIB_RESET_OK']
        if proof['table']['stride']!=28:
            raise ValueError('RESET event row stride differs')
        bitmap_ids=bitmaps(corpus)
        back_text=back_help_text(corpus)
        from decomp.mods.lib.resources import stock_text
        captions=stock_text.Captions(corpus)
        text_ids={name:captions.match(resource)[0] for name,resource in TEXTS.items()}
    except (ValueError,KeyError) as error:
        raise StockInputError('Native RESET contract unavailable: '+str(error)) from error
    out.mkdir(parents=True,exist_ok=True)
    (out/'menu_dialog_target.h').write_text(
        '/* Generated from checked native RESET scene and command names. */\n'
        '#ifndef FUJIMOD_MENU_DIALOG_TARGET_H\n#define FUJIMOD_MENU_DIALOG_TARGET_H\n'
        f'#define FUJIMOD_DIALOG_RESET_SCENE {scene:#x}u\n'
        f'#define FUJIMOD_DIALOG_RESET_COMMAND {command:#x}u\n'
        f'#define FUJIMOD_DIALOG_ACTION_OFFSET {action_offset:#x}u\n'
        + ''.join(f'#define FUJIMOD_DIALOG_BITMAP_{name} {value:#x}u\n' for name,value in bitmap_ids.items())
        + f'#define FUJIMOD_DIALOG_BACK_HELP_TEXT {back_text:#x}\n'
        + ''.join(f'#define FUJIMOD_DIALOG_TEXT_{name} {value:#x}\n' for name,value in text_ids.items())
        + '#endif\n')
    (out/'menu_dialog_action_proof.json').write_text(json.dumps(action_proof,indent=2)+'\n')
    from tools.bringup.locators import instruction_contract,firmware_image,menu_captions
    from decomp.mods.lib.resources import stock_text
    for module in (menu_layout,menu_scenes,instruction_contract,firmware_image,stock_text,menu_captions):
        path=Path(module.__file__)
        firmware.inputs[str(path.resolve().relative_to(firmware_registry.ROOT))]=sha256(path.read_bytes()).hexdigest()
    return firmware.inputs


if __name__=='__main__':run_generator(generate)
