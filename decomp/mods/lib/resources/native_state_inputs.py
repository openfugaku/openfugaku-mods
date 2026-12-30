"""Small native state views checked against the selected stock accessors.

These are build-time ROM inspections. A peripheral never consumes this data or
observes program state. Native Q/Fn and binding code use the resulting selected
firmware addresses instead of borrowing X70's large C structure offsets.
"""
from hashlib import sha256
import json

from decomp.mods.lib.resources.stock_choice_inputs import StockInputError

SYMBOLS = ('ui_set_execution', 'ui_input_set_focus_mode', 'ui_input_set_shutter_speed',
           'ui_input_set_disp_mode', 'ui_setting_mode_flag_clear', 'ui_setting_mode_flag_is_set',
           'ui_setting_bitset_word_index', 'ui_setting_bitset_bit_mask',
           'ui_commit_pending_frame_mode', 'frame_policy', 'ui_input_settings')
# The Fn operation reader (fn_contract, for stock-settings): touch-Fn bodies map a
# stored operation byte to a setting code. Bodies without the mapper (X20 1.03) have none.
FN_SYMBOLS = ('ui_map_direction_notification_code', 'ui_setting_current_value', 'frame_policy')

# Cortex-A7 SD card-mod backends (X-Processor Pro and X-Processor 4). Both keep the UI
# modes as bytes rotated by ui_commit_pending_frame_mode; each target names that entry.
A7_CARD_BACKENDS = ('xpp', 'xp4')

# Widths of the field accesses a native input setter makes. ui_input_state keeps
# whole words on the X70 family and bytes on the X-T30 (eFocusMode +0x60,
# eDispMode +0x9f), so the setter contract is told apart by width, not by name.
ACCESS_WIDTHS = {'ldr': 4, 'ldrb': 1, 'ldrh': 2, 'str': 4, 'strb': 1, 'strh': 2}


def field_address(flow, effective, base, extent):
    """The one field address a native input setter reads and writes at one width.

    Every ui_input_set_* body compares the value it was given with the field it
    changes and then stores that field, so the field is one address the body
    both loads and stores. Word setters use ldr/str, byte setters ldrb/strb and
    halfword setters ldrh/strh; the width comes from the mnemonic, so a store
    only counts when its own load used the same width. Reads of neighboring
    state in the same body (the X-T30 setters test ui_overlay_debug_state bytes
    at +0x5e6, +0x1d and +0x5e5) stay outside [base, base + extent) and never
    become the field.

    A setter without the trace comparison (X20 1.03 `str r0, [r3, #off]`) reads
    nothing in the range; its one store is the field.
    """
    loaded, stored = {}, {}
    for ins, before, _ in flow:
        width = ACCESS_WIDTHS.get(ins.mnemonic)
        if width is None:
            continue
        address = effective(ins, before)
        if address is None or not base <= address < base + extent:
            continue
        if ins.mnemonic.startswith('ldr'):
            loaded[address] = width
        else:
            stored[address] = width
    fields = {address for address, width in stored.items() if loaded.get(address) == width}
    if not fields and not loaded and len(stored) == 1:
        fields = set(stored)
    if len(fields) != 1:
        raise StockInputError('Native input setter does not read and write one field')
    return fields.pop()


def execution_packet(flow, effective, base, extent):
    """The five adjacent stores a ui_set_execution body writes, ascending.

    Both stock shapes write one command record from one base into four-byte
    slots: the X70 family writes five words at +0x0..+0x10, and the X-T30 2.01
    writes the command halfword at +0x4b0, leaving the two bytes a word slot
    has left, then four words at +0x4b4..+0x4c0. The body is therefore one
    halfword or word store followed by four word stores in the next four slots;
    anything else is not the stock command.
    """
    stores = []
    for ins, before, _ in flow:
        width = ACCESS_WIDTHS.get(ins.mnemonic)
        if width is None or ins.mnemonic.startswith('ldr'):
            continue
        address = effective(ins, before)
        if address is not None and base <= address < base + extent:
            stores.append((address, width))
    stores.sort()
    if len(stores) != 5:
        raise StockInputError('Native execution command is not five adjacent stores')
    if stores[0][1] not in (2, 4) or any(width != 4 for _, width in stores[1:]):
        raise StockInputError('Native execution command is not a halfword or word followed by four words')
    first = stores[0][0]
    if [address for address, _ in stores] != [first + 4 * index for index in range(5)]:
        raise StockInputError('Native execution command is not five adjacent stores')
    return stores


