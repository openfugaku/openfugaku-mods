"""Static menu dispatch entries nominated by strong named callees.

These instruction contracts produce candidates, never execution evidence.
Every result keeps its exact unit/address and weak analysis grade.

The menu category notice is the dispatcher the message table stores beside tag
0x410, next to the SOUND notice dispatcher (tag 0x40f). It reads the notice
category and event, begins the grid notice, then picks the SETUP_SHOW item (0x58)
or the panel variant. The source and target bodies must agree instruction for
instruction except the notification parameter offsets, the category constant
(the label category numbering moves between bodies) and the call and branch
targets, and both bodies must sit in the same message table slot.
"""
import struct

from tools import firmware_registry as registry
from . import menu_data


CONTRACTS = {
    'overlay_dispatch_category_2e': ('overlay_draw_category_2e_notice',
                                  'overlay_render_menu_item_variant_with_primary_state'),
    'overlay_draw_selected_setting_preview': ('ui_menu_get_report_field_04',
                                              'ui_menu_collect_current_report'),
    'ui_record_dispatch_loop_candidate': ('ui_system_initialize',
                                           'ui_reset_machine_states', 'ui_set_execution'),
    'ui_caller_00f87a9c_helper_4': ('ui_report_api_error',),
    'overlay_draw_menu_category_notice': (
        'overlay_render_menu_item_variant_with_primary_state',
        'overlay_render_menu_item_secondary_variant', 'overlay_draw_menu_item_58_or_panel_51'),
}
# Callees located by any grade (the call graph aligns them) and only compared with the body.
CHECKED_CALLEES = {'overlay_draw_menu_category_notice': ('overlay_begin_grid_notice',)}
CATEGORY_NOTICE = 'overlay_draw_menu_category_notice'
# Firmwares whose category notice body and message table slot were checked against the source.
TARGET_FIRMWARES = frozenset({'xe2-411'})
MESSAGE_RECORD_FUNCTION_OFFSET = 0xc


def handles(name, firmware):
    """Whether the checked menu contracts apply to this name on this firmware."""
    return name in CONTRACTS and (name != CATEGORY_NOTICE or firmware in TARGET_FIRMWARES)


def pairs(code):
    return [(i.mnemonic, i.op_str) for i in code]


def require(actual, expected):
    if actual != expected:
        raise ValueError('Menu dispatch instruction contract differs')


def wide(code, register):
    require([(i.mnemonic, i.op_str.split(',')[0]) for i in code],
            [('movw', register), ('movt', register)])
    return code[0].operands[1].imm | code[1].operands[1].imm << 16


def notice(view, address, ranges, callees, settings):
    if len(ranges) != 1 or ranges[0][0] != address or not 100 <= ranges[0][1]-address <= 200:
        raise ValueError('Notice dispatcher lacks a bounded complete body')
    code = view.instructions(address, ranges[0][1]-address)
    prefix, tail = code[:-22], code[-22:]
    require(pairs(prefix[:2]), [('push', '{fp, lr}'), ('add', 'fp, sp, #4')])
    parameters = wide(prefix[2:4], 'r3')
    if prefix[4].mnemonic != 'ldr' or not prefix[4].op_str.endswith(', [r3]'):
        raise ValueError('Notice parameters lack a pointer load')
    parameter_register = prefix[4].op_str.split(',')[0]
    cache = wide(prefix[-2:], 'r3')
    known, fields = {}, []
    for instruction in prefix[5:-2]:
        register = instruction.op_str.split(',')[0]
        if instruction.mnemonic == 'movw':
            known[register] = instruction.operands[1].imm
        elif instruction.mnemonic == 'movt' and register in known:
            known[register] |= instruction.operands[1].imm << 16
        elif instruction.mnemonic == 'add':
            operand = instruction.operands[1]
            known[register] = known[instruction.reg_name(operand.reg)] + instruction.operands[2].imm
        elif instruction.mnemonic == 'ldr':
            memory = instruction.operands[1].mem
            if instruction.reg_name(memory.base) != parameter_register or register not in ('r0', 'r1'):
                raise ValueError('Notice fields use another object')
            fields.append((register, known[instruction.reg_name(memory.index)] + memory.disp))
        else:
            raise ValueError('Unsupported notice field construction')
    if len(fields) != 2 or fields[0][0] != 'r1' or fields[1] != ('r0', fields[0][1]+4):
        raise ValueError('Notice category/event fields differ')
    sound, volume = settings
    special, ordinary = callees
    require(pairs(tail), [
        ('ldr', 'r2, [r3, #0x1b8]'), ('ldr', 'r3, [r3, #0x1bc]'),
        ('cmp', 'r3, #8'), ('cmpne', 'r2, #8'), ('beq', f'#{tail[11].address:#x}'),
        ('cmp', 'r3, #7'), ('cmpne', 'r2, #7'), ('beq', f'#{tail[11].address:#x}'),
        ('cmp', 'r3, #9'), ('cmpne', 'r2, #9'), ('bne', f'#{tail[18].address:#x}'),
        ('cmp', f'r1, #{sound:#x}'), ('cmpeq', 'r0, #3'), ('beq', f'#{tail[16].address:#x}'),
        ('cmp', f'r1, #{volume:#x}'), ('bne', f'#{tail[18].address:#x}'),
        ('bl', f'#{special:#x}'), ('pop', '{fp, pc}'),
        ('mov', 'r0, #0x4c'), ('mov', 'r1, #0'), ('bl', f'#{ordinary:#x}'), ('pop', '{fp, pc}')])
    return dict(parameters_pointer=parameters, category_offset=fields[0][1],
                event_offset=fields[1][1], cache=cache, settings=settings)


