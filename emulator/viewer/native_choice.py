"""Passive evidence for stock choices accepted through the native menu path."""
from dataclasses import dataclass
from copy import deepcopy
from enum import Enum, IntEnum
from functools import lru_cache
import json
import re
import struct
from typing import NewType

from capstone import CS_GRP_JUMP, CS_OP_IMM, CS_OP_MEM, CS_OP_REG
from capstone.arm import ARM_CC_AL, ARM_INS_POP
from tools import stock_facts
from fujimod.emulator import registers

NativeOwner = NewType('NativeOwner', int)
NativeNode = NewType('NativeNode', int)
NativeSetting = NewType('NativeSetting', int)
NativeChoiceKey = NewType('NativeChoiceKey', int)
NativeInputKey = NewType('NativeInputKey', int)
NativeOptionIndex = NewType('NativeOptionIndex', int)
NativeMenuId = NewType('NativeMenuId', int)
NativeValueAddress = NewType('NativeValueAddress', int)
NativeStoredValue = NewType('NativeStoredValue', int)
NativeInputIndex = NewType('NativeInputIndex', int)
NativeStackPointer = NewType('NativeStackPointer', int)
NativeCore = NewType('NativeCore', int)
NativeInstructionCount = NewType('NativeInstructionCount', int)
NativeFixtureCount = NewType('NativeFixtureCount', int)
NativeTileIndex = NewType('NativeTileIndex', int)
NativeAssignmentKey = NewType('NativeAssignmentKey', int)

UPDATER_FRAME_BYTES = 16
NATIVE_FUNCTIONS = ('menu_cursor_dispatch_event', 'menu_cursor_change_level',
                    'ui_menu_update_input_state', 'ui_input_swap_state')
NATIVE_CALLS = (
    ('menu_cursor_dispatch_event', 'ui_menu_update_input_state'),
    ('menu_cursor_change_level', 'ui_menu_update_input_state'),
    ('ui_menu_update_input_state', 'ui_input_swap_state'),
)
EVIDENCE_NAME = 'native-choice.generated.json'


class NativeMenuClose(IntEnum):
    """Updater events that can close the current cursor level."""
    EXIT = 2
    LEAVE_LEVEL = 0x11


class NativeMenuSurface(Enum):
    MENU = 'menu'
    FN = 'fn'
    Q = 'q'


@dataclass(frozen=True)
class NativeFunctionProof:
    name: str
    address: int
    ranges: tuple[tuple[int, int], ...]

    def document(self):
        return dict(name=self.name, entry=self.address,
                    ranges=[list(row) for row in self.ranges])


@dataclass(frozen=True)
class NativeCallProof:
    caller: str
    callsite: int
    return_site: int
    target: int
    word: int

    def document(self):
        return dict(caller=self.caller, callsite=self.callsite,
                    return_site=self.return_site, target=self.target,
                    instruction=f'{self.word:08x}')


@dataclass(frozen=True)
class NativeChoiceContract:
    firmware_id: str
    firmware_sha256: str
    analysis_snapshot_sha256: str
    functions: dict[str, NativeFunctionProof]
    close_calls: tuple[NativeCallProof, ...]
    swap_calls: tuple[NativeCallProof, ...]
    return_routes: dict[int, str]
    swap_sites: frozenset[int]

    @property
    def updater(self):
        return self.functions['ui_menu_update_input_state']

    @property
    def swap(self):
        return self.functions['ui_input_swap_state']

    @property
    def addresses(self):
        return tuple(sorted({self.updater.address, self.swap.address,
                             *self.return_routes.keys()}))

    def document(self):
        return dict(schema=1, firmware_id=self.firmware_id,
                    firmware_sha256=self.firmware_sha256,
                    analysis_snapshot_sha256=self.analysis_snapshot_sha256,
                    updater_frame_bytes=UPDATER_FRAME_BYTES,
                    functions={name: proof.document()
                               for name, proof in self.functions.items()},
                    close_calls=[row.document() for row in self.close_calls],
                    swap_calls=[row.document() for row in self.swap_calls],
                    return_routes=[dict(return_site=site, route=route)
                                   for site, route in sorted(self.return_routes.items())])


@dataclass(frozen=True)
class NativeStockFallback:
    gate: int
    stock: int
    dispatcher: int
    dispatcher_size: int
    fallback_stack_delta: int
    callsites: frozenset[int]
    region_file: str
    gate_word: int
    stock_push_word: int
    stock_branch_word: int
    dispatcher_prologue_word: int
    entry_runtime_word: int

    def document(self):
        return dict(gate=self.gate, stock=self.stock, dispatcher=self.dispatcher,
                    dispatcher_size=self.dispatcher_size,
                    fallback_stack_delta=self.fallback_stack_delta,
                    callsites=sorted(self.callsites), region_file=self.region_file,
                    gate_branch=f'{self.gate_word:08x}',
                    stock_push=f'{self.stock_push_word:08x}',
                    stock_branch=f'{self.stock_branch_word:08x}',
                    dispatcher_prologue=f'{self.dispatcher_prologue_word:08x}',
                    entry_word=f'{self.entry_runtime_word:08x}')


def _fail(message):
    raise ValueError('Native stock-choice contract: ' + message)


def _word_call_target(word, address):
    """Decode an unconditional ARM ``bl`` target from its checked word."""
    if word >> 24 != 0xeb:
        return None
    immediate = word & 0xffffff
    if immediate & 0x800000:
        immediate -= 0x1000000
    return (address + 8 + (immediate << 2)) & 0xffffffff


def _word_branch_target(word, address):
    """Decode an unconditional ARM ``b`` target, excluding link branches."""
    if word >> 28 != 0xe or word & 0x0e000000 != 0x0a000000 or word & 0x01000000:
        return None
    immediate = word & 0xffffff
    if immediate & 0x800000:
        immediate -= 0x1000000
    return (address + 8 + (immediate << 2)) & 0xffffffff