def _accessors(firmware):
    """The selected firmware's corpus and frame-policy base, a proofs map,
    readers for a committed accessor's span, an operand's effective address
    and a function's dataflow, and the uncached-alias fold."""
    from tools.bringup.locators.corpus import CommittedFamilies, Corpus
    corpus = Corpus(firmware.firmware_id, families=CommittedFamilies())
    from tools.firmware_registry import number
    alias = number(firmware.entry['cpu']['uncached_alias'])
    frame = firmware.symbol('frame_policy')
    proofs = {}
    def canonical(address):
        return address & ~alias if alias <= address < 2 * alias else address
    def function(name):
        row = firmware.committed_symbol(name)
        if row is None or row['kind'] != 'function':
            raise StockInputError('Native state accessor unavailable: ' + name)
        entry = firmware.symbol(name)
        ranges = json.loads(row['other_ranges'])
        if not ranges or ranges[0][0] != entry:
            raise StockInputError('Native state accessor has no complete entry span: ' + name)
        proofs[name] = dict(entry=entry, grade=row['tier'], ranges=ranges,
            sha256=sha256(b''.join(firmware.read(lo, hi-lo) for lo, hi in ranges)).hexdigest())
        return entry, ranges
    def effective(ins, before):
        operand = ins.operands[-1]
        if operand.type != 3:
            return None
        mem = operand.mem
        base = before.get(ins.reg_name(mem.base))
        if base is None:
            return None
        index = 0
        if mem.index:
            known = before.get(ins.reg_name(mem.index))
            if known is None:
                return None
            index = known[0] << operand.shift.value
        return canonical(base[0] + index + mem.disp)
    def flow(name):
        _, ranges = function(name)
        for lo, hi in ranges:
            yield from corpus.dataflow(lo, hi-lo)
    return corpus, frame, proofs, function, effective, flow, canonical