def category_notice(view, address, ranges, callees):
    if len(ranges) != 1 or ranges[0][0] != address or not 0x80 <= ranges[0][1]-address <= 0x100:
        raise ValueError('Category notice lacks a bounded complete body')
    code = view.instructions(address, ranges[0][1]-address)
    require(pairs(code[:2]), [('push', '{r3, r4, r5, r6, r7, r8, fp, lr}'), ('add', 'fp, sp, #0x1c')])
    start = next((n for n, i in enumerate(code) if (i.mnemonic, i.op_str) == ('ldr', 'r4, [r3, #0x1b8]')), None)
    if start is None or start < 8:
        raise ValueError('Category notice lacks the cached state loads')
    cache = wide(code[start-2:start], 'r3')
    parameters = wide(code[2:4], 'r3')
    if code[4].mnemonic != 'ldr' or not code[4].op_str.endswith(', [r3]'):
        raise ValueError('Category notice parameters lack a pointer load')
    pointer = code[4].op_str.split(',')[0]
    known, fields = {}, []
    for instruction in code[5:start-2]:
        register = instruction.op_str.split(',')[0]
        if instruction.mnemonic == 'movw':
            known[register] = instruction.operands[1].imm
        elif instruction.mnemonic == 'movt' and register in known:
            known[register] |= instruction.operands[1].imm << 16
        elif instruction.mnemonic == 'add':
            known[register] = known[instruction.reg_name(instruction.operands[1].reg)] + instruction.operands[2].imm
        elif instruction.mnemonic == 'ldr':
            memory = instruction.operands[1].mem
            if instruction.reg_name(memory.base) != pointer:
                raise ValueError('Category notice fields use another object')
            fields.append((register, known[instruction.reg_name(memory.index)] + memory.disp))
        else:
            raise ValueError('Unsupported category notice field construction')
    if len(fields) != 2 or fields[0][0] != 'r5' or fields[1] != ('r7', fields[0][1]+4):
        raise ValueError('Category notice category/event fields differ')
    tail = code[start:]
    if len(tail) < 40 or tail[6].mnemonic != 'cmpne':
        raise ValueError('Category notice gate differs')
    category = tail[6].operands[1].imm
    variant, secondary, panel, grid = callees
    def at(n):
        return f'#{tail[0].address + 4*n:#x}'
    require(pairs(tail), [
        ('ldr', 'r4, [r3, #0x1b8]'), ('ldr', 'r6, [r3, #0x1bc]'), ('ldr', 'r8, [r3, #0x1c0]'),
        ('cmp', 'r4, #8'), ('bne', at(10)), ('cmp', 'r7, #0xb'), ('cmpne', f'r5, #{category:#x}'),
        ('bne', at(10)), ('mov', 'r0, #6'), ('bl', f'#{grid:#x}'),
        ('movw', tail[10].op_str), ('movt', tail[11].op_str), ('ldr', 'r3, [r3, #0x1c0]'),
        ('cmp', 'r3, #6'), ('bne', at(18)), ('mov', 'r0, #0x58'), ('bl', f'#{secondary:#x}'),
        ('pop', '{r3, r4, r5, r6, r7, r8, fp, pc}'),
        ('cmp', 'r6, #8'), ('cmpne', 'r4, #8'), ('beq', at(29)),
        ('cmp', 'r6, #7'), ('cmpne', 'r4, #7'), ('beq', at(29)),
        ('cmp', 'r6, #9'), ('cmpne', 'r4, #9'), ('beq', at(29)),
        ('cmp', 'r8, #6'), ('bne', at(36)),
        ('cmp', 'r5, #7'), ('cmpeq', 'r7, #0xb'), ('beq', at(34)),
        ('cmp', f'r5, #{category:#x}'), ('bne', at(36)),
        ('bl', f'#{panel:#x}'), ('pop', '{r3, r4, r5, r6, r7, r8, fp, pc}'),
        ('mov', 'r0, #0x58'), ('mov', 'r1, #0'), ('bl', f'#{variant:#x}'),
        ('pop', '{r3, r4, r5, r6, r7, r8, fp, pc}')])
    if wide(tail[10:12], 'r3') != cache:
        raise ValueError('Category notice reloads another cache')
    return dict(parameters_pointer=parameters, category_offset=fields[0][1],
                event_offset=fields[1][1], cache=cache, category=category, event=0xb)