def _dispatcher_call_stack_deltas(instructions, entry, callsite):
    """Prove the stack delta at one reachable direct call in a linked dispatcher."""
    by_address = {instruction.address: instruction for instruction in instructions}
    if len(by_address) != len(instructions) or entry not in by_address:
        _fail('linked settings dispatcher instructions are ambiguous')
    states = [(entry, 0, None)]
    visited = set()
    deltas = set()
    while states:
        address, delta, fp_offset = states.pop()
        state = address, delta, fp_offset
        if state in visited:
            continue
        visited.add(state)
        if len(visited) > len(instructions) * 32:
            _fail('linked settings dispatcher stack-flow analysis did not converge')
        instruction = by_address.get(address)
        if instruction is None:
            continue
        if address == callsite:
            deltas.add(delta)
        mnemonic = instruction.mnemonic
        operands = instruction.operands
        names = [instruction.reg_name(operand.reg) for operand in operands
                 if operand.type == CS_OP_REG]
        terminal = False
        effect = 0
        next_fp_offset = fp_offset
        next_delta = None
        if instruction.id == ARM_INS_POP and instruction.cc != ARM_CC_AL and 'pc' in names:
            if len(names) != len(operands):
                _fail('linked settings dispatcher has an unsupported stack register list')
            # Taken: this path returns. Untaken: every register, including SP,
            # is unchanged. A compiler may emit this early return before the
            # observer loop, after the stock-fallback call being proved.
            states.append((address + 4, delta, fp_offset))
            continue
        if mnemonic in ('push', 'pop'):
            if len(names) != len(operands):
                _fail('linked settings dispatcher has an unsupported stack register list')
            if instruction.cc != ARM_CC_AL:
                _fail('linked settings dispatcher has an unsupported SP update')
            if mnemonic == 'pop' and 'fp' in names and 'pc' not in names:
                _fail('linked settings dispatcher has an unsupported fp update')
            effect = (1 if mnemonic == 'pop' else -1) * 4 * len(names)
            terminal = mnemonic == 'pop' and 'pc' in names
        elif mnemonic in ('add', 'sub') and len(operands) == 3 \
                and names and names[0] == 'fp' and names[1] == 'sp' \
                and operands[2].type == CS_OP_IMM and instruction.cc == ARM_CC_AL:
            amount = operands[2].imm << operands[2].shift.value
            next_fp_offset = delta + (amount if mnemonic == 'add' else -amount)
        elif mnemonic in ('add', 'sub') and len(operands) == 3 \
                and names and names[0] == 'sp' and names[1] == 'fp' \
                and operands[2].type == CS_OP_IMM and instruction.cc == ARM_CC_AL \
                and fp_offset is not None:
            amount = operands[2].imm << operands[2].shift.value
            next_delta = fp_offset + (amount if mnemonic == 'add' else -amount)
        elif mnemonic in ('add', 'sub') and len(operands) == 3 \
                and names and names[0] == 'sp' and names[1] == 'sp' \
                and operands[2].type == CS_OP_IMM and instruction.cc == ARM_CC_AL:
            amount = operands[2].imm << operands[2].shift.value
            effect = amount if mnemonic == 'add' else -amount
        elif instruction.group(CS_GRP_JUMP) and mnemonic not in ('bl', 'blx', 'bx'):
            pass
        elif mnemonic in ('bl', 'blx'):
            # A returning AAPCS call preserves SP; its PC write is not a return.
            pass
        else:
            try:
                _reads, writes = instruction.regs_access()
            except Exception as error:
                _fail(f'linked settings dispatcher stack effect is unavailable: {error}')
            written = {instruction.reg_name(register) for register in writes}
            if 'sp' in written:
                _fail('linked settings dispatcher has an unsupported SP update')
            if 'fp' in written:
                _fail('linked settings dispatcher has an unsupported fp update')
            terminal = 'pc' in written
        after = delta + effect if next_delta is None else next_delta
        if terminal or mnemonic in ('bx', 'udf'):
            continue
        next_address = address + 4
        is_jump = instruction.group(CS_GRP_JUMP)
        if mnemonic == 'b' and is_jump:
            if operands and operands[0].type == CS_OP_IMM:
                target = operands[0].imm
                if target in by_address:
                    states.append((target, after, next_fp_offset))
            continue
        if is_jump and mnemonic not in ('bl', 'blx', 'bx'):
            if operands and operands[0].type == CS_OP_IMM:
                target = operands[0].imm
                if target in by_address:
                    states.append((target, after, next_fp_offset))
            if next_address in by_address:
                states.append((next_address, after, next_fp_offset))
            continue
        if next_address in by_address:
            states.append((next_address, after, next_fp_offset))
    return deltas


def _evidence_from_corpus(index, image):
    from tools import firmware_registry

    entry = image.entry
    firmware_id = entry['id']
    corpus_dir = firmware_registry.unit_path(entry, 'corpus', 'main')
    try:
        export = json.loads((corpus_dir / 'export.json').read_text())
    except (OSError, json.JSONDecodeError) as error:
        _fail(f'checked main-unit corpus export unavailable: {error}')
    firmware_sha = entry['source']['sha256']
    snapshot_sha = export.get('analysis_snapshot_sha256')
    if (export.get('status') != 'complete' or export.get('firmware_sha256') != firmware_sha
            or not isinstance(snapshot_sha, str)
            or not re.fullmatch(r'[0-9a-f]{64}', snapshot_sha)):
        _fail('main-unit corpus does not match the selected firmware or analysis snapshot')

    functions = {}
    members = {}
    for name in NATIVE_FUNCTIONS:
        rows = index.find(name, firmware=firmware_id, unit='main')
        if len(rows) != 1:
            _fail(f'{name} has {len(rows)} checked main-unit candidates')
        row = rows[0]
        address = row['key']['address']
        feature = index.features(row['id'])
        functions[name] = dict(entry=address, ranges=feature['ranges'])
        members[name] = feature

    calls = {
        caller: _indexed_call_sites(members[caller], functions[callee]['entry'])
        for caller, callee in NATIVE_CALLS
    }
    return dict(schema=1, firmware_id=firmware_id, firmware_sha256=firmware_sha,
                analysis_snapshot_sha256=snapshot_sha, functions=functions, calls=calls)


