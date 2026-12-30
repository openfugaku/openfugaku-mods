"""Native overlay callbacks identified by checked scene names and event rows.

A semantic table role binds the entry, not the equivalence of its implementation.
The resulting weak function grade still requires a strict native walkthrough.
"""
from . import event_data, menu_layout

CALLBACKS = {
    'ov48_draw_option_panel_01b02214': 'UILIB_SUB_SCR_CUSTOMMENU',
    'overlay_dispatch_linear_category_notice': 'UILIB_SUB_SCR_QMENU_CUSTOM_ITEM_SELECT',
    'overlay_dispatch_date_category_notice': 'UILIB_SUB_SCR_SETUP',
    'overlay_draw_text_entry_keyboard': 'UILIB_SUB_SCR_WLANNAMESET',
}
RENDERER_CALLBACKS = {
    'ov48_draw_option_panel_01aff014', 'ov48_draw_option_panel_01aff3c4',
    'ov48_draw_option_panel_01aff690', 'ov48_draw_option_panel_01affae8',
    'ov48_draw_option_panel_01affe50', 'ov48_draw_option_panel_01b00294',
    'ov48b_context_variants_draw', 'ov48b_context_variants_draw_variant2',
    'ov48b_context_variants_draw_variant3', 'ov48b_metadata_draw_variant5',
    'ov48b_state18_draw_variant2', 'ov48b_state18_draw_variant3',
    'ov48b_state18_draw_variant4', 'ov48b_state18_palette_draw',
    'ov48b_state18_variants_draw', 'ov48b_state18_variants_draw_variant2',
    'ov48b_state18_variants_draw_variant6', 'ov48b_state18_variants_draw_variant7',
    'ov48b_state18_variants_draw_variant8', 'ov48b_state31_palette_draw',
    'ov48b_state31_unselected_draw', 'ov48b_state31_variants_draw',
    'ov48b_state31_variants_draw_variant2', 'ov48b_state31_variants_draw_variant3',
    'ov48b_state31_wide_draw', 'ov48b_state_switch_draw',
    'ov48b_state_switch_draw_variant2', 'ov48b_state_switch_draw_variant3',
    'ov48b_state_switch_palette_draw', 'ov48b_state_switch_unselected_draw',
    'ov48b_state_switch_variants_draw', 'ov48b_state_switch_variants_draw_variant2',
    'ov48b_states33_to37_draw', 'ov48b_states33_to37_draw_variant2',
    'ov48b_states33_to37_draw_variant3', 'ov48b_states33_to37_draw_variant4',
    'ov48b_states33_to37_draw_variant5', 'ov48b_states33_to37_palette_draw',
    'ov48b_states33_to37_unselected_draw', 'overlay_render_parameter_options_view',
    'overlay_render_parameter_suboptions_view',
}
SCENES = dict(FN='UILIB_SUB_SCR_CUSTOMMENU', CARD='UILIB_SUB_SCR_NEWSOUNDSETCHILD',
              Q_ASSIGNMENT='UILIB_SUB_SCR_QMENU_CUSTOM_ITEM_SELECT', REC='UILIB_SUB_SCR_RECMODE',
              SETUP='UILIB_SUB_SCR_SETUP')
MENU_ROOTS = dict(FN_PRESENTATION='UI_MENU_KIND_FUNC_CUSTOM_SET_CALL')
PARTS = dict(FN_TITLE='X_REC_CUS_SET_BAR', FN_ROW_TEMPLATE='REC_CUS_SET1',
             FN_CAPTION_TEMPLATE='X_REC_CUS_SET1')
FN_TRANSIENT_ROLES = ('UILIB_SUB_SCR_CUSTOMMENU', 'UILIB_SUB_SCR_CYLINDER_MENU_ADV')


def menu_roots(corpus):
    values = menu_layout.enum_names(corpus, 'UI_MENU_KIND_SETUP')
    return {key: values[name] for key, name in MENU_ROOTS.items()}


# X-Processor 5 bodies have no UILIB_SUB_SCR_CUSTOMMENU name; SETUP is a role
# every body carries, and any member proves the same enum chain.
ENUM_ANCHOR = event_data.SCENE_ENUM_ANCHOR


def names(corpus):
    return menu_layout.enum_names(corpus, ENUM_ANCHOR)


def table(corpus):
    return event_data.table(corpus)


