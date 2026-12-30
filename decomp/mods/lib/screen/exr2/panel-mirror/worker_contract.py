"""Build-time HDMI worker contract candidate; no emulation or runtime census.

The fixed-channel collision census is a separate, pinned static audit. This
module verifies the descriptor, ordinary function maps, complete selected
bodies, and the table/interface facts required by the fixed worker contract.
It does not claim that opaque runtime function pointers were exhaustively
enumerated.
"""
import json
from hashlib import sha256
from pathlib import Path
import re

from capstone import CS_GRP_CALL
from decomp.tools import mod_symbols
from tools import firmware_registry as registry
from tools import stock_facts
from tools.bringup.locators.firmware_image import FirmwareImage


REPO_ROOT = Path(__file__).resolve().parents[6]


SYMBOLS = (
    'dispatch_create_task',
    'dispatch_startup_create_task',
    'dispatch_initialize_interfaces',
)

# These are raw SHA-256 pins across each full functions.tsv body range. Keep
# firmware identity tied to the selected image hash as well as its ID.
FIRMWARE_PINS = {
    'x70-110': {
        'firmware_sha256': '7dd5b358a66f38d1fc7dad899a77d35fe4e6ed0edd0ed1d04fbca512d5dc8fd6',
        'functions': {
            'dispatch_create_task': (0x009c3b74, 716, 'fd604259633e2dda3f7c9e7325e131b7ab418f8a8eeaa2891a6a8f91c51bbe6d'),
            'dispatch_startup_create_task': (0x009c65d4, 428, '9a97ce618d5104d1453c57f79c492ffd6ba7a4d5857564fb613a3afca56adfc5'),
            'dispatch_initialize_interfaces': (0x009c377c, 348, '728686205d949cb8ea3d5207b1746509f70c6c085caf9c21277b583527919553'),
        },
        'channel_table': (0x00af479c, 400, 'b861ff8e8654548f026b7195c57198934e3968ae3995c9264aa45d3f8f2d6f2d'),
        'interface_slots': 0x00cc74c0,
    },
    'xe2-411': {
        'firmware_sha256': 'd324e1475dd99d5ebace3bf689262df671829adb32262ba13cd9b0743ca99bb7',
        'functions': {
            'dispatch_create_task': (0x009d1b44, 716, '2e99da86f4dcd51681704c693c8111935139bb06a74d613916fc09bbd15fe89a'),
            'dispatch_startup_create_task': (0x009d45a4, 428, '72187c32dedeeb4e35f52ef91d65364f6660d3ef3239c16f218121966bb9e0f6'),
            'dispatch_initialize_interfaces': (0x009d174c, 348, '5678dd1f0f145d4f3e5d7e38ebc6f3e5e30ccd2775038c906ed36d50b1af9e94'),
        },
        'channel_table': (0x00b14398, 400, 'b861ff8e8654548f026b7195c57198934e3968ae3995c9264aa45d3f8f2d6f2d'),
        'interface_slots': 0x00cde880,
    },
    'xe2s-111': {
        'firmware_sha256': 'a34859b8e7ad2b915bcb77b337ddca4799cc29141a57de88909ee5746c62d424',
        'functions': {
            'dispatch_create_task': (0x009d1b44, 716, 'ea458bed998e72ea981261438ace42286f36262c0a080504f1886480a2300c29'),
            'dispatch_startup_create_task': (0x009d45a4, 428, '5ed161e40617d87e34cb418d15782e06d0276a22a430c01f506803145945b3de'),
            'dispatch_initialize_interfaces': (0x009d174c, 348, 'cc86076378466014ad225ca66dbb709d80ba0a81cf2bd181b94a4dcd2d405733'),
        },
        'channel_table': (0x00b140f8, 400, 'b861ff8e8654548f026b7195c57198934e3968ae3995c9264aa45d3f8f2d6f2d'),
        'interface_slots': 0x00ce7580,
    },
}

# The independent fixed-caller census is acknowledged, not regenerated here.
# The receipt hash binds its corrected evidence; its scope notes that unindexed
# opaque runtime function pointers remain outside the census claim.
CALLER_CENSUS_RECEIPT_SHA256 = 'cfd8cc4f0c67c3884e13dcc8ab9627bf8e5d397fc3d2c9c59ceb2b86cf5eb647'
CALLER_CENSUS_LIMIT = (
    'Separately audited selected-corpus direct callers and indexed references; '
    'opaque runtime function pointers are not exhaustively proven absent.'
)

