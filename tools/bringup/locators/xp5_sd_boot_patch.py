"""Locate where an XP5 reset stage can be patched for a start that keeps its firmware in flash.

SD boot v2 runs the installed firmware and changes it in RAM. The
reset stage loads the OS section with one call; a loader can redirect that call to a stub in the
stage's NOP padding, which runs the stock load and then patches the loaded section. This reads
both sites from the stock update and refuses anything ambiguous. Nothing is executed.

Two shapes of reset stage are known. The first (X-S20, X-T5, X-H2) has a function of its own for
section 4, which opens `mov w0, #4`. The second (X100VI, X-M5, X-E5, GFX100RF, X-T30 III) has one
generic function that loads the section whose id is in w0, called with an immediate id from each
place that loads a section. The OS section is the one call whose id the body's cold section table
declares, so its id comes from the update and no body names it.
"""
import struct

from tools import catalog_records, firmware_registry as registry
from tools.firmware_bytes import read_inverted
from tools.sd_boot import aarch64_map
from tools.sd_boot.image import sha

NOP = 0xd503201f
MOV_W0_SECTION4 = 0x52800080            # mov w0, #4
LDR_X0_DESTINATION = 0xf9400400         # ldr x0, [x0, #8]
MOV_W2_W0 = 0x2a0003e2                  # mov w2, w0: how the second shape's row lookup opens
MINIMUM_PADDING = 0x100
FIRST_SHAPE_SECTION = 4


def branch_target(address, word):
    offset = word & 0x03ffffff
    return address + 4 * (offset - ((offset & 0x02000000) << 1))


def is_call(word):
    return word >> 26 == 0x25


def opens_frame(words, n):
    """stp x29, x30, [sp, #-N]!; mov x29, sp"""
    return words[n] & 0xffc07fff == 0xa9807bfd and words[n + 1] == 0x910003fd


def section4_decodes(words):
    """The first shape's functions: `mov w0, #4`, a row lookup, then a load of its destination."""
    decoders = []
    for n in range(len(words) - 24):
        # stp x29, x30, [sp, #-N]!; mov x29, sp; mov w0, #4; bl lookup; cbz x0, stop
        if (not opens_frame(words, n) or words[n + 2] != MOV_W0_SECTION4
                or not is_call(words[n + 3]) or words[n + 4] & 0xff00001f != 0xb4000000):
            continue
        # The wait for section 4 begins the same way; only the decode loads the destination.
        if LDR_X0_DESTINATION in words[n + 5:n + 20]:
            decoders.append(4 * n)
    return decoders


def loads_destination(words):
    """Whether the row that x0 points at is kept in a register whose offset 8 is then loaded."""
    for n, word in enumerate(words):
        if word & 0xffffffe0 == 0xaa0003e0:             # mov xR, x0
            register = word & 31
            if any(later & 0xfffffc00 == 0xf9400400 and later >> 5 & 31 == register
                   for later in words[n + 1:]):         # ldr xT, [xR, #8]
                return True
    return False


def generic_decodes(words):
    """The second shape's functions: the frame, `bl lookup; cbz x0` (the lookup opens `mov w2, w0`,
    so the id is the argument) and a load of the row's destination."""
    decoders = []
    for n in range(len(words) - 24):
        # stp x29, x30, [sp, #-N]!; mov x29, sp; bl lookup; cbz x0, stop
        if (not opens_frame(words, n) or not is_call(words[n + 2])
                or words[n + 3] & 0xff00001f != 0xb4000000):
            continue
        lookup = branch_target(4 * (n + 2), words[n + 2]) // 4
        if 0 <= lookup < len(words) and words[lookup] == MOV_W2_W0 \
                and loads_destination(words[n + 4:n + 20]):
            decoders.append(4 * n)
    return decoders


def calls_of(words, function):
    return [4 * n for n, word in enumerate(words)
            if is_call(word) and branch_target(4 * n, word) == function]


