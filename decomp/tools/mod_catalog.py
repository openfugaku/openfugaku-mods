"""Build shared resource catalogs from named, getter-verified target data.

The source hook plan describes checked instructions in the reference firmware.
Target addresses require the normal symbol/hook proofs; catalog bytes come only
from that target's hash-checked initialized RAM plan, never the reference image.
"""
import json
from pathlib import Path
import struct

from decomp.tools import stock_code
from tools import firmware_registry as registry
from tools.sd_boot import image
from decomp.mods.lib.native_ui import CATALOG_ALLOCATIONS, NativeCatalogOwner, allocation, numbers, plan_allocations
from tools import stock_facts

PLAN = Path(__file__).resolve().parents[1]/'mods/lib/resources/catalog/hooks.json'


class CatalogInputError(ValueError):
    """A target lacks the checked data/ABI needed by catalog consumers."""


def reference():
    from decomp.tools import build
    plan = json.loads(PLAN.read_text())
    symbols = build.read_symbols('app')
    read = stock_code.reader(registry.regions(registry.load(plan['reference_firmware'])))
    return plan, symbols, read


def target_inputs(target):
    from decomp.tools import build
    from decomp.tools import mod_port
    entry = registry.load(target['firmware'])
    try:
        _, document, _ = image.load_facts(entry['id'], stock_facts.firmware_file(entry, 'facts.json'))
        _, ram_document, inverted = image.load_facts(entry['id'])
        if target['firmware_sha256'] != entry['source']['sha256']:
            raise ValueError('Catalog target firmware hash mismatch')
        facts = document['facts']
        for name,locator in (('menu_supplementary_resources','supplementary_resources.locate'),
                             ('menu_resources','menu_layout.resources')):
            if facts[name]['locator'] != locator:
                raise ValueError('Catalog table lacks its semantic getter locator: '+name)
        text = facts['menu_supplementary_resources']['value']
        bitmap = facts['menu_resources']['value']
        if not isinstance(text,dict) or not isinstance(bitmap,dict):
            raise ValueError('Getter-verified catalog tables are unresolved')
        ram_fact = ram_document['facts']['ram_plans']
        regions = ram_fact['value']['full']['regions']
        symbols = (mod_port.stock_symbols(target) if target.get('symbol_map') else
                   build.read_symbols(target['unit']))
        for name in ('ov48b_supplementary_resources', 'ov48b_final_bitmap_resource'):
            if name not in symbols:
                raise ValueError('Required stock data symbol unavailable: '+name)
        cache = {}
        def read(address, size):
            candidates = []
            for region in regions:
                base = region['address']
                spec = region['source']
                length = spec.get('initialized_prefix', {}).get('size', spec['decoded_size'])
                if base <= address and address+size <= base+length:
                    key = (base, region['name'])
                    if key not in cache:cache[key] = image.source_bytes(inverted, spec)
                    candidates.append(cache[key][address-base:address-base+size])
            if len(candidates) != 1 or len(candidates[0]) != size:
                raise ValueError(f'Catalog extent {address:#x}+{size:#x} needs one initialized RAM source')
            return candidates[0]
        inputs = dict(firmware=entry['id'], firmware_sha256=entry['source']['sha256'],
                      facts={n: image.sha(json.dumps(facts[n], sort_keys=True).encode()) for n in
                             ('menu_supplementary_resources','menu_resources')})
        inputs['facts']['ram_plans'] = image.sha(json.dumps(ram_fact,sort_keys=True).encode())
        return text, bitmap, symbols, read, inputs
    except (KeyError, ValueError, OSError) as error:
        raise CatalogInputError(f'{entry["id"]}: catalog inputs unavailable: {error}') from error