def _word_sites(ranges):
    sites = []
    for lo, hi in ranges:
        if lo >= hi or (hi - lo) % 4:
            _fail('native function body contains an invalid ARM word range')
        sites.extend(range(lo, hi, 4))
        sites.append(None)
    return sites


def _indexed_call_sites(feature, target):
    sites = _word_sites(feature['ranges'])
    indexed = []
    for token, callee in feature['calls']:
        if not 0 <= token < len(sites) or sites[token] is None:
            _fail('indexed call token escapes its body ranges')
        if callee == target:
            indexed.append(sites[token])
    return sorted(indexed)


def _checked_calls(image, caller, target, indexed_sites):
    """Require the exported callsites and direct-call bytes to agree exactly."""
    calls = []
    for lo, hi in caller.ranges:
        for site in range(lo, hi, 4):
            word, = image.words(site, 1)
            if _word_call_target(word, site) == target:
                calls.append(NativeCallProof(caller.name, site, site + 4, target, word))
    if [call.callsite for call in calls] != indexed_sites:
        _fail(f'{caller.name} graph call edges disagree with direct instruction bytes')
    return tuple(calls)


def _sets_r0_to_two(image, callsite):
    """Check the dispatcher close call's immediate event argument."""
    setup = image.instructions(callsite - 8, 4)
    between = image.instructions(callsite - 4, 4)
    if len(setup) != 1 or len(between) != 1:
        return False
    move = setup[0]
    operands = move.operands
    if (move.mnemonic != 'mov' or len(operands) != 2
            or operands[0].type != CS_OP_REG or move.reg_name(operands[0].reg) != 'r0'
            or operands[1].type != CS_OP_IMM or operands[1].imm != 2):
        return False
    _, writes = between[0].regs_access()
    return all(between[0].reg_name(register) != 'r0' for register in writes)


@lru_cache(maxsize=8)
def resolve_contract(firmware_id):
    """Resolve and byte-check the stock close/swap path for one registered body."""
    from tools.bringup.locators.firmware_image import FirmwareImage

    image = FirmwareImage(firmware_id)
    path = stock_facts.firmware_file(image.entry, EVIDENCE_NAME)
    try:
        evidence = json.loads(path.read_text())
    except (OSError, json.JSONDecodeError) as error:
        _fail(f'checked native-choice evidence unavailable for {firmware_id}: {error}')
    return _contract_from_evidence(image, evidence)


def _contract_from_evidence(image, evidence):
    firmware_id = image.entry['id']
    firmware_sha = image.entry['source']['sha256']
    if not isinstance(evidence, dict):
        _fail('native-choice evidence must be a JSON object')
    snapshot_sha = evidence.get('analysis_snapshot_sha256')
    if (evidence.get('schema') != 1 or evidence.get('firmware_id') != firmware_id
            or evidence.get('firmware_sha256') != firmware_sha
            or not isinstance(snapshot_sha, str)
            or not re.fullmatch(r'[0-9a-f]{64}', snapshot_sha)):
        _fail('native-choice evidence does not match the selected firmware or analysis snapshot')

    functions = {}
    for name in NATIVE_FUNCTIONS:
        row = evidence['functions'][name]
        address = row['entry']
        ranges = tuple(tuple(bounds) for bounds in row['ranges'])
        if not ranges or ranges[0][0] != address or ranges != image.function_ranges(address):
            _fail(f'{name} checked body ranges disagree with the selected firmware image')
        functions[name] = NativeFunctionProof(name, address, ranges)

    dispatch_calls, level_calls, swap_calls = (
        _checked_calls(image, functions[caller], functions[callee].address, evidence['calls'][caller])
        for caller, callee in NATIVE_CALLS
    )
    update = functions['ui_menu_update_input_state'].address
    if len(dispatch_calls) != 2 or len(level_calls) != 1 or not swap_calls:
        _fail('cursor exit, level exit, or accepted-input swap callset is missing or ambiguous')
    cursor_close_calls = [call for call in dispatch_calls if _sets_r0_to_two(image, call.callsite)]
    if len(cursor_close_calls) != 1:
        _fail('cursor exit call does not have one checked event-2 updater callsite')
    frame_word, = image.words(update, 1)
    if frame_word != 0xe92d4818:
        _fail(f'updater frame prologue changed at {update:#x}: {frame_word:08x}')

    routes = {call.return_site: ('cursor' if call in cursor_close_calls else 'open')
              for call in dispatch_calls}
    routes.update({call.return_site: 'level' for call in level_calls})
    if len(routes) != len(dispatch_calls) + len(level_calls):
        _fail('cursor and level updater return sites overlap')
    for call in (*dispatch_calls, *level_calls):
        if image.read(call.callsite, 4) != call.word.to_bytes(4, 'little'):
            _fail(f'updater caller instruction changed at {call.callsite:#x}')
    for call in swap_calls:
        if image.read(call.callsite, 4) != call.word.to_bytes(4, 'little'):
            _fail(f'input swap instruction changed at {call.callsite:#x}')

    return NativeChoiceContract(
        firmware_id, firmware_sha, snapshot_sha, functions,
        (*dispatch_calls, *level_calls), swap_calls, routes,
        frozenset(call.callsite for call in swap_calls))


def _manifest_integer(value, field):
    if type(value) is int:
        result = value
    elif isinstance(value, str):
        try:
            result = int(value, 0)
        except ValueError:
            _fail(f'build word patch has an invalid {field}')
    else:
        _fail(f'build word patch has an invalid {field}')
    if not 0 <= result <= 0xffffffff:
        _fail(f'build word patch {field} is outside the ARM word range')
    return result