def contract(firmware):
    if firmware.entry['cpu']['arch'] == 'aarch64':
        return aarch64_contract(firmware)
    if firmware.target.get('backend') in A7_CARD_BACKENDS:
        return a7_card_contract(firmware)
    corpus, frame, proofs, function, effective, flow, canonical = _accessors(firmware)
    inputs = firmware.symbol('ui_input_settings')
    def field(name):
        try:
            return field_address(flow(name), effective, inputs, 0x2000)
        except StockInputError as error:
            raise StockInputError(f'{error}: {name}') from None
    packet = execution_packet(flow('ui_set_execution'), effective, frame, 0x20000)

    _, ranges = function('ui_setting_mode_flag_clear')
    candidates = set()
    for lo, hi in ranges:
        body = list(corpus.dataflow(lo, hi-lo))
        for index, (ins, before, _) in enumerate(body):
            if ins.mnemonic != 'ldr' or index < 1 or index + 2 >= len(body):
                continue
            mem = ins.operands[-1]
            if mem.type != 3 or not mem.mem.index or mem.shift.value != 2:
                continue
            adds = []
            for prior, _, _ in reversed(body[:index]):
                if (prior.mnemonic == 'add' and len(prior.operands) == 3
                        and prior.operands[2].type == 2 and prior.operands[0].reg == mem.mem.index
                        and prior.operands[1].reg == mem.mem.index):
                    adds.append(prior.operands[2].imm)
                else:
                    break
            bit = body[index+1][0]
            store = body[index+2][0]
            if (not adds or bit.mnemonic != 'bic' or store.mnemonic != 'str'
                    or store.operands[-1].mem.base != mem.mem.base
                    or store.operands[-1].mem.index != mem.mem.index
                    or store.operands[-1].shift.value != mem.shift.value):
                continue
            base = before.get(ins.reg_name(mem.mem.base))
            if base is not None:
                candidates.add(canonical(base[0] + (sum(adds) << 2) + mem.mem.disp))
    if len(candidates) != 1:
        raise StockInputError('Native mode flag clear has no unique indexed word array')
    flags, = candidates
    _, limit_ranges = function('ui_setting_mode_flag_is_set')
    guard = False
    for lo, hi in limit_ranges:
        code = corpus.instructions(lo, hi-lo)
        ids = {'r0'}
        for index, ins in enumerate(code):
            if ins.mnemonic == 'bl':
                break
            if (ins.mnemonic == 'mov' and len(ins.operands) == 2
                    and ins.operands[1].type == 1 and ins.reg_name(ins.operands[1].reg) in ids):
                ids.add(ins.reg_name(ins.operands[0].reg))
            if (ins.mnemonic == 'cmp' and ins.reg_name(ins.operands[0].reg) in ids
                    and ins.operands[1].type == 2 and ins.operands[1].imm == 0x600
                    and index + 1 < len(code) and code[index+1].mnemonic == 'bhs'):
                tail = corpus.instructions(code[index+1].operands[0].imm, 8)
                guard = [(i.mnemonic, i.op_str) for i in tail] == [('mov', 'r0, #0'), ('pop', '{r4, r5, fp, pc}')]
    if not guard:
        raise StockInputError('Native mode flags do not have the compiled key limit')

    entry, commit_ranges = function('ui_commit_pending_frame_mode')
    from tools.bringup.locators.state_hints import inspect_pending_mode
    first_start, first_end = commit_ranges[0]
    if first_start != entry or first_end < entry:
        raise StockInputError('Native mode commit has no contiguous entry span')
    pending, commit = inspect_pending_mode(corpus, entry, firmware.fact('ui_mode'),
                                          size=first_end + 1 - entry)
    proofs['ui_commit_pending_frame_mode'] = dict(entry=entry,
        ranges=[[entry, entry + 0x90]], sha256=sha256(firmware.read(entry, 0x90)).hexdigest(),
        current_mode=commit['current_mode'], copies=commit['copies'], inspected=commit['proof'])
    shutdown, proofs['shutdown_mode'] = shutdown_mode(firmware, corpus, entry, pending)
    # MENU press/release handlers identify the REC machine independently of
    # the reference structure layout (X70 +0x8c, X30 +0x94).
    from tools.bringup.key_trace import machine_dispatcher
    from tools.bringup.locators.record_input import locate
    try:
        menu_keys = [row['event'] for row in firmware.fact('debug_keys') if row['name'] == 'EXE_M']
        if len(menu_keys) != 1:
            raise ValueError('Expected one native MENU key')
        machine = machine_dispatcher(corpus)
        # A body whose REC idle state acts on MENU press only (X20 generation)
        # declares that state; the locator checks it against the action table.
        declared = firmware.target.get('rec_idle_state')
        record = locate(corpus, machine, menu_keys[0],
                        idle_state=None if declared is None else int(declared, 0))
        base = firmware.symbol('ui_current_operation_status')
        if (record['state_width'] != 2 or record['state_address'] != base + record['machine'] * 2
                or machine['tables'][5] != base
                or (record['edges'] == 'press_release' and record['states'] != [4])):
            raise ValueError('Native REC state does not match the halfword array/idle contract')
    except (ValueError, KeyError) as error:
        raise StockInputError('Native REC state unavailable: ' + str(error)) from error
    proofs['record_state'] = dict(machine=machine, record=record)
    # The X70 generation also idles in states 5 and 23, which take no distinct
    # MENU edges; the press-only generation idles in its one declared state.
    # State 23 is its open shooting menu; the other idle states show live view.
    live_states = [4, 5] if record['edges'] == 'press_release' else record['states']
    idle_states = live_states + [23] if record['edges'] == 'press_release' else live_states
    return dict(MODE_ADDRESS=firmware.fact('ui_mode'), PENDING_MODE_ADDRESS=pending, MODE_FLAGS_ADDRESS=flags,
        REC_MODE=firmware.fact('ui_modes')['rec'], PLAY_MODE=firmware.fact('ui_modes')['play'],
        SHUTDOWN_MODE=shutdown, REC_IDLE_STATES=idle_states, REC_LIVE_STATES=live_states,
        EXECUTION_MODE_ADDRESS=packet[-1][0],
        CREC_ADDRESS=record['state_address'], CREC_INDEX=record['machine'], CREC_X30=int(firmware.firmware_id == 'x30-103'),
        FOCUS_ADDRESS=field('ui_input_set_focus_mode'),
        SHUTTER_CODE_ADDRESS=field('ui_input_set_shutter_speed'),
        DISPLAY_ADDRESS=field('ui_input_set_disp_mode')), proofs


