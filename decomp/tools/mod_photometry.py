"""Stock photometry sites selected by the target's own setting code.

lib/exposure/exr2/added-photometry hooks three instructions in ``ui_setting_availability`` and
three calls in ``ov48b_draw_landscape_status_panel``.  The E-X2S bodies have
the same blocks, but the setting enum value differs and the MOVW form shifts
the instructions by a word.  Selecting by the setting code keeps the X70
declaration as the reference and proves the target site from its own bytes.

The twelve ``ov48_draw_state_sprites_*`` status panels make the same three
PHOTOMETRY calls.  On X-T10 their bodies hold a different number of calls to
the selector and the setting code is 0x27d, so the ordinal and the
argument-setup witness both fail there; they use the same setting-code
selection once the panel itself is a reviewed pair.
"""
import json

from decomp.tools import mod
from decomp.tools import stock_code
from decomp.tools import mod_symbols as maps
from tools import stock_facts

AVAILABILITY = 'ui_setting_availability'
CALLER = 'ov48b_draw_landscape_status_panel'
SPRITE_CALLER_PREFIX = 'ov48_draw_state_sprites_'
CALLEE = 'overlay_setting_value_with_overrides'
STATUS_HOOK = 'highlight_status_value'
PHOTOMETRY = 'UI_SETP_PHOTOMETRYMODE'

# The three declared X70 word hooks, by their offset in the function.
AVAILABILITY_OFFSETS = (0x2c40, 0x14ac, 0x2fd4)
EXIF_SYMBOL = 'capture_build_metadata_blocks'
EXIF_OFFSET = 0xad0


def exif_site(read, entry, span=0x8000):
    """The unique stock block that maps photometry to EXIF MeteringMode.

    Stock writes photometry 0 to MeteringMode 5 and 1 to 3, then repeats the
    block for the second half.  The block's own instructions locate the load
    of the snapshot field, the EXIF block register and both resume points.
    """
    found = []
    for address in range(entry - span, entry + 2 * span, 4):
        try:
            words = [int.from_bytes(read(address + 4 * index, 4), 'little')
                     for index in range(7)]
        except (ValueError, stock_code.SymbolError):
            continue
        first = words[0]
        if first >> 28 != 0xe or first & 0x0ff0ffff != 0x0350001f:
            continue
        if words[1] != 0x13a02005 or words[2] & 0xffff0fff != 0x13a00f5d:
            continue
        if words[3] & 0xfff0ffff != 0x118020b3:
            continue
        branch = mod.decode_branch(words[4], address + 16)
        if not branch or branch['link'] or branch['cond'] != 1:
            continue
        load = words[5]
        if load >> 28 != 0xe or load & 0xfff0f000 != 0xe5903000:
            continue
        if words[6] != 0xe3530000:
            continue
        found.append(dict(site=address + 20, snapshot=(load >> 16) & 0xf,
                          field=load & 0xfff, exif=(words[3] >> 16) & 0xf,
                          after_ldr=address + 24, after_block=branch['target'],
                          word=load))
    if len(found) != 1:
        raise stock_code.SymbolError(f'photometry EXIF block has {len(found)} candidates')
    return found[0]


def _setting(firmware):
    entry = maps.registry.load(firmware)
    facts = json.loads((stock_facts.firmware_file(entry, 'facts.json')).read_text())['facts']
    codes = facts.get('menu_setting_names', {}).get('value')
    if not isinstance(codes, dict) or not isinstance(codes.get(PHOTOMETRY), int):
        raise stock_code.SymbolError(f'{firmware}: photometry setting code is not located')
    return codes[PHOTOMETRY]


def _moved(word, register):
    """A MOV or MOVW to ``register`` and its immediate value, or None."""
    if word >> 28 != 0xe or ((word >> 12) & 0xf) != register:
        return None
    if word & 0x0ff00000 == 0x03000000:
        return ((word >> 16) & 0xf) << 12 | (word & 0xfff)
    if word & 0x0ff00000 == 0x03a00000:
        imm8 = word & 0xff
        rotate = ((word >> 8) & 0xf) * 2
        return ((imm8 >> rotate) | (imm8 << (32 - rotate))) & 0xffffffff if rotate else imm8
    return None


def _calls(read, ranges, destination):
    found = []
    for lo, hi in ranges:
        if lo % 4 or hi % 4:
            raise stock_code.SymbolError('photometry call selection requires aligned body ranges')
        for address in range(lo, hi, 4):
            word = int.from_bytes(read(address, 4), 'little')
            branch = mod.decode_branch(word, address)
            if branch and branch['link'] and branch['target'] == destination:
                found.append((address, word))
    return sorted(set(found))


def _status_calls(read, ranges, destination, code):
    """Calls whose final argument setup puts the photometry code in r0."""
    return [(address, word) for address, word in _calls(read, ranges, destination)
            if _moved(int.from_bytes(read(address - 4, 4), 'little'), 0) == code]


