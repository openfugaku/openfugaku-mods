#!/usr/bin/env python3
"""Bind the native keyboard scene, command, captions and bitmap resources."""
from hashlib import sha256
import json
import struct
from pathlib import Path
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs, StockInputError, run_generator

BITMAPS = {'FIELD': 0x286, 'LEFT': 0x3e0, 'RIGHT': 0x3e1, 'CURSOR': 0x491}
TEXTS = {'TITLE': 0xb15, 'BORDER': 0xb16}

def keyboard_tables(stock, reference):
    """The imported layout and navigation bytes consumed by the renderer."""
    from tools import firmware_registry

    def table(body, name, size):
        row = body.rows.get(name)
        if row is None:
            raise ValueError('Keyboard table lacks a checked symbol: ' + name)
        address = int(row['other_address'], 0)
        unit = row.get('other_unit', 'main')
        if body.entry['decomp']['matching']:
            raw = body.read(address, size)
        else:
            matches = [data[address - base:address - base + size]
                       for base, data in firmware_registry.regions(body.entry, unit)
                       if base <= address and address + size <= base + len(data)]
            if len(matches) != 1:
                raise ValueError('Keyboard table lacks one complete unit extent: ' + name)
            raw = matches[0]
        return raw, dict(address=address, unit=unit, size=size, sha256=sha256(raw).hexdigest())

    proof = {}
    for name, size in (('playback_text_key_pages', 3 * 43 * 5),
                       ('ov48u_password_layouts', 3 * 44 * 24)):
        source, source_proof = table(reference, name, size)
        target, target_proof = table(stock, name, size)
        if name == 'playback_text_key_pages':
            if source != target:
                raise ValueError('Native keyboard navigation/characters differ from the checked algorithm')
            if any(target[page * 215 + key * 5 + direction] >= 43
                   for page in range(3) for key in range(43) for direction in range(4)):
                raise ValueError('Native keyboard neighbor exceeds its 43-key page')
        else:
            source_words = struct.unpack('<792I', source)
            target_words = struct.unpack('<792I', target)
            if any(a != b for i, (a, b) in enumerate(zip(source_words, target_words)) if i % 6 not in (3, 4)):
                raise ValueError('Native keyboard key kinds, text or geometry differ')
            if any(struct.unpack_from('<I', target, page * 0x420 + 43 * 24)[0] != 5 for page in range(3)):
                raise ValueError('Native keyboard page lacks its bounded sentinel')
        proof[name] = dict(source=source_proof, target=target_proof)
    return proof

def stock_keyboard_bodies():
    """The bodies lib.json links the stock keyboard for."""
    sources = json.loads((Path(__file__).with_name('lib.json')).read_text()).get('target_sources', {})
    return {firmware for firmware, files in sources.items() if 'stock_keyboard.c' in files}


def generate(out, firmware_id):
    if firmware_id not in stock_keyboard_bodies():
        return {}
    from tools.bringup.locators.corpus import Corpus
    from tools.bringup.locators import menu_layout, menu_scenes
    from tools import firmware_registry
    from decomp.mods.lib.resources import stock_text
    stock = StockInputs(firmware_id)
    corpus = Corpus(firmware_id)
    reference_stock = StockInputs('x70-110')
    try:
        table_proof = keyboard_tables(stock, reference_stock)
        _, _, proof = menu_scenes.callback_entry(corpus, 'UILIB_SUB_SCR_WLANNAMESET')
        if proof['table']['stride'] != 28:
            raise ValueError('Keyboard event row stride differs')
        command = menu_layout.enum_names(corpus, 'UI_LIB_WLAN_WLANNAMESET')['UI_LIB_WLAN_WLANNAMESET']
        reference = menu_layout.reference_resources(corpus)['records']
        resources = menu_layout.resources(corpus)['records']
        fields = ('width', 'height', 'kind', 'payload_size', 'payload_sha256')
        bitmap_ids = {}
        for name, index in BITMAPS.items():
            source = reference[index]
            matches = [r for r in resources if r.get('payload_sha256') and
                       all(r.get(field) == source[field] for field in fields)]
            if len(matches) != 1:
                raise ValueError(f'Keyboard bitmap {index:#x}: {len(matches)} exact target resources')
            bitmap_ids[name] = matches[0]['id']
        captions = stock_text.Captions(corpus)
        texts = {name: captions.match(index)[0] for name, index in TEXTS.items()}
    except (ValueError, KeyError) as error:
        raise StockInputError('Native keyboard contract unavailable: ' + str(error)) from error
    out.mkdir(parents=True, exist_ok=True)
    (out / 'stock_keyboard.generated.h').write_text(
        '/* Generated from checked native keyboard scene and resources. */\n'
        '#ifndef FM_TEXT_ENTRY_TARGET_H\n#define FM_TEXT_ENTRY_TARGET_H\n'
        f'#define FM_TEXT_ENTRY_SCENE {proof["scene"]:#x}u\n'
        f'#define FM_TEXT_ENTRY_COMMAND {command:#x}u\n'
        + ''.join(f'#define FM_TEXT_ENTRY_BITMAP_{name} {value:#x}u\n' for name, value in bitmap_ids.items())
        + ''.join(f'#define FM_TEXT_ENTRY_TEXT_{name} {value:#x}u\n' for name, value in texts.items())
        + '#endif\n')
    (out / 'stock_keyboard_contract.generated.json').write_text(json.dumps(dict(
        tables=table_proof, scene=proof, command=command, bitmaps=bitmap_ids,
        captions=texts, limits='Static native layout, navigation and resource bindings; execution unconfirmed'),
        indent=2) + '\n')
    from tools.bringup.locators import menu_captions
    for module in (menu_layout, menu_scenes, stock_text, menu_captions):
        path = Path(module.__file__)
        stock.inputs[str(path.resolve().relative_to(firmware_registry.ROOT))] = sha256(path.read_bytes()).hexdigest()
    return stock.inputs

if __name__ == '__main__':
    run_generator(generate)