MAPPING_GRADES = ('identical', 'same-code')

CHANNEL_ID = 99
CHANNEL_INDEX = CHANNEL_ID - 1
CHANNEL_TABLE_ENTRY_SIZE = 4
CHANNEL_INTERFACE_ID = 1
PRIMARY_CORE_IMAGE_ROOT = 0x00040000
SECONDARY_CORE_IMAGE_ROOT = 0x000d0000
STARTUP_MINIMUM = 0x70

FIELD_LAYOUT = (
    ('channel', 0x00, 'int'),
    ('name', 0x04, 'const char *'),
    ('priority', 0x08, 'int'),
    ('stack_size', 0x0c, 'int'),
    ('entry', 0x10, 'void (*)(void)'),
    ('argument', 0x14, 'void *'),
    ('reserved18', 0x18, 'unsigned int'),
)


def _digest(data):
    return sha256(data).hexdigest()


def _collapse(text):
    return re.sub(r'\s+', ' ', text).strip()


def _without_comments(text):
    text = re.sub(r'/\*.*?\*/', '', text, flags=re.S)
    return re.sub(r'//[^\n]*', '', text)


LOADTEST_TASK_CONFIGURATION_DECLARATIONS = (
    'int channel',
    'const char *name',
    'int priority, stack_size',
    'void (*entry)(void)',
    'void *argument',
    'unsigned int reserved18',
)

STOCK_TASK_SOURCE_ROLES = (
    'int interface_id = dispatch_channel_interface_ids[(unsigned short)configuration->channel - 1];',
    'methods = (struct dispatch_task_methods *)dispatch_interfaces[interface_id - 1];',
    'if (task < 0x70) result = -34;',
    '} while (task != 0x6f);',
)

STOCK_INITIALIZATION_SOURCE_ROLES = (
    'dispatch_interfaces[0] = dispatch_primary_core_image.interface;',
    'dispatch_interfaces[1] = dispatch_secondary_core_image.interface;',
)


def validate_descriptor_source(follow_text):
    """Check the seven A32 descriptor words and the actual follow_boot value."""
    follow = _without_comments(follow_text)
    task = re.search(
        r'const\s+struct\s+loadtest_task_configuration\s+task\s*=\s*\{(.*?)\}\s*;',
        follow, flags=re.S)
    if task is None:
        raise ValueError('hdmi_rec_follow_boot task descriptor is missing')
    values = tuple(_collapse(value) for value in task.group(1).split(','))
    expected_values = ('99', '"hdmi_follow"', '8', '0x1000',
                       'hdmi_rec_follow_task', '0', '0')
    if values != expected_values:
        raise ValueError('hdmi_rec_follow_boot descriptor values changed')
    # lib/lifetime's x70_task_create submits it through dispatch_create_task
    # and deletes the task at teardown.
    calls = re.findall(r'\bx70_task_create\s*\(\s*&\s*follow_task\s*,\s*&\s*task\s*\)', follow)
    if len(calls) != 1:
        raise ValueError('hdmi_rec_follow_boot must submit this descriptor once')
    return {
        'size': 0x1c,
        'fields': [dict(name=name, offset=offset, type=kind)
                   for name, offset, kind in FIELD_LAYOUT],
        'descriptor': {
            'channel': CHANNEL_ID,
            'name': 'hdmi_follow',
            'priority': 8,
            'stack_size': 0x1000,
            'entry': 'hdmi_rec_follow_task',
            'argument': 0,
            'reserved18': 0,
        },
        'submit_calls': 1,
    }


def _ordinary_map(firmware_id):
    entry = registry.load(firmware_id)
    path = mod_symbols.ledger_map(entry)
    try:
        rows, _ = mod_symbols.load_map(path, entry, units=['main'])
    except (OSError, ValueError, KeyError) as error:
        raise ValueError('Verified ordinary symbol map is unavailable: ' + str(error)) from error
    if stock_facts.selected() is not None:
        return rows, {'path': path.relative_to(REPO_ROOT).as_posix(), 'sha256': _digest(path.read_bytes())}
    sidecar = path.with_suffix('.json')
    metadata = json.loads(sidecar.read_text())
    return rows, {
        'path': path.relative_to(REPO_ROOT).as_posix(),
        'sha256': _digest(path.read_bytes()),
        'sidecar_path': sidecar.relative_to(REPO_ROOT).as_posix(),
        'sidecar_sha256': _digest(sidecar.read_bytes()),
        'metadata_schema': metadata['schema'],
    }