def _availability_sites(read, ranges, entry, code):
    """The three stock sites in address order: cmp guard, then two mov r1,#3."""
    guard, stores = [], []
    for lo, hi in ranges:
        if lo % 4 or hi % 4:
            raise stock_code.SymbolError('photometry availability selection requires aligned ranges')
        for address in range(lo, hi - 12, 4):
            word = int.from_bytes(read(address, 4), 'little')
            if word & 0x0ff0ffff == 0x03500003:
                branch = mod.decode_branch(int.from_bytes(read(address + 4, 4), 'little'), address + 4)
                if branch and not branch['link'] and branch['cond'] == 1:
                    moved = int.from_bytes(read(address + 8, 4), 'little')
                    call = mod.decode_branch(int.from_bytes(read(address + 12, 4), 'little'), address + 12)
                    if _moved(moved, 0) == code and call and call['link']:
                        guard.append(address)
            if word & 0xffffff00 == 0xe3a01000:
                previous = int.from_bytes(read(address - 4, 4), 'little')
                call = mod.decode_branch(int.from_bytes(read(address + 4, 4), 'little'), address + 4)
                if _moved(previous, 0) == code and call and call['link'] and call['target'] == entry:
                    stores.append(address)
    return guard, stores


def _availability(target, row, lr, rr):
    """The three stock availability sites on both bodies, by setting code."""
    source_code = _setting('x70-110')
    target_code = _setting(target['firmware'])
    source_base = int(row['x70_address'], 0)
    target_base = int(row['other_address'], 0)
    guard, stores = _availability_sites(
        lr, json.loads(row['x70_ranges']), source_base, source_code)
    t_guard, t_stores = _availability_sites(
        rr, json.loads(row['other_ranges']), target_base, target_code)
    if len(guard) != 1 or len(stores) != 2:
        raise stock_code.SymbolError('X70 photometry availability sites are not the checked three')
    if len(t_guard) != 1 or len(t_stores) != 2:
        raise stock_code.SymbolError('target photometry availability sites are not three')
    return dict(source=[guard[0], *stores], target=[t_guard[0], *t_stores],
                target_guard=t_guard[0], source_code=source_code, target_code=target_code)


def _status_caller(name):
    return isinstance(name, str) and (name == CALLER or name.startswith(SPRITE_CALLER_PREFIX))


def matches(hook):
    return (hook.get('kind') == 8 and hook.get('name') == STATUS_HOOK
            and hook.get('mod') == 'lib-exposure/exr2/added-photometry'
            and _status_caller(hook.get('site', (None,))[0])
            and tuple(hook.get('expected_symbol', ())) == (CALLEE, 0))


def select(hook, rows, lr, rr, source, target, *, target_firmware):
    """Map a declared status call to the target call with the same setting code."""
    if not matches(hook):
        raise stock_code.SymbolError('photometry status selection requires its exact hook identity')
    if target_firmware is None:
        raise stock_code.SymbolError('photometry status selection requires the selected firmware')
    caller = hook['site'][0]
    cr = rows[caller]
    source_code = _setting('x70-110')
    target_code = _setting(target_firmware)
    destination = int(rows[CALLEE]['x70_address'], 0)
    target_destination = int(rows[CALLEE]['other_address'], 0)
    x70 = _status_calls(lr, json.loads(cr['x70_ranges']), destination, source_code)
    other = _status_calls(rr, json.loads(cr['other_ranges']), target_destination, target_code)
    if len(x70) != 3 or len(other) != 3:
        raise stock_code.SymbolError('photometry status calls differ from the checked three')
    ordinal = hook['site'][1]
    if not 1 <= ordinal <= len(source):
        raise stock_code.SymbolError('photometry status ordinal is outside the X70 call list')
    declared = source[ordinal - 1][0]
    try:
        index = [address for address, _ in x70].index(declared)
    except ValueError as error:
        raise stock_code.SymbolError('photometry status declaration is not a photometry call') from error
    address, word = other[index]
    selector = dict(caller=caller, callee=CALLEE, ordinal=ordinal,
                    expected_count=len(source), target_count=len(target),
                    x70_address=hex(declared), address=hex(address),
                    x70_unit=cr.get('x70_unit', 'main'),
                    other_unit=cr.get('other_unit', 'main'),
                    contract='photometry-setting-argument',
                    setting=target_code, setting_name=PHOTOMETRY)
    return dict(name=hook['name'], symbol=caller,
                offset=address - int(cr['other_address'], 0),
                x70_address=declared, address=address,
                other_unit=cr.get('other_unit', 'main'), x70_word=source[ordinal - 1][1],
                stock_word=word, expected_word=word, normalized=None, kind=1,
                semantic_site=dict(photometry_status=selector))