def immediate_section(words, call):
    """The id of the `mov w0, #id` right before the call at `call`, or None."""
    word = words[call // 4 - 1]
    return word >> 5 & 0xffff if call and word & 0xffe0001f == 0x52800000 else None


def padding(words):
    runs, start = [], None
    for n, word in enumerate(words[:0x800 // 4] + (0,)):
        if word == NOP:
            start = n if start is None else start
        elif start is not None:
            runs.append((4 * (n - start), 4 * start))
            start = None
    size, address = max(runs, default=(0, 0))
    if size < MINIMUM_PADDING:
        raise ValueError('the reset stage has no NOP padding for a stub')
    return dict(address=address, size=size)


def scan(reset, sections=None):
    """The OS section's decode, its id, its one call and the NOP padding of a reset stage at
    address 0. `sections` holds the ids the body's cold section table declares: the second shape
    needs them to tell the OS call from the maintenance loads, the first does not."""
    words = struct.unpack(f'<{len(reset) // 4}I', reset[:len(reset) & ~3])
    first, second = section4_decodes(words), generic_decodes(words)
    if first and second:
        raise ValueError('the reset stage opens like both known section load shapes')
    if second:
        return scan_generic(words, second, sections)
    if len(first) != 1:
        raise ValueError(f'expected one section 4 decode, found {len(first)}')
    calls = calls_of(words, first[0])
    if len(calls) != 1:
        raise ValueError(f'expected one call of the section 4 decode, found {len(calls)}')
    return dict(decode=first[0], call_site=calls[0], call_word=words[calls[0] // 4],
                padding=padding(words), section=FIRST_SHAPE_SECTION, shape=1)


def scan_generic(words, decoders, sections):
    if len(decoders) != 1:
        raise ValueError(f'expected one generic section decode, found {len(decoders)}')
    if not sections:
        raise ValueError('the generic section decode needs the ids of the cold section table')
    ids = [(call, immediate_section(words, call)) for call in calls_of(words, decoders[0])]
    if any(ident is None for _, ident in ids):
        raise ValueError('a call of the generic section decode does not pass an immediate id')
    found = [(call, ident) for call, ident in ids if ident in sections]
    if len(found) != 1:
        raise ValueError('expected one call of the generic section decode with an id of the cold '
                         f'section table, found {len(found)} among ids {sorted(i for _, i in ids)}')
    (call, ident), = found
    return dict(decode=decoders[0], call_site=call, call_word=words[call // 4],
                padding=padding(words), section=ident, shape=2)


def recipe(firmware_id):
    """The body's published XP5 startup recipe, read without building the FujiMod bindings."""
    for found in catalog_records.recovery_recipes():
        if found['firmware_id'] == firmware_id and found['generation'] == 'xp5' and found.get('xp5'):
            return found
    raise ValueError(f'{firmware_id}: no XP5 startup facts in the recovery recipe')


def section_table(data, recipe):
    """The cold section table at the place the recipe's plan gives."""
    plan = {region['name']: region for region in recipe['plan']['regions']}
    table_at = plan['cold section table']['source']['dat_offset']
    tables = [t for t in aarch64_map.tables(data)
              if t['dat_offset'] == table_at and not t['maintenance']]
    if len(tables) != 1:
        raise ValueError('no cold section table where the recipe places it')
    return tables[0]


def locate(firmware_id):
    found = recipe(firmware_id)
    entry = registry.load(firmware_id)
    inverted = read_inverted(registry.source_path(entry), sha256=entry['source']['sha256'],
                             size=entry['source']['size'])
    offset, size = found['xp5']['reset_dat'], found['xp5']['reset_copy_size']
    reset = bytes(inverted[offset:offset + size])
    ids = [row[0] for row in section_table(inverted, found)['rows']]
    return dict(scan(reset, ids), reset=dict(dat_offset=offset, size=size, sha256=sha(reset)))