def stock_prefixes(plan, text, bitmap, symbols, read):
    """Check the supported ABI and copy every initialized target prefix record."""
    try:
        if (text['stride'], text['glyph_words'], text['metadata_bytes']) != (66, 28, 10):
            raise ValueError('Unsupported supplementary resource record ABI')
        if text['table'] != symbols[plan['text_symbol']]:
            raise ValueError('Supplementary table differs from its named data result')
        if bitmap['final_table'] != symbols[plan['bitmap_symbol']]:
            raise ValueError('Final bitmap table differs from its named data result')
        plan_allocations(text['last_id'], bitmap['last_index'])
        if not 0 <= text['first_id'] <= text['last_id'] < 0x10000:
            raise ValueError('Invalid supplementary ID interval')
        if not 0 <= bitmap['final_first_index'] <= bitmap['last_index'] < 0x1000000:
            raise ValueError('Invalid final bitmap interval')
        layout = bitmap['layout']
        if bitmap['stride'] != 12 or any(layout[n+'_offset'] != v for n,v in
                dict(width=0,height=2,kind=4,data=8).items()):
            raise ValueError('Unsupported final bitmap record ABI')
        if any(layout.get(n+'_bytes') != v for n,v in dict(width=2,height=2,kind=4,data=4).items()):
            raise ValueError('Unsupported final bitmap field widths')
        raw_text = read(text['table'], (text['last_id']-text['first_id']+1)*66)
        raw_bitmap = read(bitmap['final_table'], (bitmap['last_index']-bitmap['final_first_index']+1)*12)
        return raw_text, raw_bitmap
    except (KeyError, ValueError) as error:
        raise CatalogInputError(str(error)) from error



BITMAP_GETTER_SYMBOLS = frozenset((
    'ov48b_bitmap_width', 'ov48b_bitmap_height', 'ov48b_bitmap_kind', 'ov48b_bitmap_data',
))


def decode_cmp_r3_imm(word):
    """Decode ARM `cmp r3, #imm` (0xe3530XXX); return imm or None."""
    if (word & 0xfffff000) != 0xe3530000:
        return None
    rot = ((word >> 8) & 0xf) * 2
    imm8 = word & 0xff
    return ((imm8 >> rot) | (imm8 << (32 - rot))) & 0xffffffff if rot else imm8


def is_single_cmp_bitmap_target(target):
    """True when target's bitmap_bound sites use 1-instruction `cmp r3, #(last_index+1)`."""
    try:
        _, bitmap_info, symbols, read, _ = target_inputs(target)
        plan, _, _ = reference()
    except (CatalogInputError, ValueError, KeyError):
        return False
    expected = bitmap_info['last_index'] + 1
    checked = 0
    for site in plan['hooks']:
        if site['kind'] != 'bitmap_bound':
            continue
        sym = site['symbol']
        if sym not in symbols:
            return False
        word = int.from_bytes(read(symbols[sym] + site['offset'], 4), 'little')
        if decode_cmp_r3_imm(word) != expected:
            return False
        checked += 1
    return checked > 0