def message_tag(view, address):
    """The message table tag stored beside the unique table word holding ``address``."""
    needle = struct.pack('<I', address)
    sites = []
    for unit in registry.unit_names(view.entry):
        for base, data in registry.regions(view.entry, unit):
            at = data.find(needle)
            while at >= 0:
                if at % 4 == 0 and at >= MESSAGE_RECORD_FUNCTION_OFFSET:
                    sites.append((base + at, data, at))
                at = data.find(needle, at + 1)
    if len(sites) != 1:
        raise ValueError('Category notice is not held by exactly one message table word')
    site, data, at = sites[0]
    return site, struct.unpack_from('<I', data, at - MESSAGE_RECORD_FUNCTION_OFFSET)[0]


def preview(view, address, callees):
    code = view.instructions(address, 108)
    require(pairs(code[:3]), [('push', '{r4, r5, r6, r7, r8, sl, fp, lr}'),
                            ('add', 'fp, sp, #0x1c'), ('sub', 'sp, sp, #0x50')])
    cache, ui = wide(code[3:5], 'r3'), wide(code[7:9], 'r3')
    require(pairs(code[5:7]), [('ldr', 'r4, [r3, #0x1b8]'), ('ldr', 'r5, [r3, #0x1bc]')])
    first, second = callees
    require(pairs(code[9:14]), [('ldr', 'r3, [r3]'), ('ldr', 'r7, [r3, #0x124]'),
                              ('bl', f'#{first:#x}'), ('mov', 'r6, r0'), ('mov', 'r3, #0')])
    require(pairs(code[14:25]), [('str', f'r3, [fp, #-{offset:#x}]')
                               for offset in range(0x48, 0x1c, -4)])
    require(pairs(code[25:]), [('sub', 'r0, fp, #0x48'), ('bl', f'#{second:#x}')])
    return dict(cache=cache, ui_pointer=ui, report_bytes=44, report_fp_offset=0x48)


def task(view, address, callees):
    code = view.instructions(address, 68)
    initialize, reset, execute = callees
    require(pairs(code[:5]), [('push', '{r4, r5, r6, fp, lr}'), ('add', 'fp, sp, #0x10'),
                            ('sub', 'sp, sp, #0xc'), ('bl', f'#{initialize:#x}'), ('bl', f'#{reset:#x}')])
    policy, inputs = wide(code[5:7], 'r4'), wide(code[7:9], 'r6')
    if code[9].mnemonic != 'bl':
        raise ValueError('UI task heartbeat is absent')
    require(pairs(code[10:]), [('mov', 'r5, #0'), ('str', 'r5, [sp]'),
                              ('mov', 'r0, r5'), ('mov', 'r1, r5'),
                              ('mov', 'r2, r5'), ('mov', 'r3, r5'), ('bl', f'#{execute:#x}')])
    return dict(frame_policy=policy, input_state=inputs, heartbeat=code[9].operands[0].imm)


def event_reader(view, address, ranges, error):
    code = view.instructions(address, 96)
    require(pairs(code[:12]), [
        ('push', '{r4, r5, r6, r7, r8, sl, fp, lr}'), ('add', 'fp, sp, #0x1c'),
        ('sub', 'sp, sp, #0x20'), ('mov', 'r5, r0'), ('movw', 'r3, #0x10a'),
        ('str', 'r3, [fp, #-0x2c]'), ('str', 'r0, [fp, #-0x28]'),
        ('add', 'r3, r0, #4'), ('str', 'r3, [fp, #-0x24]'),
        ('add', 'r3, r0, #0xc'), ('str', 'r3, [fp, #-0x20]'), ('sub', 'r0, fp, #0x2c')])
    if code[12].mnemonic != 'bl':
        raise ValueError('UI event queue request is absent')
    require(pairs(code[13:14]), [('mov', 'r6, r0')])
    status = wide(code[14:16], 'r3') + wide(code[16:18], 'r2')
    require(pairs(code[18:20]), [('str', 'r0, [r3, r2]'), ('cmp', 'r0, #0')])
    full = [instruction for lo, hi in ranges for instruction in view.instructions(lo, hi-lo)]
    if not any(i.mnemonic == 'bl' and i.operands[0].imm == error for i in full):
        raise ValueError('UI event receiver calls another error API')
    return dict(request_id=0x10a, request=code[12].operands[0].imm, status_address=status)


