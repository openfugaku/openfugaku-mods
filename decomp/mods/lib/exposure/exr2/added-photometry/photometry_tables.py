#!/usr/bin/env python3
"""Generate verified native photometry tables and resources; no camera I/O."""
import argparse
import hashlib
import importlib.util
from importlib import import_module
import json
from pathlib import Path
import struct
import sys

from tools.firmware_registry import load, path, source_path
from tools.film_sim_recipes import Firmware
from decomp.mods.lib.native_ui import (NativeCatalogOwner, numbers, pointer, plan_allocations,
                                       contribute, function_entry, instruction_site, data_site, word_hook)
from decomp.mods.lib.resources.stock_choice_inputs import StockInputError, StockInputs
from tools.bringup.locators.corpus import Corpus

ROOT = Path(__file__).resolve().parents[6]

photometry_data = import_module("decomp.mods.lib.exposure.exr2.added-photometry.photometry_target")
playback_target = import_module("decomp.mods.lib.exposure.exr2.added-photometry.playback_target")
jpeg_source_target = import_module("decomp.mods.lib.exposure.exr2.added-photometry.jpeg_source_target")

END = 0x7ffffffe
# The last root is the native Q photometry leaf's table ID, NOT its namespace.
# Namespace ad points to the Q root, which is too deep for read_child_record_word.
MENUS = [(1, 0xa8da74, 0xa96efc, 0xa97bf4),
         (0x8f, 0xa951a0, 0xa96efc, 0xa97bf4),
         (0x2d4, 0xa97e50, 0xa91074, 0xaa222c)]
DESCRIPTION_TEXT = 'HIGHLIGHT'
# Dedicated FONT_ICON.FDL glyph, installed by the icon generator's guards.
HIGHLIGHT_INLINE_GLYPHS = (0xf6ff,)
PHOTOMETRY_SYMBOLS = ('ui_setting_availability', 'capture_build_metadata_blocks',
                      'ov48b_draw_landscape_status_panel', 'overlay_setting_value_with_overrides',
                      'ui_photometry_picker_node', 'ui_photometry_fn_picker_node',
                      'ui_photometry_q_picker_node', 'ui_photometry_records',
                      'ui_photometry_q_records')


def stock_multi_text(original):
    """Read English short-name 459 from its stock flash-backed catalog."""
    # This language catalog is not part of the analysis ELF. The stock loader
    # copies flash 0x1740000 to RAM 0x600000 (delta 0x1140000).
    def read(address, size):
        offset = 0x25c + 0x1140000 + address
        return original[offset:offset+size].translate(bytes(255-n for n in range(256)))
    metrics = struct.unpack('<I', read(0x6103e0 + 0x459*8 + 4, 4))[0]
    text = struct.unpack('<I', read(metrics, 4))[0]
    values = list(struct.unpack('<28H', read(text, 56)))
    values = values[:values.index(0)+1]
    if values != [0xf091, *map(ord, 'MULTI'), 0]:
        raise ValueError('Stock English MULTI short-name encoding/spacing changed')
    return values


def highlight_name_text(original):
    stock = stock_multi_text(original)
    # Keep the stock spacing and ASCII name encoding after the dedicated glyph.
    spacing = stock[1:-6]
    return [*HIGHLIGHT_INLINE_GLYPHS, *spacing, *map(ord, 'HIGHLIGHT'), 0]


def sha(data):
    return hashlib.sha256(data).hexdigest()


def setting_code(stock):
    codes = [code for code, setting in stock.setting_names.items()
             if setting == 'UI_SETP_PHOTOMETRYMODE']
    if len(codes) != 1:
        raise StockInputError(f'{stock.firmware_id}: photometry setting code is not located')
    return codes[0]