def callback_entry(corpus, role):
    """Prove a native callback from its named event row without a family index."""
    scene = names(corpus).get(role)
    view, contract = table(corpus)
    if type(scene) is not int or not 1 <= scene <= contract['count']:
        raise ValueError('Native callback scene has no checked named event row')
    slot = contract['address'] + (scene - 1) * contract['stride'] + contract['draw_offset']
    pointer, = view.words(slot, 1)
    if not pointer or pointer % 4:
        raise ValueError('Native scene callback is null or unaligned')
    return view, pointer, dict(scene=scene, role=role, slot=slot,
        callback=pointer, table=contract, enum=next(d for d in reversed(corpus.diagnostics)
            if d.get('locator') == 'menu_layout.enum_names' and d.get('anchor') == ENUM_ANCHOR))


def callback(corpus, role, index=None):
    """Attach the unique indexed identity required for function resolution.

    Pass the resolver's index: a subset index numbers functions differently
    from the full one, so its ids only agree with members it found itself.
    """
    view, pointer, proof = callback_entry(corpus, role)
    families = corpus.families if index is None else index
    members = families.find(firmware=corpus.entry['id'], unit=view.unit, address=pointer)
    if len(members) != 1:
        raise ValueError('Native scene callback has no unique indexed entry')
    return view, pointer, members[0], proof


def resolve(resolver, name, reference, address):
    role = CALLBACKS[name]
    _, source, member, left = callback(resolver.source, role, resolver.index)
    if source != address or member['id'] != reference['id']:
        raise ValueError('Canonical source callback differs from the named scene role')
    view, target, member, right = callback(resolver.target, role, resolver.index)
    result = dict(unit=view.unit, address=target, reference_address=address, kind='function', grade='weak')
    resolver.target.diagnostics.append(dict(locator='menu_scenes.callback', symbol=name, value=result,
        source=left, target=right, source_pin=resolver.pin(reference), target_pin=resolver.pin(member),
        limit='Native named scene/table binding; no implementation equivalence or execution claim'))
    return result


def resolve_renderer(resolver, name, reference, address):
    """Bind every named source scene using this renderer to one native callback.

    Repeated draw bodies cannot be distinguished by instruction shape alone.
    Scene ordinals may move, and one source callback can serve multiple roles;
    require every role to exist and agree on one indexed target entry.
    """
    view, contract = table(resolver.source)
    roles = []
    for role, scene in names(resolver.source).items():
        if not 1 <= scene <= contract['count']:
            continue
        slot = contract['address'] + (scene - 1) * contract['stride'] + contract['draw_offset']
        if view.words(slot, 1)[0] == address:
            roles.append(role)
    if not roles:
        raise ValueError('Canonical renderer has no named scene callback')
    targets, witnesses = {}, []
    for role in sorted(roles):
        _, source, source_member, left = callback(resolver.source, role, resolver.index)
        if source != address or source_member['id'] != reference['id']:
            raise ValueError('Canonical renderer differs from its named scene roles')
        target_view, target, member, right = callback(resolver.target, role, resolver.index)
        targets[target_view.unit, target] = member
        witnesses.append(dict(role=role, source=left, target=right))
    if len(targets) != 1:
        raise ValueError('Named renderer scenes select different target callbacks')
    (unit, target), member = next(iter(targets.items()))
    result = dict(unit=unit, address=target, reference_address=address, kind='function', grade='weak')
    resolver.target.diagnostics.append(dict(locator='menu_scenes.renderer', symbol=name, value=result,
        scenes=witnesses, source_pin=resolver.pin(reference), target_pin=resolver.pin(member),
        limit='Named native renderer roles; no implementation equivalence or execution claim'))
    return result


def parts(corpus):
    values = menu_layout.enum_names(corpus, 'X_REC_CUS_SET_BAR')
    return {key: values[name] for key, name in PARTS.items()}