def fn_contract(firmware):
    """The frame-policy byte holding the native Fn operation, from the selected
    firmware's ui_setting_current_value call into ui_map_direction_notification_code
    (or the mapper's own switch). Only touch-Fn bodies have the mapper."""
    corpus, frame, proofs, function, effective, _, _ = _accessors(firmware)
    mapping = firmware.symbol('ui_map_direction_notification_code')
    _, ranges = function('ui_setting_current_value')
    operations = set()
    for lo, hi in ranges:
        for ins in corpus.instructions(lo, hi-lo):
            if ins.mnemonic != 'bl' or ins.operands[0].imm != mapping:
                continue
            start = max(lo, ins.address - 128)
            for load, before, _ in corpus.dataflow(start, ins.address-start):
                if (load.address == ins.address - 4 and load.mnemonic == 'ldrb'
                        and load.reg_name(load.operands[0].reg) == 'r0'):
                    address = effective(load, before)
                    if address is not None and frame <= address < frame + 0x20000:
                        operations.add(address)
    if not operations:
        # Some firmwares read the operation inside the mapper instead of
        # passing it as an argument. Inspect its checked body and still
        # require one unambiguous frame-policy byte feeding its switch.
        _, mapper_ranges = function('ui_map_direction_notification_code')
        for lo, hi in mapper_ranges:
            body = list(corpus.dataflow(lo, hi-lo))
            for index, (load, before, _) in enumerate(body):
                if load.mnemonic != 'ldrb' or index + 3 >= len(body):
                    continue
                sub, compare, dispatch = (body[index + step][0] for step in (1, 2, 3))
                register = load.operands[0].reg
                if not (sub.mnemonic == 'sub' and len(sub.operands) == 3
                        and sub.operands[0].reg == register and sub.operands[1].reg == register
                        and sub.operands[2].type == 2 and sub.operands[2].imm == 1
                        and compare.mnemonic == 'cmp' and len(compare.operands) == 2
                        and compare.operands[0].reg == register and compare.operands[1].type == 2
                        and 0 < compare.operands[1].imm < 256
                        and dispatch.mnemonic == 'ldrls' and len(dispatch.operands) == 2
                        and dispatch.reg_name(dispatch.operands[0].reg) == 'pc'
                        and dispatch.operands[1].type == 3
                        and dispatch.reg_name(dispatch.operands[1].mem.base) == 'pc'
                        and dispatch.operands[1].mem.index == register
                        and dispatch.operands[1].shift.value == 2):
                    continue
                address = effective(load, before)
                if address is not None and frame <= address < frame + 0x20000:
                    operations.add(address)
    if len(operations) != 1:
        raise StockInputError('Native Fn current path has no unique byte operation reader')
    operation, = operations
    return dict(FN_OPERATION_ADDRESS=operation), proofs


