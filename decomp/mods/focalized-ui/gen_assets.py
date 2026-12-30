#!/usr/bin/env python3
"""Generate the Focalized UI artwork and resource tables.

The hand-authored artwork and resource files name stock references already
used by the body adapters. Missing names and identity evidence refuse rather
than falling back. test_resource_catalog.py checks those identities against
one booted stock English catalog and the firmware FDL/GVFF resources.
Each selected target produces component_assets.c and resources.h in --out.
The C template owns algorithms only; the JSON inputs own resource values.

Run by the build as `gen_assets.py --out OUT --target TARGET --inputs RECEIPT`
(decomp/tools/modassets.py, "generate").
"""
from hashlib import sha256
import json
from pathlib import Path
import re
from tempfile import NamedTemporaryFile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]

from decomp.mods.lib.resources.stock_choice_inputs import StockInputError, run_generator  # noqa: E402

OUTPUT = 'component_assets.c'
ROLE_NAME = re.compile(r'[A-Z][A-Z0-9_]*')
HEX = re.compile(r'0[xX][0-9A-Fa-f]+')
ARTWORK_BY_FIRMWARE = {'xe2-411': 'xe2', 'xe2s-111': 'xe2'}


def generate(out, firmware_id):
    artwork = ARTWORK_BY_FIRMWARE.get(firmware_id, firmware_id)
    path = HERE / 'assets' / f'{artwork}.json'
    if not path.is_file():
        raise StockInputError(f'{firmware_id}: no assets/{artwork}.json fact')
    inputs = {}

    def read(path):
        data = path.read_bytes()
        inputs[str(path.relative_to(ROOT))] = sha256(data).hexdigest()
        return data

    data = read(path)
    document = json.loads(data)
    if not isinstance(document, dict) or not document:
        raise StockInputError(f'{firmware_id}: assets/{artwork}.json must name roles')

    def number(value, name, field):
        if not isinstance(value, str) or not HEX.fullmatch(value):
            raise StockInputError(
                f'{firmware_id}: {name}.{field} must be a hexadecimal string')
        result = int(value, 16)
        if result > 0xffffffff:
            raise StockInputError(f'{firmware_id}: {name}.{field} exceeds 32 bits')
        return result

    vocabulary_path = HERE.parent / 'lib/focal/components/include/focal_list_page.h'
    vocabulary = read(vocabulary_path).decode().split('enum Focal_AssetRole {', 1)[1].split('};', 1)[0]
    required_roles = re.findall(r'FOCAL_ASSET_([A-Z0-9_]+)', vocabulary)
    for name in required_roles:
        if name != 'NONE' and not name.startswith('TAB_') and name not in document:
            raise StockInputError(f'{firmware_id}: no artwork.{name} resource fact')

    roles = []
    owners = {}
    for name, entry in document.items():
        if not isinstance(name, str) or not ROLE_NAME.fullmatch(name):
            raise StockInputError(f'{firmware_id}: invalid asset role name {name!r}')
        if name == 'NONE':
            raise StockInputError(f'{firmware_id}: NONE is not a resolved asset role')
        if not isinstance(entry, dict) or set(entry) != {'resolve', 'matches'}:
            raise StockInputError(
                f'{firmware_id}: {name} must contain resolve and matches')
        resolve = entry['resolve']
        if not isinstance(resolve, dict) or len(resolve) != 1:
            raise StockInputError(
                f'{firmware_id}: {name}.resolve must name one glyph or vector')
        kind, literal = next(iter(resolve.items()))
        if kind not in ('glyph', 'vector'):
            raise StockInputError(
                f'{firmware_id}: {name}.resolve must name a glyph or vector')
        resolved = number(literal, name + '.resolve', kind)
        matches = entry['matches']
        if not isinstance(matches, list):
            raise StockInputError(f'{firmware_id}: {name}.matches must be a list')
        values = [number(value, name, 'matches') for value in matches]
        for value in values:
            if value in owners:
                raise StockInputError(
                    f'{firmware_id}: artwork {value:#x} names both '
                    f'{owners[value]} and {name}')
            owners[value] = name
        roles.append((name, values, kind, resolved))

    resource_path = HERE / 'assets' / f'resources-{firmware_id}.json'
    if not resource_path.is_file():
        raise StockInputError(f'{firmware_id}: no assets/resources-{firmware_id}.json fact')
    facts = json.loads(read(resource_path))

    def member(section, name):
        values = facts.get(section)
        if not isinstance(values, dict) or name not in values:
            raise StockInputError(f'{firmware_id}: no {section}.{name} resource fact')
        entry = values[name]
        qualified = section + '.' + name
        if not isinstance(entry, dict):
            raise StockInputError(f'{firmware_id}: no {qualified}.id resource fact')
        value = number(entry.get('id'), qualified, 'id')
        if section == 'resources':
            if not isinstance(entry.get('english_text'), str):
                raise StockInputError(f'{firmware_id}: no {qualified}.english_text resource fact')
            glyphs = entry.get('glyphs')
            if not isinstance(glyphs, list) or any(
                    not isinstance(glyph, str) or not re.fullmatch(r'U\+[0-9A-F]{4,6}', glyph)
                    for glyph in glyphs):
                raise StockInputError(f'{firmware_id}: no {qualified}.glyphs resource fact')
        elif section in ('key_glyphs', 'badge_glyphs'):
            if entry.get('code_point') != f'U+{value:04X}':
                raise StockInputError(f'{firmware_id}: {qualified}.code_point differs from its id')
            for field in ('record_sha256', 'program_sha256'):
                if not isinstance(entry.get(field), str) or not re.fullmatch('[0-9a-f]{64}', entry[field]):
                    raise StockInputError(f'{firmware_id}: no {qualified}.{field} resource fact')
            number(entry.get('record_offset'), qualified, 'record_offset')
            if type(entry.get('program_size')) is not int or entry['program_size'] < 0:
                raise StockInputError(f'{firmware_id}: no {qualified}.program_size resource fact')
        elif section in ('key_vectors', 'vectors'):
            if not isinstance(entry.get('data_sha256'), str) or not re.fullmatch('[0-9a-f]{64}', entry['data_sha256']):
                raise StockInputError(f'{firmware_id}: no {qualified}.data_sha256 resource fact')
            number(entry.get('data_address'), qualified, 'data_address')
            for field in ('width', 'height', 'kind', 'data_size'):
                if type(entry.get(field)) is not int or entry[field] < 0:
                    raise StockInputError(f'{firmware_id}: no {qualified}.{field} resource fact')
        elif section == 'encoding':
            if not isinstance(entry.get('evidence'), str) or not entry['evidence']:
                raise StockInputError(f'{firmware_id}: no {qualified}.evidence resource fact')
        return value

    # These are the semantic inputs used by the adapter, not default values.
    required = {
        'resources': (
            'ERASE_TITLE', 'ERASE_ONE_QUESTION', 'ERASE_ALL_QUESTION',
            'ERASE_ALL_WARNING', 'ERASE_SELECTED_QUESTION', 'ERASE_SELECTED_WARNING',
            'SELECT_FRAMES_KEYS',
            'PROTECT_TITLE', 'PROTECT_ALL_QUESTION', 'UNPROTECT_ALL_QUESTION',
            'PROTECT_ALL_DETAIL', 'PROTECT_QUESTION', 'UNPROTECT_QUESTION',
            'RED_EYE_TITLE', 'RED_EYE_QUESTION', 'RED_EYE_UNDETECTABLE', 'FORMAT_TITLE', 'FORMAT_QUESTION',
            'FORMAT_WARNING', 'CONFIRM_ACCEPT', 'CONFIRM_CANCEL',
            'WIRELESS_RESET_TITLE', 'WIRELESS_RESET_QUESTION',
            'LCD_BRIGHTNESS_TITLE', 'LCD_COLOR_TITLE', 'LCD_SLIDER_HINTS'),
        'key_glyphs': ('SPACER', 'CANCEL', 'CONFIRM', 'DISPLAY', 'DOWN', 'LEFT', 'RIGHT', 'UP'),
        'key_vectors': ('CANCEL', 'CONFIRM', 'DOWN', 'LEFT', 'RIGHT', 'UP'),
        'badge_glyphs': ('SHUTTER_PRIORITY', 'APERTURE_PRIORITY', 'MANUAL', 'PROGRAM'),
    }
    required['resources'] += (
        'SHOOTING_SPECIAL_HEADING', 'SHOOTING_AUTO', 'SHOOTING_ADVANCED_SR_AUTO',
        'SHOOTING_PORTRAIT', 'SHOOTING_LANDSCAPE', 'SHOOTING_SPORT', 'SHOOTING_PANORAMA',
        'SHOOTING_MULTIPLE_EXPOSURE', 'SHOOTING_ADVANCED_FILTER', 'SHOOTING_PROGRAM',
        'SHOOTING_SHUTTER_PRIORITY', 'SHOOTING_APERTURE_PRIORITY', 'SHOOTING_MANUAL',
        'SHOOTING_MOVIE', 'SET_END_HINTS', 'SET_CANCEL_HINTS', 'INTERVAL_END_HINTS',
        'INTERVAL_START_HINTS', 'INTERVAL_SECTION', 'INTERVAL_COUNT_SECTION',
        'INTERVAL_LATER', 'INTERVAL_ESTIMATED_START', 'INTERVAL_TITLE',
        'INTERVAL_START_TITLE', 'FILM_SIMULATION_TITLE', 'WHITE_BALANCE_SHIFT_TITLE',
        'WHITE_BALANCE_TITLE', 'SET_WORD', 'SHIFT_WORD', 'SHOOTING_MENU_TITLE',
        'DATE_TIME_TITLE', 'TIME_DIFFERENCE_TITLE', 'FN_SETTING_TITLE', 'COLOR_TEMPERATURE',
        'CHECKLIST_TITLE', 'CHECKLIST_EXIT_HINT', 'Q_SET_HINT',
        'INSTAX_PRINTER_TITLE', 'INSTAX_SSID', 'INSTAX_PASSWORD',
    )
    required['vectors'] = (
        'CHECKBOX_ON', 'CHECKBOX_OFF', 'INTERVAL_CLOCK', 'INTERVAL_COUNT',
        'WHITE_BALANCE_SHIFT', 'FACE_DETECTION', 'FN_BUTTONS', 'FN_LEADERS', 'KEYBOARD_SPACE',
        'KEYBOARD_LEFT', 'KEYBOARD_RIGHT', 'KEYBOARD_LEFT_MARK', 'KEYBOARD_RIGHT_MARK',
    )
    required['badge_glyphs'] += (
        'QUICK_MENU', 'COLOR_TEMPERATURE',
    )
    required['encoding'] = (
        'CAPTION_LAST', 'GLYPH_FIRST', 'GLYPH_LAST', 'ICON_LAST',
        'BYTE_GLYPH_FIRST', 'BYTE_GLYPH_LAST', 'VECTOR_TAG_MASK', 'VECTOR_TAG')
    header = [f'/* Generated by gen_assets.py from assets/resources-{firmware_id}.json. */',
              '#ifndef FOCALIZED_RESOURCES_H', '#define FOCALIZED_RESOURCES_H', '']
    prefixes = {'resources': 'RESOURCE', 'key_glyphs': 'KEY_GLYPH',
                'key_vectors': 'KEY_VECTOR', 'vectors': 'VECTOR', 'badge_glyphs': 'BADGE_GLYPH',
                'encoding': 'ENCODING'}
    for section, names in required.items():
        for name in names:
            header.append(f'#define FOCALIZED_{prefixes[section]}_{name} {member(section, name):#x}u')
    header += ['', '#endif', '']

    lines = ['static const struct artwork_role artwork_roles[] = {']
    for name, values, _, _ in roles:
        for value in values:
            lines.append(f'    {{{value:#x}u, FOCAL_ASSET_{name}}},')
    lines += ['};', '', 'static const struct asset_resolution asset_resolutions[] = {']
    for name, _, kind, resolved in roles:
        lines.append(f'    {{FOCAL_ASSET_{name}, {resolved:#x}u, FOCAL_ASSET_KIND_{kind.upper()}}},')
    lines += ['};']
    template_path = HERE / 'assets/implementation.c.in'
    source = read(template_path).decode().replace('@ARTWORK_TABLES@', '\n'.join(lines))
    source = (f'/* Generated by gen_assets.py for {firmware_id}; do not edit. */\n'
              '#include "resources.h"\n' + source)
    source += '\nint Focalized_x70SquareKey(unsigned int id)\n{\n    return '
    source += ' ||\n           '.join(f'id == FOCALIZED_KEY_VECTOR_{name}' for name in required['key_vectors'])
    source += ';\n}\n'
    source += """
struct Focal_BadgeAsset Focalized_badgeAsset(unsigned int glyph, unsigned char accent)
{
    if (accent == FOCAL_ACCENT_GREEN)
        return (struct Focal_BadgeAsset){.vector = X70_ICON_PLAYBACK};
    if (accent == FOCAL_ACCENT_BLUE)
        return (struct Focal_BadgeAsset){.vector = X70_ICON_WRENCH};
    switch (glyph) {
    case FOCALIZED_BADGE_GLYPH_SHUTTER_PRIORITY:
        return (struct Focal_BadgeAsset){.label = "S"};
    case FOCALIZED_BADGE_GLYPH_APERTURE_PRIORITY:
        return (struct Focal_BadgeAsset){.label = "A"};
    case FOCALIZED_BADGE_GLYPH_MANUAL:
        return (struct Focal_BadgeAsset){.label = "M"};
    case FOCALIZED_BADGE_GLYPH_PROGRAM:
        return (struct Focal_BadgeAsset){.label = "P"};
    default:
        return (struct Focal_BadgeAsset){0};
    }
}
"""
    outputs = {OUTPUT: source, 'resources.h': '\n'.join(header)}
    out.mkdir(parents=True, exist_ok=True)
    for name, contents in outputs.items():
        path = out / name
        if not path.is_file() or path.read_text() != contents:
            with NamedTemporaryFile(mode='w', dir=out, prefix=name + '.', delete=False) as stream:
                stream.write(contents)
                temporary = Path(stream.name)
            temporary.replace(path)
    return inputs


if __name__ == '__main__':
    run_generator(generate)