def _checked_mapping(firmware_id, symbol, row, source_address):
    source_address_pin, source_size, source_hash = FIRMWARE_PINS['x70-110']['functions'][symbol]
    expected_address, expected_size, expected_hash = FIRMWARE_PINS[firmware_id]['functions'][symbol]
    expected_source_ranges = [[source_address_pin, source_address_pin + source_size]]
    expected_target_ranges = [[expected_address, expected_address + expected_size]]
    try:
        source_map_address = int(row['x70_address'], 0)
        target_map_address = int(row['other_address'], 0)
        source_ranges = json.loads(row['x70_ranges'])
        target_ranges = json.loads(row['other_ranges'])
    except (KeyError, TypeError, ValueError) as error:
        raise ValueError(symbol + ' ordinary map row is incomplete') from error
    if source_address != source_address_pin or source_map_address != source_address_pin:
        raise ValueError(symbol + ' canonical source symbol differs from the ordinary map')
    if row.get('kind') != 'function' or row.get('x70_unit') != 'main' or row.get('other_unit') != 'main':
        raise ValueError(symbol + ' ordinary map is not a main-unit function binding')
    if target_map_address != expected_address:
        raise ValueError(symbol + ' ordinary map target address differs from its reviewed pin')
    if source_ranges != expected_source_ranges or row.get('x70_sha256') != source_hash:
        raise ValueError(symbol + ' ordinary map source body differs from its reviewed pin')
    if target_ranges != expected_target_ranges or row.get('other_sha256') != expected_hash:
        raise ValueError(symbol + ' ordinary map target body differs from its reviewed pin')
    # Both bodies are pinned by address, extent and hash above. A grade says how the pair was found.
    if row.get('tier') not in MAPPING_GRADES:
        raise ValueError(symbol + ' ordinary map grade differs from its reviewed binding')
    return {
        'kind': 'function',
        'unit': 'main',
        'address': expected_address,
        'reference_address': source_address_pin,
        'grade': row['tier'],
    }


def _full_body(image, symbol, firmware_id):
    expected_address, expected_size, expected_hash = FIRMWARE_PINS[firmware_id]['functions'][symbol]
    ranges = image.function_ranges(expected_address)
    if ranges != ((expected_address, expected_address + expected_size),):
        raise ValueError(symbol + ' does not have its complete reviewed body range')
    raw = image.read(expected_address, expected_size)
    if _digest(raw) != expected_hash:
        raise ValueError(symbol + ' complete body SHA-256 differs from its reviewed pin')
    code = image.instructions(expected_address, expected_size)
    if (len(code) != expected_size // 4 or any(
            instruction.address != expected_address + offset * 4
            or instruction.size != 4 or instruction.id == 0
            for offset, instruction in enumerate(code))):
        raise ValueError(symbol + ' is not a complete A32 body')
    return {
        'firmware': firmware_id,
        'unit': 'main',
        'address': expected_address,
        'size': expected_size,
        'sha256': expected_hash,
        'ranges': [[expected_address, expected_address + expected_size]],
    }, code


def _call_rows(functions):
    """Call rows decoded from the checked function bodies."""
    rows = []
    for address, code in functions.values():
        for instruction in code:
            if not instruction.group(CS_GRP_CALL):
                continue
            direct = (instruction.mnemonic == 'bl' and len(instruction.operands) == 1
                      and instruction.operands[0].type == 2)
            rows.append(dict(caller=f'{address:08x}', callsite=f'{instruction.address:08x}',
                             target=f'{instruction.operands[0].imm:08x}' if direct else '',
                             type='UNCONDITIONAL_CALL' if direct else 'UNRESOLVED_COMPUTED_CALL'))
    return rows