def photometry_target(firmware_id):
    """Selected photometry data, independent of display renderer enrollment.

    X70/E2/E2S require their own checked data contracts. Other catalog-only
    consumers retain the explicit X70 reference view, recorded as fallback.
    """
    stock = StockInputs(firmware_id)
    # Data qualification is independent of renderer enrollment. These bodies
    # must never fall back merely because a display function is unresolved.
    if firmware_id in photometry_data.TARGETS:
        return stock, Corpus(firmware_id), setting_code(stock)
    if not all(name in stock.rows for name in PHOTOMETRY_SYMBOLS):
        stock = StockInputs('x70-110')
        return stock, Corpus('x70-110'), setting_code(stock)
    return stock, Corpus(firmware_id), setting_code(stock)


def exif_block(corpus, entry):
    """The stock block that maps photometry to EXIF MeteringMode."""
    found = []
    for address in range(entry - 0x8000, entry + 0x10000, 4):
        try:
            words = [int.from_bytes(corpus.read(address + 4 * index, 4), 'little')
                     for index in range(7)]
        except (ValueError, KeyError):
            continue
        if words[0] >> 28 != 0xe or words[0] & 0x0ff0ffff != 0x0350001f:
            continue
        if words[1] != 0x13a02005 or words[2] & 0xffff0fff != 0x13a00f5d:
            continue
        if words[3] & 0xfff0ffff != 0x118020b3:
            continue
        offset = words[4] & 0xffffff
        if offset & 0x800000:
            offset -= 0x1000000
        target = address + 16 + 8 + 4 * offset
        if words[4] >> 28 != 0x1 or (words[4] & 0x0f000000) != 0x0a000000:
            continue
        load = words[5]
        if load >> 28 != 0xe or load & 0xfff0f000 != 0xe5903000:
            continue
        if words[6] != 0xe3530000:
            continue
        exif_field = moved_immediate(words[2], words[3] & 0xf, words[2] >> 28)
        if exif_field is None:
            continue
        found.append(dict(site=address + 20, snapshot=(load >> 16) & 0xf,
                          field=load & 0xfff, exif=(words[3] >> 16) & 0xf,
                          exif_field=exif_field,
                          after_ldr=address + 24, after_block=target, word=load))
    if len(found) != 1:
        raise ValueError(f'Photometry EXIF block has {len(found)} candidates')
    return found[0]


def moved_immediate(word, register, condition=0xe):
    if word >> 28 != condition or (word >> 12) & 0xf != register:
        return None
    if word & 0x0ff00000 == 0x03000000:
        return ((word >> 16) & 0xf) << 12 | (word & 0xfff)
    if word & 0x0ff00000 == 0x03a00000:
        imm8 = word & 0xff
        rotate = ((word >> 8) & 0xf) * 2
        return ((imm8 >> rotate) | (imm8 << (32 - rotate))) & 0xffffffff if rotate else imm8
    return None


def branch_target(word, address):
    if word & 0x0e000000 != 0x0a000000:
        return None
    offset = word & 0xffffff
    if offset & 0x800000:
        offset -= 0x1000000
    return address + 8 + 4 * offset


def availability_guard(corpus, entry, code):
    """The photometry guard and the shared return in an availability body."""
    ranges = corpus.function_ranges(entry)
    guards = []
    counts = {}
    for lo, hi in ranges:
        for address in range(lo, hi - 12, 4):
            word = int.from_bytes(corpus.read(address, 4), 'little')
            if word & 0x0ff0ffff == 0x03500003:
                branch = int.from_bytes(corpus.read(address + 4, 4), 'little')
                if branch >> 28 == 1 and branch_target(branch, address + 4) is not None:
                    if (moved_immediate(int.from_bytes(corpus.read(address + 8, 4), 'little'), 0) == code
                            and (int.from_bytes(corpus.read(address + 12, 4), 'little') >> 24) == 0xeb):
                        guards.append(dict(address=address, word=word))
            if word >> 28 == 0xe and word & 0x0e000000 == 0x0a000000:
                target = branch_target(word, address)
                counts[target] = counts.get(target, 0) + 1
    if len(guards) != 1 or not counts:
        raise ValueError('Photometry availability guard is not unique')
    tail = max(counts, key=counts.get)
    return guards[0], tail