def hook_assembly(plan, symbols, read, text_count, bitmap_count, *, text_last_id=None, bitmap_last_index=None, single_cmp_bitmap=False):
    """Symbol-relative sites retain exact reference guards before port checking."""
    lines = ['#include "x70mod.h"', '.syntax unified', '.arm']
    def emit(site, delta, replacement, old):
        name = f'native_catalog_{len(lines)}'
        lines.extend([f'.extern {site["symbol"]}', '.pushsection .x70mod.strings,"a"', name+':',
                      f'.asciz "catalog {site["symbol"]}+{site["offset"]+delta:#x}"', '.popsection',
                      '.pushsection .x70mod.hooks,"a"', '.balign 4',
                      f'.word 3, {site["symbol"]}+{site["offset"]+delta}', replacement,
                      f'.word {old:#x}, {name}', '.popsection'])
    for site in plan['hooks']:
        address = symbols[site['symbol']]+site['offset']
        old = int.from_bytes(read(address,4),'little')
        text = site['kind'].startswith('text_')
        if site['kind'].endswith('_bound'):
            last = plan['text_last_id' if text else 'bitmap_last_index']+site.get('adjust',0)
            if old & 0xfff00fff != 0xe3000000 | last:
                raise ValueError(f'Catalog reference bound changed at {address:#x}')
            target_last = text_last_id if text else bitmap_last_index
            if target_last is None:
                target_last = plan['text_last_id' if text else 'bitmap_last_index']
            new = target_last+site.get('adjust',0)+(text_count if text else bitmap_count)
            if new > 0xffff:raise ValueError('Catalog bound exceeds MOVW capacity')
            if not text and single_cmp_bitmap:
                new_count = new + 1
                if new_count > 0xffff:raise ValueError('Catalog bound count exceeds MOVW capacity')
                thunk = f'x70_native_bitmap_cmp_{site["symbol"]}_{site["offset"]}'
                sname = f'native_catalog_{len(lines)}'
                lines.append(f'.extern {site["symbol"]}')
                if site['symbol'] in BITMAP_GETTER_SYMBOLS:
                    lines.extend([
                        f'.pushsection .text.{thunk},"ax"', '.arm', '.balign 4',
                        f'.global {thunk}', f'.type {thunk},%function', f'{thunk}:',
                        f'movw ip, #{new_count}', 'cmp r3, ip',
                        f'b {site["symbol"]}+{site["offset"]+4}',
                        f'.size {thunk},.-{thunk}', '.popsection',
                    ])
                else:
                    lines.extend([
                        '.extern x70_bitmap_resource',
                        f'.pushsection .text.{thunk},"ax"', '.arm', '.balign 4',
                        f'.global {thunk}', f'.type {thunk},%function', f'{thunk}:',
                        'push {r0-r3, ip, lr}', 'sub r0, r3, #(1<<24)',
                        'bl x70_bitmap_resource', 'cmp r0, #0', 'pop {r0-r3, ip, lr}',
                        'bne 1f', f'movw ip, #{new_count}', 'cmp r3, ip',
                        f'b {site["symbol"]}+{site["offset"]+4}',
                        '1: cmn r3, #0', f'b {site["symbol"]}+{site["offset"]+4}',
                        f'.size {thunk},.-{thunk}', '.popsection',
                    ])
                lines.extend([
                    '.pushsection .x70mod.strings,"a"', sname+':',
                    f'.asciz "catalog {site["symbol"]}+{site["offset"]:#x}"', '.popsection',
                    '.pushsection .x70mod.hooks,"a"', '.balign 4',
                    f'.word 5, {site["symbol"]}+{site["offset"]}, {thunk}, {old:#x}, {sname}',
                    '.popsection',
                ])
            else:
                value = (old & 0xfff0f000) | ((new & 0xf000)<<4) | (new & 0xfff)
                emit(site,0,f'.word {value:#x}',old)
        else:
            pair = stock_code.mov_pointer(read,address)
            data = plan['text_symbol' if text else 'bitmap_symbol']
            # Check full pointer, destination and condition against the ABI's source plan.
            if not pair or pair[3] != symbols[data] or pair[:2] != (('mov-pair-14','3') if text else ('mov-pair-8','2')):
                raise ValueError(f'Catalog reference pointer changed at {address:#x}')
            replacement = 'x70_native_supplementary_resources' if text else 'x70_native_bitmap_resources'
            condition = '' if text else 'hi'
            lines.append(f'.extern {replacement}')
            for delta, mnemonic, half in ((0,'movw','lower16'),(4,'movt','upper16')):
                emit(site,delta,f'{mnemonic}{condition} r{pair[1]}, #:{half}:{replacement}',
                     int.from_bytes(read(address+delta,4),'little'))
    return '\n'.join(lines)+'\n'