def _check_call_relationships(image, functions, *, rows=None):
    callers = {address for address, _ in functions.values()}
    if rows is None:
        rows = _call_rows(functions)
    by_caller = {address: [] for address in callers}
    for row in rows:
        try:
            caller = int(row['caller'], 16)
            site = int(row['callsite'], 16)
        except (KeyError, TypeError, ValueError) as error:
            raise ValueError('Target call row is malformed') from error
        if caller not in by_caller or site in {int(item['callsite'], 16)
                                                for item in by_caller[caller]}:
            raise ValueError('Target call table has an out-of-contract or duplicate callsite')
        by_caller[caller].append(row)

    proof = {}
    for name, (address, code) in functions.items():
        decoded = {instruction.address: instruction for instruction in code
                   if instruction.group(CS_GRP_CALL)}
        indexed = by_caller[address]
        indexed_sites = {int(row['callsite'], 16) for row in indexed}
        if len(indexed_sites) != len(indexed):
            raise ValueError(name + ' target call table contains duplicate sites')
        if indexed_sites != set(decoded):
            raise ValueError(name + ' target call table does not cover the decoded call instructions')
        direct, computed = [], []
        for row in indexed:
            site = int(row['callsite'], 16)
            instruction = decoded[site]
            target_text = row.get('target', '').strip()
            if instruction.mnemonic == 'bl':
                if not target_text:
                    raise ValueError(name + ' direct call row has no target address')
                target = int(target_text, 16)
                if (len(instruction.operands) != 1 or instruction.operands[0].type != 2
                        or instruction.operands[0].imm != target
                        or row.get('type') != 'UNCONDITIONAL_CALL'):
                    raise ValueError(name + ' direct call row disagrees with mapped call bytes')
                direct.append(dict(site=site, offset=site-address, target=target))
            else:
                if (instruction.mnemonic != 'blx' or target_text
                        or len(instruction.operands) != 1 or instruction.operands[0].type == 2
                        or row.get('type') != 'UNRESOLVED_COMPUTED_CALL'):
                    raise ValueError(name + ' computed call row disagrees with mapped call bytes')
                computed.append(dict(site=site, offset=site-address,
                                     limit='callee remains unresolved'))
        proof[name] = dict(direct=sorted(direct, key=lambda row: row['offset']),
                           computed=sorted(computed, key=lambda row: row['offset']))
    return {
        'functions': proof,
        'limit': 'Computed call targets remain unresolved; direct calls are decoded from the checked bodies.',
    }


def _movw_movt_value(code, low_index, register):
    low, high = code[low_index:low_index + 2]
    if (low.mnemonic != 'movw' or high.mnemonic != 'movt'
            or low.reg_name(low.operands[0].reg) != register
            or high.reg_name(high.operands[0].reg) != register):
        raise ValueError('Expected adjacent MOVW/MOVT materialization for ' + register)
    return low.operands[1].imm | high.operands[1].imm << 16


def _check_task_fields(code):
    start = code[0].address
    if (code[3].mnemonic != 'mov' or code[3].op_str != 'r4, r0'
            or code[0].mnemonic != 'push' or code[1].mnemonic != 'add'):
        raise ValueError('dispatch_create_task does not preserve the incoming descriptor in r4')
    required = {
        ('ldrh', 0x00),
        ('ldr', 0x00),
        ('ldr', 0x08),
        ('ldr', 0x0c),
        ('ldr', 0x10),
        ('ldr', 0x14),
        ('ldr', 0x18),
    }
    observed = set()
    for instruction in code:
        if instruction.mnemonic not in ('ldr', 'ldrh'):
            continue
        for operand in instruction.operands:
            if operand.type == 3 and instruction.reg_name(operand.mem.base) == 'r4':
                observed.add((instruction.mnemonic, operand.mem.disp))
    if not required.issubset(observed):
        missing = sorted(required - observed)
        raise ValueError('dispatch_create_task field loads are missing: ' + repr(missing))
    return {
        'descriptor_register': 'r4 (incoming r0)',
        'descriptor_layout': [
            {'field': name, 'offset': offset, 'type': kind}
            for name, offset, kind in FIELD_LAYOUT
        ],
        'observed_loads': [
            {'mnemonic': mnemonic, 'offset': offset}
            for mnemonic, offset in sorted(observed, key=lambda row: (row[1], row[0]))
        ],
        'name_field_note': 'name is part of the seven-word layout; the stock body does not load +0x04.',
        'body_address': start,
    }