def icon_module():
    script = Path(__file__).with_name('highlight_icons.py')
    spec = importlib.util.spec_from_file_location('highlight_icons', script)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def icon_blobs(blobs, prefix=''):
    """One native icon record per role, compiled from the owner's SVG artwork."""
    module = icon_module()
    if tuple(blobs) != module.ROLES:
        raise ValueError('Expected all four native highlight icon roles')
    return [dict(style=prefix+role, width=module.SIZES[role][0], height=module.SIZES[role][1],
                 blob=blobs[role]) for role in module.ROLES]


def raw_highlight_icon_module():
    script=Path(__file__).with_name('raw_highlight_icons.py')
    spec=importlib.util.spec_from_file_location('raw_highlight_icons',script)
    result=importlib.util.module_from_spec(spec);spec.loader.exec_module(result)
    return result


def catalog_allocation(firmware_id):
    """Select highlight-meter's IDs from the target's located stock bounds."""
    stock = StockInputs(firmware_id)
    text = stock.fact('menu_supplementary_resources')
    bitmap = stock.fact('menu_resources')
    facts = stock.document['facts']
    if (facts['menu_supplementary_resources']['locator'] != 'supplementary_resources.locate'
            or facts['menu_resources']['locator'] != 'menu_layout.resources'):
        raise StockInputError('Highlight-meter catalog limits lack their getter locators')
    if not isinstance(text, dict) or not isinstance(bitmap, dict):
        raise StockInputError('Highlight-meter catalog limits are not located')
    try:
        plan = plan_allocations(text['last_id'], bitmap['last_index'])
    except (KeyError, ValueError) as error:
        raise StockInputError('Highlight-meter catalog limits cannot be allocated: ' + str(error)) from error
    allocation = plan[NativeCatalogOwner.ADDED_PHOTOMETRY]
    native_ui = ROOT/'decomp/mods/lib/native_ui.py'
    stock.inputs[str(native_ui.relative_to(ROOT))] = sha(native_ui.read_bytes())
    return allocation, stock.inputs


