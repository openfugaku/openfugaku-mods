"""Generate selected-body recipe setting IDs and native state addresses."""
from hashlib import sha256
import importlib.util
import json
from pathlib import Path
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs,ROOT,run_generator
# Bodies whose shipped set enrolls no custom-scoped persistent stock choice:
# x70_stock_choice_restore(persist) queues no shared SETTINGS write on a load,
# so recipes persists its active pin itself (card.c recipes_save_active).
SAVE_ACTIVE_ON_LOAD={'x30-103'}
# The stock menu tree whose rows are the custom-setting fields: page.c reads a
# tone or color choice's caption from it. X70 0x29. X100T 1.11 0x25: tree 1
# holds COLOR but not HIGHLIGHT/SHADOW, and 0x29 is empty, so EDIT/CHECK
# dropped every whole-step HIGHLIGHT/SHADOW choice as uncaptioned (emulator
# probe of menu_tree_roots, 2026-12-19). A body absent here keeps 0x29.
CUSTOM_TREE={'x100t-111':0x25}
# Bodies whose ISO AUTO SETTING has one preset: the firmware keeps the
# AUTO2/AUTO3 storage banks but does not hold values written to them.
AUTO_PRESETS={'x100t-111':1}


def generate(out,firmware_id):
    stock=StockInputs(firmware_id)
    path=Path(__file__).with_name('inputs.py')
    spec=importlib.util.spec_from_file_location('recipes_native_inputs',path)
    inputs=importlib.util.module_from_spec(spec);spec.loader.exec_module(inputs)
    settings=inputs.settings(stock);state,proof=inputs.state(stock)
    recall,recall_proof=inputs.recall(stock,settings['UI_SETP_CUSTOM_SET_CALL'])
    custom,custom_proof=inputs.custom_rows(stock,settings)
    captions,caption_proof=inputs.captions(stock,settings)
    texts,text_proof=inputs.text_captions(stock)
    captions|=texts;caption_proof['text']=text_proof
    bitmaps,caption_proof['bitmaps']=inputs.bitmaps(firmware_id)
    captions|=bitmaps
    code_tables=stock.fact('menu_symbol_tables')['code']
    iso_banks=[settings[name] for name in ('UI_SETP_ISO_PSAM','UI_SETP_ISO_MULTI_EXPO','UI_SETP_ISO_PANORAMA')]
    present=[str(bank) in code_tables for bank in iso_banks]
    if any(present) and not all(present):raise ValueError(f'{firmware_id}: ISO bank code tables partly located')
    iso_from_picker=not any(present)
    auto_banks=[settings[name] for name in ('UI_SETP_ISOAUTO_SET_BASE_PSAM','UI_SETP_ISOAUTO_SET_MAX_PSAM','UI_SETP_ISOAUTO_SET_LOWSPD_SHUT_PSAM')]
    auto_parents=[settings[name] for name in ('UI_SETP_ISOAUTO_SET_BASE','UI_SETP_ISOAUTO_SET_MAX','UI_SETP_ISOAUTO_SET_LOWSPD_SHUT')]
    auto_present=[str(bank) in code_tables for bank in auto_banks]
    if any(auto_present) and not all(auto_present):raise ValueError(f'{firmware_id}: Auto bank code tables partly located')
    auto_from_parent=not any(auto_present)
    if auto_from_parent and not all(str(parent) in code_tables for parent in auto_parents):raise ValueError(f'{firmware_id}: Auto parent code tables missing')
    out.mkdir(parents=True,exist_ok=True)
    (out/'recipes_target.h').write_text(
        '/* Generated from native setting names and checked state routines. */\n'
        '#ifndef FUJIMOD_RECIPES_TARGET_H\n#define FUJIMOD_RECIPES_TARGET_H\n'
        +''.join(f'#define RECIPES_{name} {value:#x}u\n' for name,value in sorted(settings.items()))
        +''.join(f'#define RECIPES_{name} {value:#x}u\n' for name,value in (state|recall|custom|captions).items())
        +('#define RECIPES_ISO_CODE_FROM_PICKER 1\n' if iso_from_picker else '')
        +('#define RECIPES_AUTO_CODE_FROM_PARENT 1\n' if auto_from_parent else '')
        +('#define RECIPES_SAVE_ACTIVE_ON_LOAD 1\n' if firmware_id in SAVE_ACTIVE_ON_LOAD else '')
        +f'#define RECIPES_AUTO_PRESETS {AUTO_PRESETS.get(firmware_id,3)}\n'
        +f'#define RECIPES_CUSTOM_TREE {CUSTOM_TREE.get(firmware_id,0x29):#x}u\n'
        +'#endif\n')
    (out/'recipes_input_proof.json').write_text(json.dumps(dict(
        firmware=firmware_id,settings=settings,state=state,proof=proof,recall=recall_proof,rows=custom_proof,
        captions=caption_proof),indent=2)+'\n')
    from tools.bringup.locators import firmware_image
    from tools import discover_controls
    from decomp.mods.lib.resources import stock_choices
    from decomp.mods.lib.resources import stock_assignment_catalog
    from decomp.mods.lib.resources import stock_text
    from tools.bringup.locators import menu_captions
    for source in (path,path.with_name('input_names.json'),path.with_name('native_contracts.json'),
                   Path(firmware_image.__file__),Path(discover_controls.__file__),
                   Path(stock_choices.__file__),Path(stock_assignment_catalog.__file__),Path(stock_text.__file__),
                   Path(menu_captions.__file__)):
        stock.inputs[str(source.resolve().relative_to(ROOT))]=sha256(source.read_bytes()).hexdigest()
    return stock.inputs


if __name__=='__main__':run_generator(generate)