def site_policy(target, rows):
    """Target sites for the three declared availability word hooks."""
    avail_context = None
    exif_context = None

    def verify(hook, row, lr, rr, a):
        nonlocal avail_context, exif_context
        if (hook['kind'] == 5 and hook['site'][0] == EXIF_SYMBOL
                and hook['site'][1] == EXIF_OFFSET and not hook.get('expected_symbol')):
            if exif_context is None:
                source = exif_site(lr, int(row['x70_address'], 0))
                other = exif_site(rr, int(row['other_address'], 0))
                if source['site'] != a:
                    raise stock_code.SymbolError('photometry EXIF declaration differs from its block')
                if source['word'] != hook['expected']:
                    raise stock_code.SymbolError('photometry EXIF stock load changed')
                exif_context = dict(source=source, other=other)
            other = exif_context['other']
            bw = int.from_bytes(rr(other['site'], 4), 'little')
            return dict(name=hook['name'], symbol=EXIF_SYMBOL, kind=5,
                        offset=other['site'] - int(row['other_address'], 0),
                        x70_address=a, address=other['site'],
                        other_unit=row.get('other_unit', 'main'),
                        x70_word=int.from_bytes(lr(a, 4), 'little'),
                        stock_word=bw, expected_word=bw, normalized=None,
                        semantic_site=dict(photometry_exif=dict(
                            reference_site=hex(a), site=hex(other['site']),
                            snapshot=hex(other['snapshot']), field=hex(other['field']),
                            exif=hex(other['exif']),
                            reference_after_ldr=hex(exif_context['source']['after_ldr']),
                            after_ldr=hex(other['after_ldr']),
                            reference_after_block=hex(exif_context['source']['after_block']),
                            after_block=hex(other['after_block']))))
        if (hook['kind'] == 5 and hook['site'][0] == AVAILABILITY
                and hook['site'][1] == 0x2c40 and not hook.get('expected_symbol')):
            if avail_context is None:
                avail_context = _availability(target, row, lr, rr)
            guard = avail_context['source'][0]
            if guard != a:
                raise stock_code.SymbolError('photometry availability guard declaration changed')
            target_guard = avail_context['target_guard']
            bw = int.from_bytes(rr(target_guard, 4), 'little')
            if bw & 0x0ff0ffff != 0x03500003 or bw >> 28 != 0xe:
                raise stock_code.SymbolError('target photometry availability guard is not cmp #3')
            return dict(name=hook['name'], symbol=AVAILABILITY, kind=5,
                        offset=target_guard - int(row['other_address'], 0),
                        x70_address=a, address=target_guard,
                        other_unit=row.get('other_unit', 'main'),
                        x70_word=int.from_bytes(lr(a, 4), 'little'),
                        stock_word=bw, expected_word=bw, normalized=None,
                        semantic_site=dict(photometry_availability_insn=dict(
                            reference_site=hex(a), site=hex(target_guard),
                            reference_setting=avail_context['source_code'],
                            setting=avail_context['target_code'], setting_name=PHOTOMETRY)))
        if (hook['kind'] != 3 or hook['site'][0] != AVAILABILITY
                or hook.get('expected_symbol')):
            return None
        source_base = int(row['x70_address'], 0)
        target_base = int(row['other_address'], 0)
        offset = a - source_base
        if offset not in AVAILABILITY_OFFSETS:
            return None
        if avail_context is None:
            avail_context = _availability(target, row, lr, rr)
        index = AVAILABILITY_OFFSETS.index(offset)
        source_word = avail_context['source'][index]
        target_word = avail_context['target'][index]
        if source_word != a:
            raise stock_code.SymbolError('photometry availability declaration differs from its code')
        aw = int.from_bytes(lr(a, 4), 'little')
        bw = int.from_bytes(rr(target_word, 4), 'little')
        delta = hook['value'] ^ hook['expected']
        if delta & ~0xff:
            raise stock_code.SymbolError('photometry availability replacement changes more than its count')
        if aw != hook['expected']:
            raise stock_code.SymbolError('photometry availability stock word changed')
        if index == 0:
            if bw & 0x0ff0ffff != 0x03500003:
                raise stock_code.SymbolError('target photometry availability guard is not cmp #3')
        elif bw & 0xffffff00 != 0xe3a01000:
            raise stock_code.SymbolError('target photometry availability store is not mov r1, #3')
        return dict(name=hook['name'], symbol=AVAILABILITY, kind=3,
                    offset=target_word - target_base, x70_address=a, address=target_word,
                    other_unit=row.get('other_unit', 'main'), x70_word=aw,
                    stock_word=bw, expected_word=bw, normalized=None,
                    replacement_word=bw ^ delta, replacement_delta=delta,
                    semantic_site=dict(photometry_availability=dict(
                        reference_site=hex(a), site=hex(target_word),
                        reference_setting=avail_context['source_code'],
                        setting=avail_context['target_code'], setting_name=PHOTOMETRY)))

    return verify