def fn_templates(corpus):
    """The native Fn renderer's logical size and first two 92-byte sprites."""
    view, address, role = callback_entry(corpus, 'UILIB_SUB_SCR_CUSTOMMENU')
    # EXR II bodies construct two 0x70-byte packets on the stack, not static
    # sprites. Pin each reviewed complete callback and initializer before
    # interpreting their straight-line immediate stores. The initializer zeros
    # all fields used below (apart from kind=14, overwritten by each packet).
    # X100T 1.11 (overlay48 0x1c190a8, initializer 0x19ab938) has the X30's
    # layout: the same 0x178-byte body, initializer call and packet ranges.
    stack_packet_pins = {
        'x30-103': ('a047de12386a4c17431d8086f6b39562e66711477eb9fd516802a38b42b5d3a2',
                    '686dcc23221e5b07c130c519a330e30fb77bd8b197a69a0df9dc4eb3d7280c17'),
        'x100t-111': ('139dbcad0f66d78bfd6690cdc68fefd25c69aff708f89692330d2f2bc7729a6d',
                      'dd6b76468ab498bc05117ace8dc979649e6f302e38e7d34a1cd8b096580a0f5e'),
    }
    if corpus.entry['id'] in stack_packet_pins:
        from hashlib import sha256
        body_pin, init_pin = stack_packet_pins[corpus.entry['id']]
        body = view.read(address, 0x178)
        if sha256(body).hexdigest() != body_pin:
            raise ValueError('Native Fn stack-packet renderer body differs')
        code = view.instructions(address, 0x178)
        initializer = code[17].operands[0].imm
        init = view.read(initializer, 0x104)
        if sha256(init).hexdigest() != init_pin:
            raise ValueError('Native Fn stack-packet initializer body differs')
        packets = []
        for start, end in ((0x48, 0xc0), (0xd0, 0x13c)):
            packet, registers = bytearray(0x70), {}
            for ins in view.instructions(address + start, end - start):
                operands = ins.operands
                if ins.mnemonic in ('mov', 'movw', 'movt', 'mvn') and operands[0].type == 1 and operands[1].type == 2:
                    register, value = ins.reg_name(operands[0].reg), operands[1].imm
                    if ins.mnemonic == 'movt':
                        if register not in registers:
                            raise ValueError('Native Fn packet has an undefined MOVT low half')
                        value = (registers[register] & 0xffff) | value << 16
                    elif ins.mnemonic == 'mvn':
                        value = ~value
                    registers[register] = value & 0xffffffff
                elif ins.mnemonic in ('str', 'strh', 'strb') and operands[0].type == 1 and operands[1].type == 3:
                    memory = operands[1].mem
                    offset = memory.disp + 0x7c
                    size = {'str': 4, 'strh': 2, 'strb': 1}[ins.mnemonic]
                    register = ins.reg_name(operands[0].reg)
                    if (ins.reg_name(memory.base) != 'fp' or memory.index or ins.writeback
                            or not 0 <= offset <= len(packet) - size or register not in registers):
                        raise ValueError('Native Fn packet store is outside its immediate frame contract')
                    packet[offset:offset + size] = (registers[register] & ((1 << (size * 8)) - 1)).to_bytes(size, 'little')
                else:
                    raise ValueError('Native Fn packet construction is not immediate stores')
            if packet[8:12] != bytes(4):
                raise ValueError('Native Fn packet reserved word is not zero')
            # Canonical 92-byte style view: X70 has a leading type word and
            # a reserved word before kind; X30 has its reserved word after kind.
            packets.append(bytes(4) + packet[:4] + bytes(4) + packet[4:8] + packet[12:88])
        data = b''.join(packets)
        if int.from_bytes(data[96:100], 'little') != parts(corpus)['FN_TITLE']:
            raise ValueError('Native Fn title packet differs from its named part')
        return data, dict(renderer=role, canvas=menu_layout.witness(view, address + 0x40, 0x104),
            initializer=menu_layout.witness(view, initializer, 0x104),
            layout='stack-packet-0x70', renderer_body=menu_layout.witness(view, address, 0x178),
            resource_ids=[int.from_bytes(packet[4:8], 'little') for packet in packets],
            logical_width=640, logical_height=480, sprite_bytes=92)
    code = view.instructions(address, 80)
    from . import menu_notices
    menu_notices.require(menu_notices.pairs(code[:4]), [('push', '{fp, lr}'),
        ('add', 'fp, sp, #4'), ('mov', 'r0, #0x280'), ('mov', 'r1, #0x1e0')])
    if len(code) != 20 or code[17].mnemonic != 'bl' or code[19].mnemonic != 'bl' or code[17].operands[0].imm != code[19].operands[0].imm:
        raise ValueError('Native Fn renderer lacks its paired canvas calls')
    base = menu_notices.wide(code[15:17], 'r0')
    load = code[18]
    if load.mnemonic != 'ldr' or load.reg_name(load.operands[0].reg) != 'r0' or load.operands[1].type != 3 or load.reg_name(load.operands[1].mem.base) != 'pc' or load.operands[1].mem.index:
        raise ValueError('Native Fn title lacks its literal sprite pointer')
    pointer, = view.words(load.address + 8 + load.operands[1].mem.disp, 1)
    if pointer != base + 92:
        raise ValueError('Native Fn canvas records do not have the compiled sprite stride')
    data = view.read(base, 184)
    if int.from_bytes(data[96:100], 'little') != parts(corpus)['FN_TITLE']:
        raise ValueError('Native Fn title sprite differs from its named part')
    return data, dict(renderer=role, canvas=menu_layout.witness(view, base, 184),
        logical_width=640, logical_height=480, sprite_bytes=92)