def _check_channel_table(image, firmware_id, create_code):
    pins = FIRMWARE_PINS[firmware_id]
    base, size, expected_hash = pins['channel_table']
    table_ref = _movw_movt_value(create_code, 4, 'r3')
    if table_ref != base:
        raise ValueError('dispatch_create_task channel table root differs from its reviewed identity')
    if (create_code[6].mnemonic, create_code[6].op_str) != ('ldrh', 'r2, [r0]'):
        raise ValueError('dispatch_create_task no longer reads the channel halfword')
    if (create_code[7].mnemonic, create_code[7].op_str) != ('sub', 'r2, r2, #1'):
        raise ValueError('dispatch_create_task no longer indexes channel minus one')
    if (create_code[8].mnemonic, create_code[8].op_str) != (
            'ldr', 'r6, [r3, r2, lsl #2]'):
        raise ValueError('dispatch_create_task no longer loads the indexed interface ID')
    table = image.read(base, size)
    if _digest(table) != expected_hash:
        raise ValueError('dispatch channel-interface table SHA-256 differs from its reviewed pin')
    entry_address = base + CHANNEL_INDEX * CHANNEL_TABLE_ENTRY_SIZE
    entry_bytes = image.read(entry_address, 4)
    entry = int.from_bytes(entry_bytes, 'little')
    if entry != CHANNEL_INTERFACE_ID:
        raise ValueError('channel 99 does not select the primary interface ID')
    return {
        'base': base,
        'entries_pinned': size // 4,
        'sha256': expected_hash,
        'channel': CHANNEL_ID,
        'index': CHANNEL_INDEX,
        'entry_address': entry_address,
        'entry_bytes': entry_bytes.hex(),
        'interface_id': entry,
        'interface_index': entry - 1,
    }


def _check_interface_initialization(code, firmware_id):
    slot_table = FIRMWARE_PINS[firmware_id]['interface_slots']
    if _movw_movt_value(code, 2, 'r0') != slot_table:
        raise ValueError('dispatch interface-slot table root differs from its reviewed pin')
    expected = (
        ('movw', 'r3, #0'),
        ('movt', 'r3, #4'),
        ('ldr', 'r3, [r3, #0x10]'),
        ('str', 'r3, [r0]'),
        ('movw', 'r3, #0'),
        ('movt', 'r3, #0xd'),
        ('ldr', 'r3, [r3, #0x10]'),
        ('str', 'r3, [r0, #4]'),
    )
    actual = tuple((i.mnemonic, i.op_str) for i in code[4:12])
    if actual != expected:
        raise ValueError('dispatch interface initialization no longer binds primary/secondary roots to slots 0/1')
    return {
        'slots_address': slot_table,
        'slot0_address': slot_table,
        'slot0_source': 'dispatch_primary_core_image.interface',
        'slot0_pointer_cell': PRIMARY_CORE_IMAGE_ROOT + 0x10,
        'slot1_address': slot_table + 4,
        'slot1_source': 'dispatch_secondary_core_image.interface',
        'slot1_pointer_cell': SECONDARY_CORE_IMAGE_ROOT + 0x10,
        'instructions': [
            {'address': i.address, 'bytes': i.bytes.hex(), 'instruction': i.mnemonic + ' ' + i.op_str}
            for i in code[2:12]
        ],
    }


def _check_startup_floor(address, code):
    window = code[29:34]
    expected = (
        ('movw',), ('movt',), ('ldr',), ('cmp', 'r4, #0x6f'), ('ble',),
    )
    if tuple((i.mnemonic,) if not op else (i.mnemonic, i.op_str)
             for i, op in zip(window, (None, None, None, 'r4, #0x6f', None))) != expected:
        raise ValueError('startup auto allocator no longer rejects task IDs through 0x6f')
    if [i.address for i in window] != [address + offset for offset in (0x74, 0x78, 0x7c, 0x80, 0x84)]:
        raise ValueError('startup lower-bound compare is not at the reviewed control-flow boundary')
    branch = window[4]
    if branch.operands[0].type != 2 or branch.operands[0].imm <= address:
        raise ValueError('startup lower-bound refusal branch is not a forward branch')
    return {
        'minimum_automatic_id': STARTUP_MINIMUM,
        'last_rejected_id': 0x6f,
        'compare_address': window[3].address,
        'compare': window[3].mnemonic + ' ' + window[3].op_str,
        'refusal_branch_address': branch.address,
        'refusal_branch': branch.mnemonic + ' ' + branch.op_str,
        'interpretation': 'BLE after CMP #0x6f rejects IDs 0 through 111; first accepted allocator ID is 112.',
    }


