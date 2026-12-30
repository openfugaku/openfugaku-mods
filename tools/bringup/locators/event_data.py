"""Overlay event-table identities from bounded mapped-ID and alternate access.

X70-family rows are 28 bytes, with the scene's draw callback at +8. X-T1 5.52
rows are 16 bytes, with the draw callback at +0 (xt1_scene_dispatch). table()
returns either layout with its stride and draw-callback offset.
"""
import hashlib

from tools import firmware_registry as registry
from . import menu_layout, xt1_scene_dispatch


CONTRACTS = {'overlay_event_table'}
# The scene-name enum every body carries; its values number the table's rows.
SCENE_ENUM_ANCHOR = 'UILIB_SUB_SCR_SETUP'
# X70-family rows: header, footer, draw, alternate words; the draw callback is
# the word a scene with one callback sets.
DRAW_OFFSET = 8
# X-T1 5.52 rows: xt1_scene_dispatch checks the scene-314 row is (callback, 0,
# 0, 0), and 229 of the 295 scenes X70 names the same carry X70's +8 word in
# the X-T1's +0 word alone.
XT1_DRAW_OFFSET = 0
MAPPED_ACCESS = bytes.fromhex('010040e2800160e0003183e0180093e5')
ALTERNATE_ACCESS = bytes.fromhex('012044e2822162e0023183e01530d3e5')


def digest(raw):
    return hashlib.sha256(raw).hexdigest()


def sites(view, marker):
    seen = set()
    for base, raw in view.regions:
        offset = raw.find(marker)
        while offset >= 0:
            address = base+offset
            if address % 4 == 0 and address not in seen:
                seen.add(address)
                yield address
            offset = raw.find(marker, offset+1)


def wide(code):
    if ([(i.mnemonic, i.op_str.split(',')[0]) for i in code]
            != [('movw', 'r3'), ('movt', 'r3')]):
        raise ValueError('Table base lacks adjacent unconditional address halves')
    return code[0].operands[1].imm | code[1].operands[1].imm << 16


def witness(view, address, size):
    return dict(address=address, size=size, sha256=digest(view.read(address, size)))


def getter(view, marker, prefix):
    start = marker-prefix
    code = view.instructions(start, prefix+28)
    pairs = [(i.mnemonic, i.op_str) for i in code]
    if len(code) != (prefix+28)//4 or pairs[:2] != [
            ('str', 'fp, [sp, #-4]!'), ('add', 'fp, sp, #0')]:
        raise ValueError('Mapped-ID getter prologue differs')
    register = code[2].op_str.split(',')[0]
    if register not in ('r2', 'r3') or pairs[2:4] != [
            ('sub', f'{register}, r0, #1'), ('uxth', f'{register}, {register}')]:
        raise ValueError('Mapped-ID getter lacks the finite 16-bit index')
    if prefix == 32:
        if (code[4].mnemonic != 'cmp' or code[4].op_str.split(',')[0] != register
                or code[4].operands[1].type != 2 or code[5].mnemonic not in ('bhs', 'bhi')):
            raise ValueError('Mapped-ID immediate bound differs')
        # bhs: exclusive bound (X70); bhi: inclusive bound (X30 1.03 0x019f4cec).
        count = code[4].operands[1].imm + (code[5].mnemonic == 'bhi')
        branch, halves = code[5], code[6:8]
    else:
        if (code[4].mnemonic != 'movw' or code[4].op_str.split(',')[0] != 'r3'
                or pairs[5] != ('cmp', f'{register}, r3') or code[6].mnemonic != 'bhi'):
            raise ValueError('Mapped-ID inclusive bound differs')
        count, branch, halves = code[4].operands[1].imm+1, code[6], code[7:9]
    if not 0 < count <= 1024 or branch.operands[0].imm != marker+16:
        raise ValueError('Mapped-ID bound does not reach the return')
    if pairs[-7:] != [
            ('sub', 'r0, r0, #1'), ('rsb', 'r0, r0, r0, lsl #3'),
            ('add', 'r3, r3, r0, lsl #2'), ('ldr', 'r0, [r3, #0x18]'),
            ('add', 'sp, fp, #0'), ('ldm', 'sp!, {fp}'), ('bx', 'lr')]:
        raise ValueError('Mapped-ID stride/field/return contract differs')
    table = wide(halves)
    raw = view.read(table, count*28)
    for offset in range(0, len(raw), 28):
        row = raw[offset:offset+28]
        if any(row[n] not in (0, 1) for n in (16, 18, 21)):
            raise ValueError('Event-table control fields differ')
        if int.from_bytes(row[24:28], 'little') > 0xffff:
            raise ValueError('Event mapped ID exceeds its namespace')
    return dict(address=table, count=count, stride=28, mapped_id_offset=24,
                getter=witness(view, start, prefix+28), table=witness(view, table, len(raw)))