def settings(view):
    graph = menu_data.graph(view)
    sound = graph['nodes']['UI_MENU_KIND_SETUP_SOUND']
    volume = graph['nodes']['UI_MENU_KIND_SETUP_VOLUME']
    if (graph['slots']['UI_MENU_KIND_SETUP/120']['child'] != sound['address']
            or graph['slots']['UI_MENU_KIND_SETUP_SOUND/3']['child'] != volume['address']):
        raise ValueError('SOUND/volume lack positive target graph edges')
    return sound['setting'], volume['setting']


def inspect(view, name, pin, callees, named_settings=None):
    if view.arch != 'arm32':
        raise ValueError('Unsupported menu dispatch architecture')
    address, ranges = pin['address'], pin['ranges']
    minimum = {'overlay_dispatch_category_2e': 100, 'overlay_draw_selected_setting_preview': 108,
               'ui_record_dispatch_loop_candidate': 68, 'ui_caller_00f87a9c_helper_4': 96,
               CATEGORY_NOTICE: 0x80}[name]
    if not any(lo == address and hi-address >= minimum for lo, hi in ranges):
        raise ValueError('Menu dispatch prefix exceeds its indexed function body')
    if name == 'overlay_dispatch_category_2e':
        return notice(view, address, ranges, callees, named_settings)
    if name == CATEGORY_NOTICE:
        return category_notice(view, address, ranges, callees)
    if name == 'overlay_draw_selected_setting_preview':
        return preview(view, address, callees)
    if name == 'ui_record_dispatch_loop_candidate':
        return task(view, address, callees)
    return event_reader(view, address, ranges, callees[0])


def strong_callee(resolver, name, confirmations, strong=True):
    source = resolver.index.find(name, firmware=resolver.source.entry['id'], unit='main')
    if len(source) != 1:
        raise ValueError('Menu callee lacks a unique canonical source identity')
    member = source[0]
    target = resolver.function(name, member, member['key']['address'], confirmations)
    if strong and target['grade'] not in ('identical', 'same-code'):
        raise ValueError('Menu dispatch requires strong unchanged named callees')
    return member['key']['address'], target, resolver.pin(member)


def resolve(resolver, name, reference, address, confirmations):
    if not handles(name, resolver.target.entry['id']):
        raise ValueError('Menu dispatch contract is not checked for this firmware')
    anchors = [strong_callee(resolver, callee, confirmations) for callee in CONTRACTS[name]]
    checked = [strong_callee(resolver, callee, confirmations, strong=False)
               for callee in CHECKED_CALLEES.get(name, ())]
    source_pin = resolver.pin(reference)
    if source_pin['address'] != address:
        raise ValueError('Menu dispatch source identity differs')
    source_settings = settings(resolver.source) if name == 'overlay_dispatch_category_2e' else None
    source_callees = [a for a, _, _ in anchors + checked]
    left = inspect(resolver.source, name, source_pin, source_callees, source_settings)
    target_settings = settings(resolver.target) if source_settings is not None else None
    candidates = {}
    for unit in registry.unit_names(resolver.target.entry):
        view = resolver.target.in_unit(unit)
        for site in view.direct_call_sites(anchors[0][1]['address']):
            try:
                candidate, _ = view.function_at(site)
                members = resolver.index.find(firmware=view.entry['id'], unit=unit, address=candidate)
                if len(members) != 1:
                    continue
                pin = resolver.pin(members[0])
                contract = inspect(view, name, pin, [row['address'] for _, row, _ in anchors + checked],
                                   target_settings)
            except (ValueError, IndexError, KeyError):
                continue
            candidates[unit, candidate] = dict(pin=pin, contract=contract)
    if len(candidates) != 1:
        raise ValueError('Menu dispatch entry is absent or ambiguous')
    (unit, candidate), right = next(iter(candidates.items()))
    table = None
    if name == CATEGORY_NOTICE:
        source_site, source_tag = message_tag(resolver.source, address)
        target_site, target_tag = message_tag(resolver.target, candidate)
        if source_tag != target_tag:
            raise ValueError('Category notice sits in another message table slot')
        table = dict(tag=source_tag, source_site=source_site, target_site=target_site)
    value = dict(unit=unit, address=candidate)
    result = value | dict(reference_address=address, kind='function', grade='weak')
    resolver.target.diagnostics.append(dict(locator='menu_notices.static', symbol=name,
        value=result, source=dict(pin=source_pin, contract=left), target=right,
        anchors=anchors, checked_callees=checked, message_table=table,
        limit='Bounded static locator; no execution evidence, family-grade promotion or full-function equivalence'))
    return result
