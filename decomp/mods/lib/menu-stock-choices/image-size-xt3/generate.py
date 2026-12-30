#!/usr/bin/env python3
"""Native IMAGE SIZE L/M/S badges drawn from icons/size_*.svg, and the image-size hook sites."""
from enum import Enum
from hashlib import sha256
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[5]
from decomp.tools import stock_symbols
from decomp.mods.lib.native_ui import NativeCatalogOwner, contribute, numbers, plan_allocations
from tools import firmware_registry
from tools import stock_facts
from tools import function_bounds
from decomp.tools import mod_image_size
from decomp.tools import stock_code
from decomp.tools import mod_port
from decomp.mods.lib.menu_stock_choices.image_size_xt3 import size_badges
from decomp.mods.lib.resources.stock_choice_inputs import StockInputError, StockInputs

class Size(Enum):
    LARGE = 'l'
    MEDIUM = 'm'
    SMALL = 's'


# The native IMAGE SIZE popup and Fn records draw a 72x36 cell with the
# size plate at x 2..34, y 5..31 (stock records, measured for comparison).
CELL = size_badges.Cell(72, 36, (2, 5, 34, 31))


def resources():
    return {size: size_badges.badge(size.value, CELL) for size in Size}


def artwork_allocation(firmware_id):
    """Plan this contributor from the selected target's located stock limits."""
    stock = StockInputs(firmware_id)
    text = stock.fact('menu_supplementary_resources')
    bitmap = stock.fact('menu_resources')
    facts = stock.document['facts']
    if (facts['menu_supplementary_resources']['locator'] != 'supplementary_resources.locate'
            or facts['menu_resources']['locator'] != 'menu_layout.resources'):
        raise StockInputError('Aspect-ratio native artwork limits lack their getter locators')
    if not isinstance(text, dict) or not isinstance(bitmap, dict):
        raise StockInputError('Aspect-ratio native artwork limits are not located')
    try:
        plan = plan_allocations(text['last_id'], bitmap['last_index'])
    except (KeyError, ValueError) as error:
        raise StockInputError('Aspect-ratio native artwork limits cannot be allocated: ' + str(error)) from error
    return plan[NativeCatalogOwner.ASPECT_RATIO], stock.inputs


def generate_artwork(out, firmware_id):
    out.mkdir(parents=True, exist_ok=True)
    (text_first, first, _, _), inputs = artwork_allocation(firmware_id)
    header = ['#ifndef SHAPE_IMAGE_SIZE_ARTWORK_H', '#define SHAPE_IMAGE_SIZE_ARTWORK_H',
              'enum shape_size_native_resource {']
    c = ['#include "shape_image_size_artwork.h"']
    bitmaps, provenance = [], []
    for offset, (size, vector) in enumerate(resources().items()):
        resource = first + offset
        symbol = f'shape_size_{size.value}_native_gvff'
        width, height = (int(value) for value in vector.size)
        blob = vector.serialize()
        header.append(f'    SHAPE_SIZE_{size.value.upper()}_NATIVE_RESOURCE = {resource:#x}u,')
        c.append(f'const unsigned char {symbol}[] __attribute__((aligned(8))) = '+numbers(blob)+';')
        bitmaps.append(dict(symbol=symbol, width=width, height=height))
        source = size_badges.SOURCES[size.value]
        provenance.append(dict(size=size.name, source=str(source.relative_to(ROOT)),
                               source_sha256=sha256(source.read_bytes()).hexdigest(),
                               native_resource=hex(resource),
                               width=width, height=height, size_bytes=len(blob),
                               sha256=sha256(blob).hexdigest()))
    header.extend(['};', '#endif'])
    contribute(out, NativeCatalogOwner.ASPECT_RATIO, b'', bitmaps,
               allocation_ids=dict(text_first=text_first, bitmap_first=first))
    (out/'shape_image_size_artwork.h').write_text('\n'.join(header)+'\n')
    (out/'shape_image_size_artwork.c').write_text('\n'.join(c)+'\n')
    (out/'image-size-artwork.json').write_text(json.dumps(provenance, indent=2)+'\n')
    for path in (*size_badges.SOURCES.values(), size_badges.DIRECTORY/'size_badges.py',
                 ROOT/'tools/gvff_from_svg.py', ROOT/'tools/gvff.py'):
        _include_file(inputs, path)
    return inputs


def _include_file(inputs, path):
    path = Path(path).absolute()
    if path.is_relative_to(ROOT):
        relative = path.relative_to(ROOT)
    else:
        # Captured source trees link their immutable cache inputs. Raw-unit
        # registry paths may already be resolved through that cache symlink.
        relative = Path('.tools') / path.relative_to((ROOT / '.tools').resolve())
    logical = ROOT / relative
    if logical.resolve() != path.resolve():
        raise ValueError('Asset dependency differs from its repository path')
    inputs[str(relative)] = sha256(logical.read_bytes()).hexdigest()