def _checked_dispatcher_pool(instructions, dispatcher, size):
    """Admit the literal pool a build places after the dispatcher's returning instruction.

    The dispatcher shares one literal for its observer list. A build at -Os
    emits that word inside the symbol extent, so the extent ends with pool
    words the code loads. Every remaining word must be one of those loads and
    the code must end in a return, so no unchecked code hides in the tail.
    """
    code = 4 * len(instructions)
    if code == size:
        return
    last = instructions[-1]
    returns = ((last.mnemonic == 'pop' and 'pc' in last.op_str)
               or (last.mnemonic == 'bx' and 'lr' in last.op_str)
               or (last.mnemonic == 'mov' and last.op_str.replace(' ', '') == 'pc,lr'))
    if not returns:
        _fail('linked settings dispatcher code ends before its checked extent')
    if (size - code) % 4:
        _fail('linked settings dispatcher literal pool is misaligned')
    loaded = set()
    for instruction in instructions:
        if (instruction.mnemonic != 'ldr' or instruction.cc != ARM_CC_AL
                or len(instruction.operands) != 2):
            continue
        reference = instruction.operands[1]
        if (reference.type != CS_OP_MEM or reference.mem.index != 0
                or instruction.reg_name(reference.mem.base) != 'pc'):
            continue
        target = instruction.address + 8 + reference.mem.disp
        if dispatcher <= target < dispatcher + size and (target - dispatcher) % 4 == 0:
            loaded.add(target - dispatcher)
    if any(offset not in loaded for offset in range(code, size, 4)):
        _fail('linked settings dispatcher has unchecked words after its instructions')