def alternate_uses(view, table):
    found = []
    for marker in sites(view, ALTERNATE_ACCESS):
        code = view.instructions(marker-8, 64)
        if len(code) != 16:
            continue
        try:
            if wide(code[:2]) != table:
                continue
        except ValueError:
            continue
        pairs = [(i.mnemonic, i.op_str) for i in code]
        if pairs[2:7] != [
                ('sub', 'r2, r4, #1'), ('rsb', 'r2, r2, r2, lsl #3'),
                ('add', 'r3, r3, r2, lsl #2'), ('ldrb', 'r3, [r3, #0x15]'),
                ('cmp', 'r3, #0')]:
            continue
        if code[7].mnemonic != 'beq' or code[7].operands[0].imm != marker+40:
            continue
        if pairs[8:10] != [('mov', 'r0, r4'), ('mov', 'r1, r7')]:
            continue
        if pairs[12:14] != pairs[8:10] or any(code[n].mnemonic != 'bl' for n in (10, 14)):
            continue
        if any(pairs[n] != ('pop', '{r4, r5, r6, r7, fp, pc}') for n in (11, 15)):
            continue
        found.append(dict(code=witness(view, marker-8, 64), alternate_offset=21,
                          alternate_renderer=code[10].operands[0].imm,
                          ordinary_renderer=code[14].operands[0].imm))
    return found


def locate(view):
    found = []
    for marker in sites(view, MAPPED_ACCESS):
        for prefix in (32, 36):
            try:
                result = getter(view, marker, prefix)
                uses = alternate_uses(view, result['address'])
                if len(uses) != 1:
                    continue
                found.append(result | dict(alternate_use=uses[0]))
            except ValueError:
                continue
    if len(found) != 1:
        raise ValueError('No unique bounded event-table getter and alternate consumer')
    return found[0]


def table(corpus):
    """The body's one native scene table: (view, contract). The contract gives
    the table address, row stride, draw-callback offset and row count."""
    def find():
        found = {}
        for unit in registry.unit_names(corpus.entry):
            try:
                view = corpus.in_unit(unit)
                contract = locate(view)
            except (ValueError, registry.RegistryError):
                continue
            found[unit, contract['address']] = (view, dict(contract, draw_offset=DRAW_OFFSET))
        try:
            dispatch = xt1_scene_dispatch.locate(corpus)
        except ValueError:
            dispatch = None
        if dispatch is not None:
            rows = dispatch['dispatch']
            # The table continues past the last named scene; the bound covers named rows.
            count = max(menu_layout.enum_names(corpus, SCENE_ENUM_ANCHOR).values())
            found[dispatch['unit'], rows['table_base']] = (corpus.in_unit(dispatch['unit']), dict(
                address=rows['table_base'], count=count, stride=rows['stride'],
                draw_offset=XT1_DRAW_OFFSET, dispatch=dispatch))
        if len(found) != 1:
            raise ValueError('Native scene table is absent or ambiguous')
        return next(iter(found.values()))
    return corpus.cached('native scene table', find)


def commands(corpus):
    """Where each scene's UI command word is: (view, contract). The contract
    gives its first address, its offset from table()'s address, the stride and
    the row count. X70-family rows carry it at +24; the X-T1 keeps it in a
    second table."""
    view, rows = table(corpus)
    if 'dispatch' in rows:
        source = xt1_scene_dispatch.commands(corpus)
        first = source['address'] + source['command_offset']
    else:
        source = rows
        first = rows['address'] + rows['mapped_id_offset']
    return view, dict(address=first, offset=first - rows['address'], stride=source['stride'], count=source['count'])


def resolve(resolver, name, address):
    source = locate(resolver.source)
    if source['address'] != address:
        raise ValueError('Canonical source is not the checked event table')
    view, target = table(resolver.target)
    # Each side is a checked table fact: the source through its bounded getter
    # and alternate consumer, the target through the same contract or, for the
    # X-T1 row layout, through its checked scene dispatcher.
    contract = 'xt1_scene_dispatch' if 'dispatch' in target else 'mapped-id getter'
    result = dict(unit=view.unit, address=target['address'], reference_address=address,
                  kind='data', grade='reference-verified')
    resolver.target.diagnostics.append(dict(locator='event_data.table', symbol=name,
        value=result, source=source, target=target, target_contract=contract,
        limit='Static target table ABI; event ordinals differ and function exports need execution'))
    return result