def qualify(firmware_id, *, follow_text=None, canonical_source=None,
            target_image=None, ordinary_map=None, call_rows=None):
    """Verify ordinary map bindings, corpus boundaries, bytes and worker ABI."""
    if firmware_id not in FIRMWARE_PINS:
        raise ValueError('No reviewed HDMI task 99 contract for selected firmware')
    firmware_pin = FIRMWARE_PINS[firmware_id]
    image = target_image or FirmwareImage(firmware_id)
    if image.entry['id'] != firmware_id or image.entry['source']['sha256'] != firmware_pin['firmware_sha256']:
        raise ValueError('Selected firmware image SHA-256 differs from its reviewed identity')
    if image.arch != 'arm32' or image.pointer_size != 4:
        raise ValueError('The seven-word task descriptor contract requires the selected A32 ABI')

    if follow_text is None:
        follow_text = (REPO_ROOT / 'decomp/mods/lib/screen/exr2/panel-mirror/follow.c').read_text()
    descriptor = validate_descriptor_source(follow_text)

    symbols = mod_symbols.build.read_symbols('app')
    if canonical_source is None:
        canonical_source = symbols
    source_addresses = {}
    for name in SYMBOLS:
        expected_address = symbols[name]
        if canonical_source.get(name) != expected_address:
            raise ValueError('Canonical X70 source root changed for ' + name)
        source_addresses[name] = expected_address

    if firmware_id == 'x70-110':
        ordinary_rows = {}
        map_receipt = None
    else:
        ordinary_rows, map_receipt = ordinary_map or _ordinary_map(firmware_id)
    mappings = {}
    target_codes = {}
    for name in SYMBOLS:
        if firmware_id == 'x70-110':
            source_address = FIRMWARE_PINS['x70-110']['functions'][name][0]
            if source_addresses[name] != source_address:
                raise ValueError('Canonical X70 source root differs from its reviewed pin for ' + name)
            result = dict(kind='function', unit='main', address=source_address,
                          reference_address=source_address, grade='identical')
            resolution = dict(locator='canonical source symbol table', symbol=name,
                              source_firmware='x70-110')
        else:
            row = ordinary_rows.get(name)
            if row is None:
                raise ValueError(name + ' is missing from the verified ordinary symbol map')
            result = _checked_mapping(firmware_id, name, row, source_addresses[name])
            resolution = dict(locator='verified ordinary symbol map', symbol=name,
                              **map_receipt)
        body, code = _full_body(image, name, firmware_id)
        mappings[name] = dict(mapping=result, body=body,
                              resolution=resolution)
        target_codes[name] = code

    call_contract = _check_call_relationships(
        image,
        {name: (firmware_pin['functions'][name][0], code)
         for name, code in target_codes.items()},
        rows=call_rows)
    fields = _check_task_fields(target_codes['dispatch_create_task'])
    channel = _check_channel_table(image, firmware_id, target_codes['dispatch_create_task'])
    interface = _check_interface_initialization(
        target_codes['dispatch_initialize_interfaces'], firmware_id)
    startup = _check_startup_floor(
        firmware_pin['functions']['dispatch_startup_create_task'][0],
        target_codes['dispatch_startup_create_task'])

    return {
        'firmware_id': firmware_id,
        'firmware_sha256': firmware_pin['firmware_sha256'],
        'ordinary_maps': mappings,
        'call_relationships': call_contract,
        'descriptor_abi': descriptor,
        'descriptor_field_loads': fields,
        'channel_99': channel,
        'interface_binding': interface,
        'startup_allocator': startup,
        'separate_caller_census': {
            'receipt_sha256': CALLER_CENSUS_RECEIPT_SHA256,
            'scope_limit': CALLER_CENSUS_LIMIT,
        },
        'execution_status': 'static build qualification only; no firmware execution performed',
    }