def bound_policy(target, rows):
    """Catalog-only numeric guards, anchored to semantic table facts and sites.

    This policy is supplied explicitly for the catalog library's hooks. It is
    never a generic MOV-immediate normalization or data-symbol derivation.
    """
    plan, _, _ = reference()
    sites = {(h['symbol'],h['offset']):h for h in plan['hooks'] if h['kind'].endswith('_bound')}
    context = None
    def verify(hook, row, lr, rr, a, b):
        nonlocal context
        site = sites.get(tuple(hook['site']))
        if not site or hook['kind'] not in (3, 5) or hook['expected_symbol']:return None
        if context is None:
            text, bitmap, symbols, read, _ = target_inputs(target)
            stock_prefixes(plan,text,bitmap,symbols,read)
            for name in (plan['text_symbol'],plan['bitmap_symbol']):
                mapped = rows.get(name)
                if not mapped or mapped['kind']!='data' or int(mapped['other_address'],0)!=symbols[name]:
                    raise ValueError('Catalog bound requires its eligible named table result')
            context = text,bitmap
        text, bitmap = context
        is_text = site['kind']=='text_bound'
        source_last = plan['text_last_id' if is_text else 'bitmap_last_index']+site.get('adjust',0)
        target_last = (text['last_id'] if is_text else bitmap['last_index'])+site.get('adjust',0)
        source_word = int.from_bytes(lr(a,4),'little')
        target_word = int.from_bytes(rr(b,4),'little')
        def immediate(word):return (word&0xfff)|((word>>4)&0xf000)
        if hook['kind'] == 5:
            if (is_text or source_word & 0xfff00fff != 0xe3000000 | source_last
                    or decode_cmp_r3_imm(target_word) != target_last + 1):
                raise ValueError('Catalog bound instruction differs from its getter-verified limit')
        else:
            matched_site = None
            if (source_word & 0xfff00fff != 0xe3000000 | source_last or
                    (source_word^target_word)&0xfff0f000 or immediate(target_word)!=target_last):
                # When an earlier bitmap_bound in the same function was compiled as 1-insn cmp,
                # a following text_bound shifts by -4 bytes.
                has_earlier_bm = is_text and any(
                    h['kind'] == 'bitmap_bound' and h['symbol'] == site['symbol'] and h['offset'] < site['offset']
                    for h in plan['hooks']
                )
                if has_earlier_bm:
                    shifted = b - 4
                    w_m4 = int.from_bytes(rr(shifted, 4), 'little')
                    if (source_word & 0xfff00fff == 0xe3000000 | source_last
                            and not ((source_word ^ w_m4) & 0xfff0f000)
                            and immediate(w_m4) == target_last):
                        target_word = w_m4
                        matched_site = shifted
                if matched_site is None:
                    raise ValueError('Catalog bound instruction differs from its getter-verified limit')
            res = dict(expected_word=target_word,semantic_site=dict(catalog_bound=dict(
                fact='menu_supplementary_resources' if is_text else 'menu_resources',
                source_limit=source_last,target_limit=target_last,
                data_symbol=plan['text_symbol' if is_text else 'bitmap_symbol'])))
            if matched_site is not None:
                res['target_site'] = matched_site
            return res
        return dict(expected_word=target_word,semantic_site=dict(catalog_bound=dict(
            fact='menu_supplementary_resources' if is_text else 'menu_resources',
            source_limit=source_last,target_limit=target_last,
            data_symbol=plan['text_symbol' if is_text else 'bitmap_symbol'])))
    return verify


SUPPLEMENTARY_RUN_GAP = 4  # zero words a run carries rather than start another


def supplementary_runs(words):
    """{start, count, words...} for each nonzero run, then a 0 count."""
    if len(words) > 0xffff:raise ValueError('Supplementary text table exceeds its run offsets')
    runs, start, end = [], None, None
    for index, word in enumerate(words):
        if not word:continue
        if start is not None and index-end > SUPPLEMENTARY_RUN_GAP:
            runs.append((start, end)); start = None
        if start is None:start = index
        end = index+1
    if start is not None:runs.append((start, end))
    out = []
    for start, end in runs:
        out += [start, end-start, *words[start:end]]
    return out + [0, 0]


def generate(mods, work, target):
    contributions = []
    for mod in mods:
        path = work/'src'/mod['name']/'gen/native-catalog.json'
        if path.is_file() and mod.get('assets'):
            contributions.append((mod['name'], path))
    generate_files(contributions, {mod['name'] for mod in mods}, work/'generated', target)