def _include_target_files(inputs, target):
    """Hash every mapped image and target map used by the stock-byte proof."""
    firmware = firmware_registry.load(target['firmware'])
    _include_file(inputs, ROOT/'decomp/mods/targets'/f"{target['name']}.json")
    _include_file(inputs, firmware['_dir']/'firmware.json')
    if target.get('symbol_map'):
        _include_file(inputs, stock_facts.target_file(target, 'symbol_map'))
    for unit in target.get('stock_units', ['main']):
        manifest = firmware_registry.mapped_manifest(firmware, unit=unit)
        _include_file(inputs, firmware_registry.unit_path(firmware, 'mapped', unit)/'manifest.json')
        _include_file(inputs, function_bounds.slice_path(firmware))
        for section in manifest['sections']:
            _include_file(inputs, ROOT/section['file'])
    if target['firmware'] == 'x70-110':
        _include_file(inputs, ROOT/'decomp/tools/build.py')
        for symbol_file in stock_symbols.input_files(firmware):
            _include_file(inputs, symbol_file)


def generate_hook_sites(out, firmware_id):
    """Generate the source guard and target-local shared return from checked bytes."""
    target, stocks, target_rows, _ = mod_port.load_target(firmware_id)
    if target.get('firmware') != firmware_id:
        raise ValueError('Aspect-ratio target identity differs from selected firmware')

    if firmware_id == 'x70-110':
        target_read = stock_code.reader(firmware_registry.regions(firmware_registry.load('x70-110')))
    else:
        target_read = stock_code.reader([(item['base'], item['data']) for item in stocks])

    source_read = stock_code.reader(firmware_registry.regions(firmware_registry.load('x70-110')))
    try:
        selected = mod_image_size.resolve_pair(target, target_rows, source_read, target_read)
    except mod_image_size.ImageSizeError as error:
        raise StockInputError('Aspect-ratio image-size setting is not located: ' + str(error)) from error
    source = selected['source']
    target_result = selected['target']
    source_hook_offset = source['hook_address'] - source['function_address']
    target_return_offset = target_result['return_address'] - target_result['function_address']
    proof = dict(firmware=firmware_id, setting_name='UI_SETP_PIXEL',
                 source=source, target=target_result,
                 source_hook_offset=source_hook_offset,
                 target_hook_offset=target_result['hook_address']-target_result['function_address'],
                 target_return_offset=target_return_offset)
    (out/'shape_image_size_hook_sites.h').write_text(
        '#ifndef SHAPE_IMAGE_SIZE_HOOK_SITES_H\n'
        '#define SHAPE_IMAGE_SIZE_HOOK_SITES_H\n'
        f'#define SHAPE_IMAGE_SIZE_CURRENT_HOOK_OFFSET {source_hook_offset:#x}\n'
        f'#define SHAPE_IMAGE_SIZE_CURRENT_RETURN_OFFSET {target_return_offset:#x}\n'
        f'#define SHAPE_IMAGE_SIZE_CURRENT_EXPECTED_WORD {source["hook_expected_word"]:#x}\n'
        '#endif\n')
    (out/'image-size-hook-sites.json').write_text(json.dumps(proof, indent=2)+'\n')

    inputs = {}
    for stock in {id(selected['source_inputs']): selected['source_inputs'],
                  id(selected['target_inputs']): selected['target_inputs']}.values():
        inputs.update(stock.inputs)
    for path in (ROOT/'decomp/tools/mod_image_size.py', ROOT/'decomp/tools/mod_symbols.py', ROOT/'decomp/tools/stock_code.py',
                 ROOT/'decomp/tools/mod_port.py', ROOT/'decomp/tools/mod.py',
                 ROOT/'decomp/tools/build.py', ROOT/'decomp/mods/lib/native_ui.py',
                 ROOT/'decomp/mods/lib/resources/stock_choice_inputs.py',
                 ROOT/'tools/firmware_registry.py'):
        _include_file(inputs, path)
    _include_target_files(inputs, target)
    _include_target_files(inputs, selected['source_inputs'].target)
    return inputs


def generate(out, firmware_id):
    out.mkdir(parents=True, exist_ok=True)
    artwork_inputs = generate_artwork(out, firmware_id)
    inputs = generate_hook_sites(out, firmware_id)
    inputs.update(artwork_inputs)
    return inputs


if __name__ == '__main__':
    from decomp.mods.lib.resources.stock_choice_inputs import run_generator
    run_generator(generate)