def a7_card_contract(firmware):
    """Cortex-A7 SD card-mod bodies: the current and pending UI modes, proven from the mode commit.

    On the X-T20 (X-Processor Pro) and X-T3 (X-Processor 4) the native modes are bytes: ui_commit_pending_frame_mode moves
    previous -> older, current -> previous, pending -> current, then clears pending, all with
    ldrb/strb at one base (the X70 copies words). The entry comes from the target's symbols; a
    target without it is refused naming the symbol. MODE and PENDING_MODE are emitted with
    *_BYTES = 1, so generate.py declares byte reads, and the REC and PLAY mode numbers come from
    the ui_modes fact of a body that has it. The other X70 fields have no proof on these bodies
    and stay undefined, so consumers that need them fail to compile."""
    from tools.bringup.locators.corpus import Corpus
    name = 'ui_commit_pending_frame_mode'
    try:
        inline = firmware.target.get('symbols', {})
        entry = int(inline[name], 0) if name in inline else firmware.mapped_symbols[name]
    except (KeyError, ValueError):
        raise StockInputError(f'{firmware.firmware_id}: native mode commit unavailable: target symbol {name}') from None
    corpus = Corpus(firmware.firmware_id)
    size = 0x40
    moves = []
    for ins, before, _ in corpus.dataflow(entry, size):
        if ins.mnemonic not in ('ldrb', 'strb'):
            continue
        operand = ins.operands[-1]
        base = before.get(ins.reg_name(operand.mem.base))
        index = before.get(ins.reg_name(operand.mem.index)) if operand.mem.index else (0,)
        if base is None or index is None or operand.shift.value:
            raise StockInputError('Native mode commit has an unresolved byte access')
        value = before.get(ins.reg_name(ins.operands[0].reg)) if ins.mnemonic == 'strb' else None
        moves.append((ins.mnemonic, ins.reg_name(ins.operands[0].reg),
                      base[0] + index[0] + operand.mem.disp, value))
    shape = [(m, r) for m, r, _, _ in moves[:7]]
    if len(moves) < 7 or [m for m, _ in shape] != ['ldrb', 'strb', 'ldrb', 'strb', 'ldrb', 'strb', 'strb']:
        raise StockInputError('Native mode commit is not the byte rotation')
    (_, r0, older_src, _), (_, w0, older, _), (_, r1, current_src, _), (_, w1, previous, _), \
        (_, r2, pending_src, _), (_, w2, current, _), (_, _, cleared, zero) = moves[:7]
    if not (r0 == w0 and r1 == w1 and r2 == w2 and older_src == previous and older == previous + 1
            and current_src == current and previous == current + 1 and pending_src == cleared
            and cleared == current + 3 and zero is not None and zero[0] == 0):
        raise StockInputError('Native mode commit does not rotate current, previous and pending bytes')
    if current != firmware.fact('ui_mode'):
        raise StockInputError('Native mode commit does not write the located ui_mode')
    proofs = {name: dict(entry=entry, ranges=[[entry, entry + size]],
                         sha256=sha256(firmware.read(entry, size)).hexdigest())}
    modes = firmware.optional_fact('ui_modes')
    numbers = dict(REC_MODE=modes['rec'], PLAY_MODE=modes['play']) if modes else {}
    return dict(MODE_ADDRESS=current, MODE_BYTES=1, PENDING_MODE_ADDRESS=cleared, PENDING_MODE_BYTES=1,
                **numbers), proofs


def _straight_line_constants(firmware, code, index):
    """Registers holding a constant before ``code[index]``, from the instructions of its basic
    block (at most eight): mov, movw/movt, add of an immediate and literal loads."""
    first = index
    while (first and index - first < 8 and code[first].address - code[first-1].address == 4
            and not code[first-1].mnemonic.startswith(('b', 'pop', 'ldm'))):
        first -= 1
    values = {}
    for ins in code[first:index]:
        operands = ins.operands
        if not operands or operands[0].type != 1 or ins.mnemonic.startswith(('str', 'cmp')):
            continue
        target = operands[0].reg
        if ins.mnemonic in ('mov', 'movw') and operands[1].type == 2:
            values[target] = operands[1].imm
        elif ins.mnemonic == 'movt' and target in values:
            values[target] = values[target] & 0xffff | operands[1].imm << 16
        elif (ins.mnemonic == 'add' and len(operands) == 3 and operands[2].type == 2
                and operands[1].reg in values):
            values[target] = values[operands[1].reg] + operands[2].imm
        elif (ins.mnemonic == 'ldr' and operands[1].type == 3 and not operands[1].mem.index
                and ins.reg_name(operands[1].mem.base) == 'pc'):
            values[target] = int.from_bytes(
                firmware.read(ins.address + 8 + operands[1].mem.disp, 4), 'little')
        else:
            values.pop(target, None)
    return values