def generate(out, *, firmware_id, raw_highlight=False):
    count=5 if raw_highlight else 4
    (name_first, icon_first, text_capacity, bitmap_capacity), inputs = catalog_allocation(firmware_id)
    jpeg_source, jpeg_inputs = jpeg_source_target.source_policy(firmware_id)
    inputs.update(jpeg_inputs)
    short_name, description = name_first+1, name_first+2
    out.mkdir(parents=True, exist_ok=True)
    registry = load('x70-110')
    original = source_path(registry).read_bytes()
    if sha(original) != registry['source']['sha256']:
        raise ValueError('Registered X70 DAT hash mismatch')
    fw = Firmware(path(registry, 'mapped')/'x70-110.elf')
    target_stock, target_corpus, photometry = photometry_target(firmware_id)
    table_values, table_proof = photometry_data.checked_tables(target_stock) if firmware_id in photometry_data.TARGETS else ({}, None)
    photometry_identity = photometry_data.origin(target_stock, firmware_id)
    table_identity = (photometry_identity if table_proof else
                      photometry_data.origin(StockInputs('x70-110'), firmware_id))
    inputs.update(target_stock.inputs)
    playback = None
    if firmware_id in photometry_data.TARGETS:
        # Qualified runtime bodies require their own eligible getter. Other
        # catalog-only contributions emit no runtime offset, never X70's.
        playback_stock = playback_target.selected_stock(firmware_id)
        playback = playback_target.playback_field(playback_stock)
        if playback['firmware'] != firmware_id:
            raise StockInputError('Highlight playback field is not from the selected firmware')
        inputs.update(playback_stock.inputs)
        for file in playback_target.input_paths(playback_stock):
            inputs[str(file.relative_to(ROOT))] = sha(file.read_bytes())
    for file in photometry_data.input_paths(firmware_id):
        inputs[str(file.relative_to(ROOT))] = sha(file.read_bytes())
    c = ['#include "x70mod.h"', '#include "highlight_gen.h"',
         'long long highlight_status_value(unsigned int);',
         'int highlight_playback_meter_matches(int);']
    assembly = ['#include "x70mod.h"', '.syntax unified', '.arm']
    guards = []
    extra=[(*raw_highlight_icon_module().raw_highlight_fdl(fw),"raw_highlight_fdl_program")] if raw_highlight else []
    inline = icon_module().fdl_assets(fw,glyphs=extra)
    if HIGHLIGHT_INLINE_GLYPHS != (inline['code'],):
        raise ValueError('Inline resource and installed FDL code disagree')
    c.append(inline['c'])
    assembly.append(inline['assembly'])
    guards.extend(inline['guards'])

    def hook(addr, expression, expected):
        if fw.u32(addr) != expected:
            raise ValueError(f'Stock guard changed at {addr:#x}')
        site=data_sites.get(addr) or instruction_site(addr)
        expected_site=expected_data.get(expected,expected)
        word_hook(fw,assembly,guards,'highlight',site,expression.replace('(unsigned int)','').strip(),expected_site,
                  phase=('main' if site.symbol.endswith('_node') and site.offset == 0x1c else 'startup')
                  if addr in data_sites else None)

    named_data={n:data_site(n) for n in (
        'ui_photometry_picker_node','ui_photometry_fn_picker_node','ui_photometry_q_picker_node',
        'ui_photometry_children','ui_photometry_q_children','ui_photometry_records',
        'ui_photometry_q_records','ui_photometry_conversion','ui_photometry_availability',
        'ui_photometry_conversion_slot','ui_photometry_availability_slot')}
    expected_data={site.address:site for site in named_data.values()}
    data_sites={named_data[n].address:named_data[n] for n in
                ('ui_photometry_conversion_slot','ui_photometry_availability_slot')}
    for name in ('ui_photometry_picker_node','ui_photometry_fn_picker_node','ui_photometry_q_picker_node'):
        for offset in (0x18,0x1c):
            site=data_site(name,offset);data_sites[site.address]=site

    def array(name, rows, const='const '):
        c.append(const+'unsigned int '+name+'[] = '+numbers([v for row in rows for v in row])+';')

    def ptr(addr, register, symbol, low, high, condition=''):
        pointer(fw, assembly, guards, 'highlight', addr, register, symbol, low, high, condition)

    # Format 2 is unsupported in stock photometry. Preserve that sentinel.
    # The fourth physical column is retained (format 4 itself is invalid);
    # capture EXIF uses the separately verified native writer hook.
    rows = ([table_values['ui_photometry_conversion'][i:i+4] for i in range(0,16,4)]
            if table_proof else [list(struct.unpack('<4I', fw.read(0xa732a4+16*i, 16))) for i in range(4)])
    if rows != [[0,END,0,3],[1,END,1,4],[2,END,2,1],[65535]*4]:
        raise ValueError('Photometry conversion layout changed')
    array('highlight_conversion', rows[:-1]+[[3,END,3,255]]+([[4,END,4,254]] if raw_highlight else [])+[rows[-1]])
    hook(0xb55580+0x280*4, '(unsigned int)highlight_conversion', 0xa732a4)
    rows = ([table_values['ui_photometry_availability'][i:i+24] for i in range(0,96,24)]
            if table_proof else [list(struct.unpack('<24I', fw.read(0xab86a4+96*i, 96))) for i in range(4)])
    if [r[0] for r in rows] != [0,1,2,END]:
        raise ValueError('Photometry availability layout changed')
    array('highlight_availability', rows[:-1]+[[v]+rows[0][1:] for v in range(3,count)]+[rows[-1]])
    hook(0xaa520c, '(unsigned int)highlight_availability', 0xab86a4)
    # Face-detection compatibility row: Multi is forced for Spot/Average.
    # HIGHLIGHT inherits Multi's column (wildcard), preserving face policy.
    keys = table_values['ui_photometry_compatibility_keys'] if table_proof else list(struct.unpack('<4I', fw.read(0xa6c428, 16)))
    rules = table_values['ui_photometry_compatibility_rules'] if table_proof else list(struct.unpack('<4I', fw.read(0xa6bbdc, 16)))
    if keys != [8,0,1,2] or rules != [0,END,0,0]:
        raise ValueError('Photometry compatibility layout changed')
    array('highlight_compatibility_keys', [keys+list(range(3,count))])
    array('highlight_compatibility_rules', [rules+[rules[1]]*(count-3)])
    hook(0x8a26e4, hex(0xe3a00000+count+1), 0xe3a00004)
    ptr(0x8a2700, 'r2', 'highlight_compatibility_keys', 0xe30c2428, 0xe34020a6)
    ptr(0x8a2708, 'r3', 'highlight_compatibility_rules', 0xe30b3bdc, 0xe34030a6)
    if raw_highlight:
        # This is the PHOTOMETRY case inside native UI availability, after
        # its face-detection gate. Hide only RAW HIGHLIGHT's row in JPEG-only quality;
        # input-policy availability stays intact so its preference survives.
        availability = target_stock.symbol('ui_setting_availability')
        x70 = StockInputs('x70-110')
        x70_photometry = next(code for code, name in x70.setting_names.items()
                              if name == 'UI_SETP_PHOTOMETRYMODE')
        source_guard, source_tail = availability_guard(
            Corpus('x70-110'), x70.symbol('ui_setting_availability'), x70_photometry)
        target_guard, target_tail = availability_guard(
            target_corpus, availability, photometry)
        if source_guard['address'] != 0x108a070 or source_tail != 0x108df44:
            raise ValueError('Photometry UI availability guard changed')
        guard_register = (target_guard['word'] >> 16) & 0xf
        after = target_guard['address'] - availability + 4
        tail = target_tail - availability
        assembly += ['.section .text.highlight_raw_highlight_availability,"ax"',
            '.global highlight_raw_highlight_availability', 'highlight_raw_highlight_availability:',
            f'cmp r{guard_register}, #4', 'bne 1f', 'push {r0-r3,ip,lr}',
            'ldr r3, =ui_input_settings', 'ldr r3, [r3, #0x6c]',
            'sub r3, r3, #1', 'cmp r3, #1', 'pop {r0-r3,ip,lr}',
            'bls 1f', 'mov r5, #3',
            f'b ui_setting_availability+{tail:#x}',
            '1:', f'cmp r{guard_register}, #{count}',
            f'b ui_setting_availability+{after:#x}', '.ltorg']
        site=instruction_site(0x108a070)
        if fw.u32(site.address)!=0xe3560003:
            raise ValueError('Photometry UI availability guard changed')
        assembly.append(f'fm_hook_insn {site.expression}, highlight_raw_highlight_availability, 0xe3560003')
        guards.append(dict(address=hex(site.address),site=site.expression,
                           expected='0xe3560003',value='highlight_raw_highlight_availability'))
    else:
        hook(0x108a070, hex(0xe3560000+count), 0xe3560003)
    for addr in (0x10888dc, 0x108a404):
        hook(addr, hex(0xe3a01000+count), 0xe3a01003)

    # The EXIF MeteringMode block moves with the selected body: its snapshot
    # field, EXIF register and resume points differ, and the E-X2S build split
    # the X70 function, so the block sits before the paired entry. Emit the
    # thunk from the target's own block instead of its X70 offset.
    x70_stock = StockInputs('x70-110')
    exif_symbol = 'capture_build_metadata_blocks'
    source_entry = x70_stock.symbol(exif_symbol)
    target_entry = target_stock.symbol(exif_symbol)
    source_exif = exif_block(Corpus('x70-110'), source_entry)
    target_exif = exif_block(target_corpus, target_entry)
    if source_exif['site'] - source_entry != 0xad0:
        raise ValueError('Photometry EXIF declaration changed')

    def exif_branch(address):
        delta = address - target_entry
        return (f'capture_build_metadata_blocks + {delta:#x}' if delta >= 0
                else f'capture_build_metadata_blocks - {-delta:#x}')

    assembly += ['.section .text.highlight_exif_thunk,"ax"',
                 '.global highlight_exif_thunk',
                 '.type highlight_exif_thunk,%function', 'highlight_exif_thunk:',
                 f'ldr r3, [r{target_exif["snapshot"]}, #{target_exif["field"]:#x}]',
                 'cmp r3, #3']
    if raw_highlight:
        assembly += ['beq 1f', 'cmp r3, #4', 'bne 2f', 'mov r2, #254', 'b 3f', '1:']
    else:
        assembly += ['bne 2f']
    assembly += ['mov r2, #255', '3:', f'mov r3, #{target_exif["exif_field"]:#x}',
                 f'strh r2, [r{target_exif["exif"]}, r3]',
                 f'b {exif_branch(target_exif["after_block"])}',
                 '2:', f'b {exif_branch(target_exif["after_ldr"])}',
                 '.size highlight_exif_thunk, .-highlight_exif_thunk',
                 f'fm_hook_insn capture_build_metadata_blocks + 0xad0, '
                 f'highlight_exif_thunk, {source_exif["word"]:#x}']

    resources = bytearray()
    name_text = highlight_name_text(original)
    description_text = [*map(ord, DESCRIPTION_TEXT), 0]
    for text, role in [(name_text,0x455), (name_text,0x459), (description_text,0xc3e)]:
        resources += struct.pack('<28H', *(text+[0]*(28-len(text))))
        resources += fw.read(0x130000+role*10, 10)
    # Supplementary resources already have one inline text line. Only their
    # generic advance/alignment defaults differ from role c3e; use its stock
    # metadata rather than adding count/text-pointer handlers.
    for entry,target,expected in [(0x1b3d150,'ov48b_resource_advance',0xe52db004),
                                  (0x1b3d274,'ov48b_resource_metric',0xe92d4818)]:
        if fw.u32(entry)!=expected:raise ValueError('Description metadata guard changed')
        symbol='highlight_description_'+target+'_thunk'
        assembly += [f'.section .text.{symbol},"ax"',f'.global {symbol}',f'.type {symbol},%function',symbol+':',
                     'push {ip}','mrs ip, cpsr','push {ip}',f'movw ip, #{description}',
                     'cmp r0, ip','movweq r0, #0xc3e',
                     *([f'movwne ip, #{description+3}','cmpne r0, ip','movweq r0, #0xc3e'] if raw_highlight else []),'pop {ip}','msr cpsr_f, ip','pop {ip}',f'.word {expected:#x}',
                     f'b {target}+4',f'.size {symbol}, .-{symbol}',
                     f'fm_hook_insn {target}, {symbol}, {expected:#x}']

    if raw_highlight:
        for text,role in [([extra[0][1],*map(ord,"RAW HIGHLIGHT"),0],0x455),([extra[0][1],*map(ord,"RAW HIGHLIGHT"),0],0x459),([*map(ord,"RAW HIGHLIGHT"),0],0xc3e)]:
            resources += struct.pack("<28H",*(text+[0]*(28-len(text))))
            resources += fw.read(0x130000+role*10,10)
    icons = icon_blobs(icon_module().highlight_icons())
    if raw_highlight:
        icons += icon_blobs(raw_highlight_icon_module().raw_highlight_icons(), 'raw_highlight_')
    for i,icon in enumerate(icons):
        icon['resource'] = icon_first+i
        icon.setdefault('size',len(icon['blob']))
        icon.setdefault('sha256',sha(icon['blob']))
        c.append(f'const unsigned char highlight_icon_{icon["style"]}[] __attribute__((aligned(8))) = '+numbers(icon['blob'])+';')
    icon_ids = {i['style']:i['resource'] for i in icons}
    contribute(out, NativeCatalogOwner.ADDED_PHOTOMETRY, resources, [
        dict(symbol='highlight_icon_'+icon['style'], width=icon['width'], height=icon['height'])
        for icon in icons], allocation_ids=dict(text_first=name_first, bitmap_first=icon_first))
    # photometry.c ends the list after the stock rows while the feature is hidden.
    array('highlight_children',[[v,0] for v in range(count)]+[[END,0]],const='')
    c += ['#include "x70_walkthrough_native.h"', 'NATIVE_LAYOUT;',
          'extern const unsigned int highlight_picker;']
    def target_u32(address):
        return int.from_bytes(target_corpus.read(address, 4), 'little')

    target_menus = {
        1: (target_stock.symbol('ui_photometry_picker_node'),
            target_stock.symbol('ui_photometry_records')),
        0x8f: (target_stock.symbol('ui_photometry_fn_picker_node'),
               target_stock.symbol('ui_photometry_records')),
        0x2d4: (target_stock.symbol('ui_photometry_q_picker_node'),
                target_stock.symbol('ui_photometry_q_records')),
    }
    live_value = table_proof['scalar']['address'] if table_proof else 0xca6d1c
    done=set()
    for root,node,children,records in MENUS:
        name = {1: 'highlight_picker', 0x8f: 'highlight_fn_picker', 0x2d4: 'highlight_q_picker'}[root]
        target_node, target_records = target_menus[root]
        parent, key = (0, 0) if root == 0x2d4 else (target_u32(target_node+0x14), 0)
        if parent:
            table = target_u32(parent+0x18)
            for index in range(256):
                key, child = struct.unpack('<2I', target_corpus.read(table+index*8, 8))
                if child == target_node: break
                if key == END: raise ValueError('No native photometry opening row')
            else: raise ValueError('Unterminated photometry parent')
        surface = 2 if root == 0x2d4 else 4 if root == 0x8f else 1
        c.append(f'NATIVE_SETTING({name}, highlight_picker, {target_node:#x}, {photometry:#x}, '
                 f'highlight_children, 0, '
                 f'{count}, 0, 0, 0, {live_value:#x}, {surface}, {parent:#x}, {key:#x});')
        if fw.read(children,32)!=struct.pack('<8I',0,0,1,0,2,0,END,0):
            raise ValueError('Photometry child table changed')
        symbol=f'highlight_records_{records:x}'
        if records not in done:
            rows=[list(struct.unpack('<8I',target_corpus.read(target_records+32*i,32))) for i in range(3)]
            new=rows[0].copy()
            if records==0xaa222c:new[0]=icon_ids['q']
            else:new[0],new[1],new[5],new[6]=name_first,short_name,icon_ids['picker'],description
            extra=[]
            if raw_highlight:
                other=new.copy()
                if records==0xaa222c:other[0]=icon_ids['raw_highlight_q']
                else:other[0],other[1],other[5],other[6]=name_first+3,short_name+3,icon_ids['raw_highlight_picker'],description+3
                extra=[other]
            array(symbol,rows+[new]+extra+[[0xffffffff]*8]);done.add(records)
        hook(node+0x18,'(unsigned int)highlight_children',children)
        hook(node+0x1c,'(unsigned int)'+symbol,records)
    # Each status layout keeps its stock visibility/display-custom gates.
    # Only calls whose immediate argument is PHOTOMETRY are redirected.
    # Fail fast on any changed call encoding or missing expected coverage.
    status_calls = []
    playback_calls = []
    selector_calls = {0x1a1461c: [], 0x1a170a0: []}
    for base, length, blob in fw.segments:
        if not 0x19a0000 <= base < 0x1c00000:
            continue
        for offset in range(4, length-3, 4):
            addr = base+offset
            word = struct.unpack_from('<I', blob, offset)[0]
            if word >> 24 != 0xeb:
                continue
            displacement = word & 0xffffff
            if displacement & 0x800000: displacement -= 0x1000000
            target = addr+8+4*displacement
            previous = struct.unpack_from('<I', blob, offset-4)[0]
            if target in selector_calls:
                selector_calls[target].append(addr)
            if target == 0x1a1461c and previous == 0xe3a00d0a:
                status_calls.append(addr)
            if target == 0x1a170a0:
                playback_calls.append(addr)
    if not status_calls or not playback_calls:
        raise ValueError('No native metering selector coverage')
    # Select each site by its caller and one-based position among that caller's
    # calls to the metering selector, so a port resolves the same call instead
    # of an offset that only holds in the X70 body.
    def hook_calls(sites, selector, thunk):
        name, ordinal, position = instruction_site(selector).symbol, {}, {}
        for address in sorted(selector_calls[selector]):
            body = function_entry(address)
            ordinal[body] = ordinal.get(body, 0) + 1
            position[body, address] = ordinal[body]
        for address in sorted(sites):
            caller = instruction_site(address).symbol
            assembly.append(f'fm_hook_call {caller}, {name}, '
                            f'{position[function_entry(address), address]}, {thunk}')
    hook_calls(status_calls, 0x1a1461c, 'highlight_status_value')
    hook_calls(playback_calls, 0x1a170a0, 'highlight_playback_meter_matches')
    status_calls = [hex(address) for address in status_calls]
    playback_calls = [hex(address) for address in playback_calls]
    header = ['#ifndef HIGHLIGHT_GEN_H','#define HIGHLIGHT_GEN_H',
              f'#define HIGHLIGHT_HAS_RAW_HIGHLIGHT {int(raw_highlight)}',
              f'#define HIGHLIGHT_PHOTOMETRY_SETTING {photometry:#x}']
    for style,ident in icon_ids.items():header.append(f'#define HIGHLIGHT_ICON_{style.upper()} {ident:#x}u')
    header.append('#endif')
    (out/'highlight_gen.h').write_text('\n'.join(header)+'\n')
    (out/'highlight_tables.c').write_text('\n'.join(c)+'\n')
    (out/'highlight_pointers.S').write_text('\n'.join(assembly)+'\n')
    (out/'highlight-provenance.json').write_text(json.dumps(dict(
        dependency_sha256={name:sha(file.read_bytes()) for name,file in {
            'native_ui.py':ROOT/'decomp/mods/lib/native_ui.py',
            'fdl.py':ROOT/'tools/fdl.py',
            'highlight_icons.py':Path(__file__).with_name('highlight_icons.py'),
            **({'raw_highlight_icons.py':Path(__file__).with_name('raw_highlight_icons.py')} if raw_highlight else {})}.items() if file.exists()},
        firmware_id=registry['id'],catalog_firmware_id=firmware_id,
        dat_sha256=registry['source']['sha256'],elf_sha256=sha(fw.bytes),
        catalog_allocation=dict(text_first=name_first,bitmap_first=icon_first,
                                text_capacity=text_capacity,bitmap_capacity=bitmap_capacity),
        status_calls=status_calls,playback_calls=playback_calls,playback_field=playback,
        jpeg_source_identity=jpeg_source,
        runtime_photometry=dict(photometry_identity),
        table_photometry=dict(table_identity, contract=table_proof),
        icons=[{k:v for k,v in i.items() if k!='blob'} for i in icons],
        description_text=DESCRIPTION_TEXT,description_metadata_role='0xc3e',inline_name_codes=name_text,
        inline_fdl={key: inline[key] for key in ('code','units','advance','program_sha256','guards')},
        stock_multi_short_name_codes=stock_multi_text(original),menus=MENUS,word_guards=guards,
        custom_storage='Stock photometry is global byte 0x108 for every custom index'),indent=2)+'\n')
    return inputs


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out',type=Path,required=True)
    parser.add_argument('--selection',type=Path,required=True)
    parser.add_argument('--target',type=Path,required=True)
    parser.add_argument('--inputs',type=Path,required=True)
    args=parser.parse_args()
    target=json.loads(args.target.read_text())
    firmware_id=target.get('firmware')
    entry=load(firmware_id)
    if entry['source']['sha256']!=target.get('firmware_sha256'):
        raise ValueError('Asset target identity differs from registered firmware')
    selected=json.loads(args.selection.read_text())
    try:
        inputs=generate(args.out,firmware_id=firmware_id,raw_highlight='raw-exposure' in selected)
    except StockInputError as error:
        sys.stderr.write(json.dumps(dict(kind='target-input',message=str(error))))
        raise SystemExit(78)
    args.inputs.write_text(json.dumps(inputs,sort_keys=True,indent=2)+'\n')