def generate_files(contributions, selected, generated, target):
    """Produce catalog includes and provenance from explicit contribution files."""
    plan, source_symbols, source_read = reference()
    text_info, bitmap_info, symbols, read, provenance = target_inputs(target)
    raw_text, raw_bitmap = stock_prefixes(plan,text_info,bitmap_info,symbols,read)
    allocations = plan_allocations(text_info['last_id'], bitmap_info['last_index'])
    text_count = sum(v[0] for v in CATALOG_ALLOCATIONS.values())
    bitmap_count = sum(v[1] for v in CATALOG_ALLOCATIONS.values())
    text_last = max(plan['text_last_id'], text_info['last_id'])
    bitmap_last = max(plan['bitmap_last_index'], bitmap_info['last_index'])
    text = bytearray(raw_text)+bytearray((text_last-text_info['last_id']+text_count)*66)
    images = ['{%d,%d,%d,(const void *)%#x}' % record
              for record in struct.iter_unpack('<HHII',raw_bitmap)] + ['{0,0,0,0}']*(
                  bitmap_last-bitmap_info['last_index']+bitmap_count)
    c = ['#include "x70mod.h"']
    seen = set()
    for name, path in contributions:
        data = json.loads(path.read_text());owner = NativeCatalogOwner(data['owner'])
        if owner.value != name or owner in seen:raise ValueError('Duplicate or foreign native catalog contributor')
        seen.add(owner)
        first,bitmap,texts,bitmaps = allocations[owner]
        declared = data.get('allocation')
        if declared is None and (first, bitmap) == allocation(owner)[:2]:
            declared = dict(text_first=first, bitmap_first=bitmap)
        if declared != dict(text_first=first, bitmap_first=bitmap):
            raise ValueError(f'Native catalog allocation differs for {owner}')
        raw = bytes.fromhex(data['text'])
        if len(raw)%66 or len(raw)>texts*66 or len(data['bitmaps'])>bitmaps:
            raise ValueError(f'Native catalog capacity mismatch for {owner}')
        offset = (first-text_info['first_id'])*66
        text[offset:offset+len(raw)] = raw
        for index,icon in enumerate(data['bitmaps']):
            symbol=icon['symbol']
            if not symbol.isidentifier():raise ValueError('Invalid native bitmap symbol')
            if not all(type(icon[n]) is int and 0<icon[n]<=0xffff for n in ('width','height')):
                raise ValueError('Invalid native bitmap dimensions')
            c.append(f'extern const unsigned char {symbol}[];')
            images[(bitmap & 0xffffff)-bitmap_info['final_first_index']+index] = (
                '{%d,%d,1,%s}' % (icon['width'],icon['height'],symbol))
    required = {owner for owner in CATALOG_ALLOCATIONS if owner.value in selected}
    if seen != required:raise ValueError(f'Missing native catalog contributions: {sorted(required-seen)}')
    # Most of the text table is zero padding: it is zeroed storage the builder
    # can move out of the region, and catalog.c copies in the nonzero runs.
    words = struct.unpack('<%dH' % (len(text)//2),text)
    c.append(f'X70_SHARED unsigned short x70_native_supplementary_resources[{len(words)}];')
    c.append('static const unsigned short x70_native_supplementary_runs[] = '+
             numbers(supplementary_runs(words))+';')
    c.extend(['struct native_bitmap { unsigned short width,height; unsigned int type; const void *data; };',
              'const struct native_bitmap x70_native_bitmap_resources[] = {'+','.join(images)+'};'])
    (generated/'x70_native_catalog.c.inc').write_text('\n'.join(c)+'\n')
    single_cmp = is_single_cmp_bitmap_target(target)
    (generated/'x70_native_catalog.S.inc').write_text(hook_assembly(
        plan,source_symbols,source_read,text_count,bitmap_count,
        text_last_id=text_last,bitmap_last_index=bitmap_last,
        single_cmp_bitmap=single_cmp))
    (generated/'x70_native_catalog_config.h').write_text(
        f'#define X70_NATIVE_TEXT_FIRST {text_info["first_id"]:#x}u\n#define X70_NATIVE_TEXT_WORDS 33u\n')
    provenance.update(hook_plan_sha256=image.sha(PLAN.read_bytes()),
        supplementary=dict(address=hex(text_info['table']),first_id=text_info['first_id'],
                           records=len(raw_text)//66,sha256=image.sha(raw_text)),
        final_bitmaps=dict(address=hex(bitmap_info['final_table']),first_index=bitmap_info['final_first_index'],
                           records=len(raw_bitmap)//12,sha256=image.sha(raw_bitmap)))
    (generated/'native-catalog-inputs.json').write_text(json.dumps(provenance,indent=2)+'\n')