def _checked_stock_fallback(camera, contract, image):
    """Resolve a linked stock trampoline only from its checked build artifacts."""
    manifest = camera.inventory.manifest
    rows = manifest.get('words', [])
    if not isinstance(rows, list):
        _fail('build word patch list is invalid')
    updater_rows = []
    for row in rows:
        if not isinstance(row, dict):
            _fail('build word patch entry is invalid')
        if _manifest_integer(row.get('address'), 'address') == contract.updater.address:
            updater_rows.append(row)
    if not updater_rows:
        return None
    if len(updater_rows) != 1:
        _fail('updater entry has multiple build word patches')
    patch = updater_rows[0]
    if (patch.get('kind') != 'insn' or patch.get('mod') != 'lib-resources/settings'
            or patch.get('name') != 'x70_settings_input_gate'
            or patch.get('symbol') != 'ui_menu_update_input_state'):
        _fail('build word patch changes a critical native-choice instruction at '
              f'{contract.updater.address:#x}; it is not the named settings stock-fallback gate')
    old = _manifest_integer(patch.get('old'), 'old word')
    new = _manifest_integer(patch.get('new'), 'new word')
    stock_old, = image.words(contract.updater.address, 1)
    if old != stock_old or old != 0xe92d4818:
        _fail('settings stock-fallback gate does not replace the checked updater prologue')

    reference = manifest.get('menu_manifest')
    if not isinstance(reference, dict) or not isinstance(reference.get('file'), str):
        _fail('linked settings stock-fallback menu manifest is missing')
    try:
        menu_bytes = camera.inventory.path(reference['file']).read_bytes()
        menu = json.loads(menu_bytes)
    except (OSError, ValueError, json.JSONDecodeError, AttributeError) as error:
        _fail(f'linked settings stock-fallback menu manifest is unavailable: {error}')
    if (menu != getattr(camera.inventory, 'menu_manifest', None)
            or menu.get('firmware_id') != contract.firmware_id
            or menu.get('firmware_sha256') != contract.firmware_sha256):
        _fail('linked settings stock-fallback menu manifest differs from the checked build')

    region_rows = [row for row in manifest.get('regions', [])
                   if isinstance(row, dict) and row.get('file')]
    artifact_rows = [row for row in menu.get('artifacts', [])
                     if isinstance(row, dict) and row.get('file')]
    symbols = menu.get('symbols')
    if not isinstance(symbols, dict):
        _fail('linked settings stock-fallback symbols are missing')
    required_symbols = ('x70_settings_input_gate', 'x70_settings_input_stock',
                        'x70_settings_input_dispatch')
    if any(not isinstance(symbols.get(name), dict) for name in required_symbols):
        _fail('linked settings stock-fallback symbol set is incomplete')
    symbol_values = {}
    for name in required_symbols:
        symbol = symbols[name]
        symbol_values[name] = (
            _manifest_integer(symbol.get('address'), f'{name} address'),
            symbol.get('size'))
        if type(symbol_values[name][1]) is not int or symbol_values[name][1] < 0:
            _fail(f'linked settings stock-fallback {name} size is invalid')
    gate, gate_size = symbol_values['x70_settings_input_gate']
    stock, stock_size = symbol_values['x70_settings_input_stock']
    dispatcher, dispatcher_size = symbol_values['x70_settings_input_dispatch']
    if (gate_size != 12 or stock != gate + 4 or stock_size != 0
            or dispatcher_size < 8 or dispatcher_size % 4):
        _fail('linked settings stock-fallback symbol extents are unsupported')
    if _word_branch_target(new, contract.updater.address) != gate:
        _fail('updater entry patch does not branch to the named settings gate')

    region_matches = []
    for row in region_rows:
        if type(row.get('size')) is not int:
            continue
        row_base = _manifest_integer(row.get('address'), 'region address')
        if all(row_base <= address and address + size <= row_base + row['size']
               for address, size in ((symbol_values[name][0],
                                      8 if name == 'x70_settings_input_stock'
                                      else symbol_values[name][1])
                                     for name in required_symbols)):
            region_matches.append(row)
    if len(region_matches) != 1:
        _fail('linked settings stock-fallback region artifact is ambiguous')
    region = region_matches[0]
    artifacts = [row for row in artifact_rows if row['file'] == region['file']]
    if len(artifacts) != 1:
        _fail('linked settings stock-fallback region declaration is ambiguous')
    artifact = artifacts[0]
    try:
        region_bytes = camera.inventory.path(region['file']).read_bytes()
    except (OSError, ValueError, AttributeError) as error:
        _fail(f'linked settings stock-fallback region is unavailable: {error}')
    if (type(region.get('size')) is not int
            or len(region_bytes) != region['size']
            or len(region_bytes) != artifact.get('size')):
        _fail('linked settings stock-fallback region bytes do not match both manifests')
    base = _manifest_integer(region.get('address'), 'region address')
    text_sections = [section for section in region.get('sections', [])
                     if isinstance(section, dict) and section.get('name') == '.text']
    if len(text_sections) != 1:
        _fail('linked settings stock-fallback executable region is ambiguous')
    text = text_sections[0]
    if (type(text.get('offset')) is not int or type(text.get('size')) is not int
            or text['size'] < 0):
        _fail('linked settings stock-fallback executable region bounds are invalid')
    text_start, text_end = base + text['offset'], base + text['offset'] + text['size']

    windows = ((gate, gate_size, 'gate'), (stock, gate + gate_size - stock, 'stock'),
               (dispatcher, dispatcher_size, 'dispatcher'))
    for row in rows:
        address = _manifest_integer(row.get('address'), 'address')
        if any(address < start + size and address + 4 > start
               for start, size, _name in windows):
            _fail(f'build word patch changes linked settings fallback code at {address:#x}')
    memory = menu.get('memory')
    if not isinstance(memory, list):
        _fail('linked settings stock-fallback memory map is missing')
    static_windows = {}
    for address, size, name in windows:
        if (address < text_start or address + size > text_end
                or address < base or address + size > base + len(region_bytes)):
            _fail(f'linked settings stock-fallback {name} escapes checked executable bytes')
        mapped = False
        for span in memory:
            if (isinstance(span, dict) and span.get('file') == region['file']
                    and type(span.get('address')) is int and type(span.get('offset')) is int
                    and type(span.get('size')) is int
                    and span['address'] <= address and address + size <= span['address'] + span['size']
                    and span['offset'] + address - span['address'] == address - base):
                mapped = True
                break
        if not mapped:
            _fail(f'linked settings stock-fallback {name} is not mapped to its artifact bytes')
        expected = region_bytes[address - base:address - base + size]
        if len(expected) != size:
            _fail(f'linked settings stock-fallback {name} bytes are truncated')
        try:
            actual = camera.board.read_memory(address, size, 0)
        except (ValueError, RuntimeError) as error:
            _fail(f'runtime linked settings {name} bytes are unavailable: {error}')
        if actual != expected:
            _fail(f'runtime linked settings {name} bytes differ from the checked region')
        static_windows[name] = expected

    try:
        entry_runtime = camera.board.read_memory(contract.updater.address, 4, 0)
    except (ValueError, RuntimeError) as error:
        _fail(f'runtime updater entry bytes are unavailable: {error}')
    if entry_runtime != new.to_bytes(4, 'little'):
        _fail('runtime updater entry does not contain the declared settings gate branch')

    gate_word, = struct.unpack('<I', static_windows['gate'][:4])
    stock_push, stock_branch = struct.unpack('<II', static_windows['stock'])
    if _word_branch_target(gate_word, gate) != dispatcher:
        _fail('linked settings gate does not branch to its named dispatcher')
    if stock_push != 0xe92d4818 or _word_branch_target(stock_branch, stock + 4) != contract.updater.address + 4:
        _fail('linked settings stock trampoline does not preserve the checked updater frame')

    dispatch_bytes = static_windows['dispatcher']
    instructions = list(image.decoder.disasm(dispatch_bytes, dispatcher))
    if (not instructions or instructions[0].address != dispatcher
            or instructions[0].mnemonic != 'push' or len(instructions[0].operands) < 1
            or any(instruction.address != dispatcher + index * 4
                   for index, instruction in enumerate(instructions))
            or 4 * len(instructions) > dispatcher_size):
        _fail('linked settings dispatcher has no checked entry frame push')
    _checked_dispatcher_pool(instructions, dispatcher, dispatcher_size)
    registers_in_frame = []
    for operand in instructions[0].operands:
        if operand.type != CS_OP_REG:
            _fail('linked settings dispatcher frame push has an unsupported operand')
        registers_in_frame.append(instructions[0].reg_name(operand.reg))
    if (len(set(registers_in_frame)) != len(registers_in_frame)
            or 'lr' not in registers_in_frame or 'sp' in registers_in_frame
            or 'pc' in registers_in_frame):
        _fail('linked settings dispatcher frame push is invalid')
    raw_calls = []
    for offset in range(0, 4 * len(instructions), 4):
        word = int.from_bytes(dispatch_bytes[offset:offset + 4], 'little')
        if _word_call_target(word, dispatcher + offset) == stock:
            raw_calls.append(dispatcher + offset)
    decoded_calls = [ins.address for ins in instructions
                     if ins.mnemonic == 'bl'
                     and _word_call_target(int.from_bytes(ins.bytes, 'little'), ins.address) == stock]
    if not raw_calls or set(raw_calls) != set(decoded_calls):
        _fail('linked settings dispatcher stock-fallback callsites are missing or ambiguous')
    fallback_deltas = set()
    for callsite in raw_calls:
        deltas = _dispatcher_call_stack_deltas(instructions, dispatcher, callsite)
        if len(deltas) != 1:
            _fail('linked settings dispatcher fallback call has an ambiguous stack delta')
        fallback_deltas.update(deltas)
    if len(fallback_deltas) != 1:
        _fail('linked settings dispatcher fallback callsites disagree on their stack delta')
    fallback_stack_delta, = fallback_deltas

    return NativeStockFallback(
        gate, stock, dispatcher, dispatcher_size, fallback_stack_delta,
        frozenset(raw_calls), region['file'], gate_word,
        stock_push, stock_branch, int.from_bytes(instructions[0].bytes, 'little'),
        int.from_bytes(entry_runtime, 'little'))