def shutdown_mode(firmware, corpus, commit, pending):
    """The UI mode of a camera that is powering off, from stock's power-off mode request.

    That routine has three exits, each storing one constant to the pending mode word and
    returning: N, then N - 1, then N + 1 (X70 1.10 0x8fabb0: 14, 13, 15; X20 1.03 0x62f4a0:
    10, 9, 11; X-Q1 1.21 0x697f74: 13, 12, 14). N is the powering-off mode. The mode requests
    precede the pending mode commit in the same unit."""
    start, end, code = commit - 0x10000, commit, []
    while start < end:
        part = list(corpus.instructions(start, end - start))
        code += part
        # The decoder stops at data between functions; resume after that word.
        start = (part[-1].address + 4 if part else start) + 4
    stores = []
    for index, ins in enumerate(code[:-1]):
        if ins.mnemonic != 'str' or ins.operands[-1].type != 3 or ins.operands[-1].shift.value:
            continue
        mem = ins.operands[-1].mem
        values = _straight_line_constants(firmware, code, index)
        value, base = values.get(ins.operands[0].reg), values.get(mem.base)
        offset = values.get(mem.index) if mem.index else 0
        if None not in (value, base, offset) and base + offset + mem.disp == pending:
            stores.append((ins.address, value, code[index+1].mnemonic == 'pop'))
    found = [row for row in zip(stores, stores[1:], stores[2:])
             if row[2][0] - row[0][0] < 0x60 and all(returns for _, _, returns in row)
             and (row[1][1], row[2][1]) == (row[0][1] - 1, row[0][1] + 1)]
    if len(found) != 1:
        raise StockInputError(f'{firmware.firmware_id}: {len(found)} power-off mode requests; expected one')
    (address, mode, _), = found[0][:1]
    size = found[0][2][0] + 8 - address
    return mode, dict(entry=address, ranges=[[address, address + size]],
                      sha256=sha256(firmware.read(address, size)).hexdigest(),
                      stores=[[at, value] for at, value, _ in found[0]], pending=pending, mode=mode)


def aarch64_contract(firmware):
    """AArch64 bodies: the current and pending UI mode words, proven from the mode commit,
    and the REC record of the operation status array.

    The ledger's ui_commit_pending_frame_mode moves previous -> older, current -> previous,
    pending -> current, then clears pending, as the X70's does with words (X-H2S 7.30:
    0x16278b8, current 0x29d48b0, pending 0x29d48bc). The current word must equal the
    located ui_mode. Only MODE, PENDING_MODE, the REC and PLAY mode numbers and the REC
    record are emitted; the other fields have no proof on these bodies, so code that needs them does not compile there.

    The REC record (CREC_INDEX, CREC_ADDRESS) is the only "C_REC" entry of the ledger's
    ui_operation_status_names, which names each ui_current_operation_status halfword: both
    rows must hold the same number of entries (X-H2S 7.30: index 70, as on the X70)."""
    from tools.bringup.locators.corpus import Corpus
    from tools.bringup.locators.state_hints import inspect_pending_mode
    name = 'ui_commit_pending_frame_mode'
    entry = firmware.symbol(name)
    current = firmware.fact('ui_mode')
    try:
        pending, commit = inspect_pending_mode(Corpus(firmware.firmware_id), entry, current,
                                               expected_width=4)
    except ValueError as error:
        raise StockInputError(f'{firmware.firmware_id}: native mode commit: {error}') from error
    if commit['current_mode'] != current:
        raise StockInputError('Native mode commit does not write the located ui_mode')
    proofs = {name: dict(entry=entry, ranges=[[entry, entry + 0x40]],
                         sha256=sha256(firmware.read(entry, 0x40)).hexdigest(),
                         current_mode=current, copies=commit['copies'], inspected=commit['proof'])}
    status = firmware.ledger_row('ui_current_operation_status')
    names = firmware.ledger_row('ui_operation_status_names')
    status_base, names_base = int(status['address'], 0), int(names['address'], 0)
    count = (int(status['end'], 0) - status_base) // 2
    if count <= 0 or int(names['end'], 0) - names_base != 8 * count:
        raise StockInputError('Operation status names do not cover every status entry')
    def name_at(index):
        text = firmware.read(int.from_bytes(firmware.read(names_base + 8 * index, 8), 'little'), 32)
        return text.split(b'\0')[0]
    records = [index for index in range(count) if name_at(index) == b'C_REC']
    if len(records) != 1:
        raise StockInputError('Operation status names have no unique C_REC entry')
    proofs['record_state'] = dict(names=names_base, status=status_base, count=count, index=records[0])
    modes = firmware.fact('ui_modes')
    return dict(MODE_ADDRESS=current, PENDING_MODE_ADDRESS=pending,
                REC_MODE=modes['rec'], PLAY_MODE=modes['play'],
                CREC_ADDRESS=status_base + 2 * records[0], CREC_INDEX=records[0]), proofs