def _checked_runtime_patches(camera, contract, image, *, allowed_critical_sites=()):
    manifest = camera.inventory.manifest
    if (manifest.get('target') != contract.firmware_id
            or manifest.get('firmware_sha256') != contract.firmware_sha256):
        _fail('build manifest firmware differs from the checked observer contract')
    rows = manifest.get('words', [])
    if not isinstance(rows, list):
        _fail('build word patch list is invalid')

    ranges = {
        name: proof.ranges for name, proof in contract.functions.items()
    }
    critical_sites = {
        contract.updater.address,
        *(call.callsite for call in contract.close_calls),
        *(call.callsite for call in contract.swap_calls),
    }
    seen = set()
    per_function = {name: [] for name in contract.functions}
    for row in rows:
        if not isinstance(row, dict):
            _fail('build word patch entry is invalid')
        address = _manifest_integer(row.get('address'), 'address')
        old = _manifest_integer(row.get('old'), 'old word')
        new = _manifest_integer(row.get('new'), 'new word')
        if address % 4:
            _fail(f'build word patch address is unaligned at {address:#x}')
        if address in seen:
            _fail(f'build word patches overlap or conflict at {address:#x}')
        seen.add(address)

        containing = []
        overlaps = []
        for name, body_ranges in ranges.items():
            for lo, hi in body_ranges:
                if address < hi and address + 4 > lo:
                    overlaps.append((name, lo, hi))
                    if lo <= address and address + 4 <= hi:
                        containing.append(name)
        if any(not (lo <= address and address + 4 <= hi)
               for _, lo, hi in overlaps):
            _fail(f'build word patch crosses a checked body boundary at {address:#x}')
        if not containing:
            if overlaps:
                _fail(f'build word patch crosses a checked body boundary at {address:#x}')
            continue
        if address in critical_sites and address not in allowed_critical_sites:
            _fail(f'build word patch changes a critical native-choice instruction at {address:#x}')

        expected_old = image.read(address, 4)
        if expected_old != old.to_bytes(4, 'little'):
            _fail(f'build word patch old value differs from stock at {address:#x}')
        patch = dict(row, address=address, old=old, new=new)
        for name in set(containing):
            per_function[name].append(patch)

    for patches in per_function.values():
        patches.sort(key=lambda patch: patch['address'])
    return per_function


@dataclass(frozen=True)
class NativeQTile:
    index: NativeTileIndex
    assignment: NativeAssignmentKey
    child: NativeNode


@dataclass
class _PendingChoice:
    return_site: int
    stack_pointer: int
    input_index: int
    owner: int
    option: int
    key: int
    node: int
    setting: int
    event: int
    kind: int
    argument: int
    input_arguments: tuple[int, int, int, int]
    surface: NativeMenuSurface
    value_address: int
    value: int
    entry_instructions: int
    fixture_count: int
    input_edge: object
    fixture_context: object
    q_tile: NativeQTile | None
    expected_swap_frame: int | None = None
    dispatcher_entry_sp: int | None = None
    dispatcher_instructions: int | None = None
    expected_fallback_sp: int | None = None
    fallback_callsite: int | None = None
    fallback_entry_sp: int | None = None
    fallback_instructions: int | None = None
    fallback_invalid: bool = False
    swap_callsite: int | None = None
    swap_stack_pointer: int | None = None
    swap_instructions: int | None = None


def _ok_control(camera):
    """The physical control whose stock key is the OK/MENU key (EXE_M) on this body."""
    from fujimod.emulator.catalog import resolve_firmware
    from tools.raw_exposure.remote import control_for_key
    return control_for_key(resolve_firmware(camera.catalog.firmware_id), 'EXE_M')


class NativeChoiceObserver:
    """Record a native choice only after stock accepts and returns from its close."""

    def __init__(self, camera):
        self.camera = camera
        self.contract = resolve_contract(camera.catalog.firmware_id)
        from tools.bringup.locators.firmware_image import FirmwareImage
        self.linked_fallback = _checked_stock_fallback(
            camera, self.contract, FirmwareImage(self.contract.firmware_id))
        self.runtime_proof = self._verify_runtime_bytes()
        self.pending: dict[tuple[int, int], _PendingChoice] = {}

    @property
    def addresses(self):
        extra = (() if self.linked_fallback is None else
                 (self.linked_fallback.dispatcher, self.linked_fallback.stock))
        return (self.contract.updater.address, self.contract.swap.address,
                *self.contract.return_routes, *extra)

    def _verify_runtime_bytes(self):
        camera = self.camera
        if camera.catalog.firmware_id != self.contract.firmware_id:
            _fail('camera catalog firmware differs from the checked observer contract')
        from tools.bringup.locators.firmware_image import FirmwareImage
        image = FirmwareImage(self.contract.firmware_id)
        allowed_critical_sites = (() if self.linked_fallback is None else
                                  (self.contract.updater.address,))
        patches = _checked_runtime_patches(camera, self.contract, image,
                                           allowed_critical_sites=allowed_critical_sites)
        runtime_functions = {}
        for function in self.contract.functions.values():
            for lo, hi in function.ranges:
                expected = bytearray(image.read(lo, hi - lo))
                for patch in patches[function.name]:
                    address = patch['address']
                    if lo <= address and address + 4 <= hi:
                        offset = address - lo
                        expected[offset:offset + 4] = patch['new'].to_bytes(4, 'little')
                try:
                    actual = camera.board.read_memory(lo, hi - lo, 0)
                except (ValueError, RuntimeError) as error:
                    _fail(f'runtime code bytes unavailable for {function.name}: {error}')
                if actual != expected:
                    offset = next((index for index, pair in enumerate(zip(actual, expected))
                                   if pair[0] != pair[1]), min(len(actual), len(expected)))
                    _fail(f'runtime code differs from checked {function.name} body at {lo + offset:#x}')
            runtime_functions[function.name] = dict(
                patches=patches[function.name])
        linked_runtime = None
        if self.linked_fallback is not None:
            linked_runtime = self.linked_fallback.document()
        return dict(schema=1, firmware_id=self.contract.firmware_id,
                    firmware_sha256=self.contract.firmware_sha256,
                    functions=runtime_functions, stock_fallback=linked_runtime)

    def hit(self, cpu, core, address):
        if address == self.contract.updater.address:
            self._enter(cpu, core)
        elif (self.linked_fallback is not None
              and address == self.linked_fallback.dispatcher):
            self._dispatcher_enter(cpu, core)
        elif self.linked_fallback is not None and address == self.linked_fallback.stock:
            self._fallback(cpu, core)
        elif address == self.contract.swap.address:
            self._swap(cpu, core)
        elif address in self.contract.return_routes:
            self._return(cpu, core, address)

    def _enter(self, cpu, core):
        camera = self.camera
        if (not camera.guide._recording or not camera._input_scope
                or camera.input_index is None):
            return
        edge = camera.guide.report['inputs'][camera.input_index]
        if edge['fixture'] or not edge['pressed']:
            return
        event = cpu.reg_read(registers.R0)
        argument = cpu.reg_read(registers.R1)
        kind = cpu.reg_read(registers.R2)
        key = cpu.reg_read(registers.R3)
        return_site = cpu.reg_read(registers.LR)
        route = self.contract.return_routes.get(return_site)
        if not ((route == 'cursor' and event == NativeMenuClose.EXIT)
                or (route == 'level' and event == NativeMenuClose.LEAVE_LEVEL)):
            return
        menu = camera._native_input_menu
        selected = menu.get('selected_item')
        if not selected:
            return
        from tools.walkthroughs.native_settings import option
        q_tile = None
        if menu['menu_id'] == camera.catalog.grid['menu_code']:
            row = camera.inventory.native_by_node.get(selected['child_pointer'])
            if (not row or row['surface_name'] != NativeMenuSurface.Q.value
                    or (row['parent'] and row['parent'] != menu['pointer'])
                    or route != 'cursor' or event != NativeMenuClose.EXIT
                    or argument != menu['menu_id'] or key != menu['setting_id']):
                return
            surface = NativeMenuSurface.Q
            index = option(row, camera.word(row['value_address']), persisted=True)
            choice = row['keys'][index]
            q_tile = NativeQTile(NativeTileIndex(selected['index']),
                                 NativeAssignmentKey(selected['value']), NativeNode(row['node']))
        else:
            row = camera.inventory.native_by_node.get(menu['pointer'])
            if not row or key != row['setting'] or edge['name'] != _ok_control(camera):
                return
            try:
                surface = NativeMenuSurface(row['surface_name'])
            except ValueError:
                return
            expected_route = {NativeMenuSurface.MENU: 'level',
                              NativeMenuSurface.FN: 'cursor'}.get(surface)
            # X70 Drive selectors (cursor IDs 0x80/0x81) accept MENU/OK by
            # closing the cursor itself, rather than leaving a popup level.
            # The same updater must still return after the accepted swap.
            if (surface == NativeMenuSurface.MENU and camera.catalog.firmware_id == 'x70-110'
                    and menu['menu_id'] in (0x80, 0x81)):
                if argument != menu['menu_id']:
                    return
                expected_route = 'cursor'
            if route != expected_route:
                return
            choice = selected['value']
            index = option(row, choice)

        owner = row['canonical']
        if owner not in camera.inventory.items:
            return
        stack_pointer = cpu.reg_read(registers.SP)
        pending = _PendingChoice(
            return_site, stack_pointer, camera.input_index, owner, index, choice,
            row['node'], row['setting'], event, kind, argument,
            (event, argument, kind, key), surface,
            row['value_address'], row['values'][index], camera.board.instructions,
            len(camera.guide.report['fixtures']), deepcopy(edge),
            deepcopy(camera.guide.report['fixtures']), q_tile,
            expected_swap_frame=(stack_pointer if self.linked_fallback is None else None))
        self.pending[NativeCore(core), NativeStackPointer(stack_pointer)] = pending

    def _context_matches(self, pending):
        camera = self.camera
        inputs = camera.guide.report['inputs']
        return (pending.input_index == camera.input_index
                and 0 <= pending.input_index < len(inputs)
                and camera.guide._recording and camera._input_scope
                and pending.fixture_count == len(camera.guide.report['fixtures'])
                and pending.input_edge == inputs[pending.input_index]
                and pending.fixture_context == camera.guide.report['fixtures'])

    def _dispatcher_enter(self, cpu, core):
        if self.linked_fallback is None:
            return
        stack_pointer = cpu.reg_read(registers.SP)
        pending = self.pending.get((NativeCore(core), NativeStackPointer(stack_pointer)))
        if pending is None:
            return
        arguments = (cpu.reg_read(registers.R0), cpu.reg_read(registers.R1),
                     cpu.reg_read(registers.R2), cpu.reg_read(registers.R3))
        expected = pending.input_arguments
        if (cpu.reg_read(registers.LR) != pending.return_site
                or arguments != expected or not self._context_matches(pending)):
            pending.fallback_invalid = True
            return
        pending.dispatcher_entry_sp = stack_pointer
        pending.dispatcher_instructions = self.camera.board.instructions
        pending.expected_fallback_sp = (
            stack_pointer + self.linked_fallback.fallback_stack_delta)

    def _fallback(self, cpu, core):
        fallback = self.linked_fallback
        if fallback is None:
            return
        trampoline_sp = cpu.reg_read(registers.SP)
        candidates = [pending for (pending_core, _stack_pointer), pending in self.pending.items()
                      if pending_core == NativeCore(core)
                      and pending.expected_fallback_sp == trampoline_sp]
        if len(candidates) != 1:
            return
        pending, = candidates
        callsite = cpu.reg_read(registers.LR) - 4
        arguments = (cpu.reg_read(registers.R0), cpu.reg_read(registers.R1),
                     cpu.reg_read(registers.R2), cpu.reg_read(registers.R3))
        expected = pending.input_arguments
        if (pending.fallback_invalid or pending.dispatcher_entry_sp is None
                or callsite not in fallback.callsites
                or arguments != expected
                or not self._context_matches(pending)):
            pending.fallback_invalid = True
            return
        pending.fallback_callsite = callsite
        pending.fallback_entry_sp = trampoline_sp
        pending.fallback_instructions = self.camera.board.instructions
        pending.expected_swap_frame = trampoline_sp

    def _swap(self, cpu, core):
        if cpu.reg_read(registers.R0) != 0:
            return
        swap_sp = cpu.reg_read(registers.SP)
        frame_sp = swap_sp + UPDATER_FRAME_BYTES
        candidates = [pending for (pending_core, _stack_pointer), pending in self.pending.items()
                      if pending_core == NativeCore(core)
                      and pending.expected_swap_frame == frame_sp]
        if len(candidates) != 1:
            return
        pending, = candidates
        if pending.fallback_invalid or not self._context_matches(pending):
            pending.fallback_invalid = True
            return
        callsite = cpu.reg_read(registers.LR) - 4
        if callsite not in self.contract.swap_sites:
            return
        pending.swap_callsite = callsite
        pending.swap_stack_pointer = swap_sp
        pending.swap_instructions = self.camera.board.instructions

    def _return(self, cpu, core, return_site):
        camera = self.camera
        stack_pointer = cpu.reg_read(registers.SP)
        pending = self.pending.pop((NativeCore(core), NativeStackPointer(stack_pointer)), None)
        if (pending is None or pending.return_site != return_site
                or pending.fallback_invalid
                or pending.swap_callsite is None or pending.input_index != camera.input_index
                or not self._context_matches(pending)
                or (self.linked_fallback is not None and
                    (pending.fallback_callsite is None or pending.fallback_entry_sp is None))):
            return
        canonical = camera.inventory.items.get(pending.owner)
        if canonical is None:
            return
        evidence = dict(
            item=canonical['identity'], option=NativeOptionIndex(pending.option),
            input_index=NativeInputIndex(pending.input_index),
            instructions=camera.board.instructions, fixture_count=pending.fixture_count,
            native_node=NativeNode(pending.node), native_setting=NativeSetting(pending.setting),
            native_key=NativeChoiceKey(pending.key), native_callback=self.contract.updater.address,
            native_input_event=pending.event, native_input_kind=pending.kind,
            native_menu_id=NativeMenuId(pending.argument), native_surface=pending.surface.value,
            native_value_address=NativeValueAddress(pending.value_address),
            native_value=NativeStoredValue(pending.value),
            native_entry_instructions=pending.entry_instructions,
            native_return=return_site, native_close_callsite=return_site - 4,
            native_swap_callback=self.contract.swap.address,
            native_swap_callsite=pending.swap_callsite,
            native_swap_instructions=pending.swap_instructions,
            native_swap_argument=0, native_sp=NativeStackPointer(pending.stack_pointer),
            native_swap_sp=NativeStackPointer(pending.swap_stack_pointer),
            native_core=NativeCore(core), native_contract=self.contract.document(),
            native_runtime=deepcopy(self.runtime_proof))
        if pending.fallback_callsite is not None:
            evidence['native_stock_fallback'] = dict(
                callsite=pending.fallback_callsite,
                entry_instructions=pending.fallback_instructions,
                trampoline_entry_sp=NativeStackPointer(pending.fallback_entry_sp),
                dispatcher_entry_instructions=pending.dispatcher_instructions,
                dispatcher_entry_sp=NativeStackPointer(pending.dispatcher_entry_sp),
                fallback_stack_delta=self.linked_fallback.fallback_stack_delta,
                stock_frame_sp=NativeStackPointer(
                    pending.fallback_entry_sp - UPDATER_FRAME_BYTES))
        evidence['native_input_key'] = NativeInputKey(pending.input_arguments[3])
        if pending.q_tile is not None:
            evidence.update(native_q_tile=pending.q_tile.index,
                            native_q_assignment=pending.q_tile.assignment,
                            native_q_child=pending.q_tile.child)
        camera._option_candidates.append(evidence)


def main(argv=None):
    """Refresh or check the stock call evidence against a prepared corpus."""
    import argparse
    from pathlib import Path

    from tools import corpus
    from tools.bringup.locators.firmware_image import FirmwareImage

    parser = argparse.ArgumentParser(description=main.__doc__)
    parser.add_argument('firmware', nargs='+', help='registered firmware IDs to refresh')
    parser.add_argument('--index', type=Path, default=corpus.INDEX, help='prepared family index')
    parser.add_argument('--check', action='store_true', help='verify checked-in evidence against the index')
    args = parser.parse_args(argv)
    index = corpus.open_index(args.index)
    for firmware in args.firmware:
        image = FirmwareImage(firmware)
        evidence = _evidence_from_corpus(index, image)
        _contract_from_evidence(image, evidence)
        path = stock_facts.firmware_file(image.entry, EVIDENCE_NAME)
        contents = json.dumps(evidence, indent=2) + '\n'
        if args.check:
            if path.read_text() != contents:
                _fail(f'{firmware} checked-in evidence differs from the prepared corpus')
        else:
            path.write_text(contents)


if __name__ == '__main__':
    main()
