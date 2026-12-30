"""Shared X-T3 (xt3-511) still-pass effect harness: one `xpp_still_begin` run on a real-size plane.

Generalized from the CLARITY and COLOR CHROME harness for the
film-effect passes (LIGHT LEAKS, FILM BORDERS, DATE STAMP). The run goes through
`Armv7aDriverHarness` (via `FirmwareHarness`) with the strict instruction guard. Everything the run adds to the stock
firmware is an explicit option of `run_still_begin`, and `result['options']` lists it:

  state          mod variables written before the call (the mod's own settings, by symbol name)
  stock_returns  mod-region entry points answered with a constant (for example a hook's `_stock` continuation)
  elapsed_ms     the answer of stock `dispatch_elapsed_milliseconds` (the clock the passes seed from)
  calendar       the six bytes stock `calendar_read` writes (year % 100, month, day, hour, minute, second)

The plane lives in a RAM fixture at PLANE_ADDR (bank 0 of lib/still-passes/xpp: [0x04000000, 0x40000000)), not in the harness
scratch area, which holds 1 MiB. 3120 x 2080 packed Y0 Y1 Cb Cr is the default window: 3120 is XPP_STILL_MIN_WIDTH
on xt3-511.
"""
import json
from pathlib import Path
import struct

from elftools.elf.elffile import ELFFile
import numpy as np

from decomp.tools import mod_ninja_xpp
from emulator.boards.boot_profile import resolve_boot
from emulator.boards.profile import freeze
from tools import firmware_registry as registry
from tools.emulator.prepare.armv7a_harness import Armv7aDriverHarness
from tools.emulator.prepare.firmware_profile import ResolvedProfile
from tools.emulator.prepare.harness import FirmwareHarness
from tools.emulator.prepare.reference_profiles import resolve_soc

ROOT = Path(__file__).resolve().parents[6]
FIRMWARE = 'xt3-511'
MODS = ROOT / 'decomp/mods'
TARGET_SYMBOLS = {name: int(value, 16) for name, value in
                  json.loads((MODS / 'targets/xt3-511.json').read_text())['symbols'].items()}

WIDTH = 3120
HEIGHT = 2080

L1_TABLE_ADDR = 0x00100000       # inside [0x00040000, 0x02c00000), 16 KiB aligned
XPP_L1_TABLE_PTR = 0x0005b24c    # lib/still-passes/xpp's translation-table pointer (clarity harness)
INPUT_SETTINGS = 0x01840bdc      # zeroed, as the clarity harness
STOCK_MALLOC = TARGET_SYMBOLS['malloc']
STOCK_FREE = TARGET_SYMBOLS['free']
DISPATCH_ELAPSED_MS = TARGET_SYMBOLS['dispatch_elapsed_milliseconds']
METADATA_BEGIN_COMPRESSION = TARGET_SYMBOLS['metadata_begin_compression']
CALENDAR_READ = TARGET_SYMBOLS['calendar_read']

BUMP_ADDR = 0x04000000           # the malloc replacement (a bump allocator)
CURSOR_ADDR = 0x04000100
HEAP_START = 0x04100000
HEAP_SIZE = 0x00400000
PLANE_ADDR = 0x05000000
MIN_RAM = 0x08000000
RAM_MARGIN = 0x01000000

COMMON_COUNTERS = ('xpp_still_begins', 'xpp_still_mains', 'xpp_still_refused', 'xpp_still_ran')
MAX_INSTRUCTIONS = 8_000_000_000


# ---------------------------------------------------------------- planes

def flat_plane(width=WIDTH, height=HEIGHT, y=128, cb=128, cr=128):
    """A uniform packed Y0 Y1 Cb Cr plane, shape (height, width / 2, 4)."""
    assert width % 2 == 0
    plane = np.empty((height, width // 2, 4), dtype=np.uint8)
    plane[...] = (y, y, cb, cr)
    return plane


# Horizontal column bands across [0, 3120) (all even widths, pixel-pair aligned).
REGIONS = {
    'gray_ramp': (0, 320),
    'blue': (320, 640),
    'cyan': (640, 960),
    'magenta': (960, 1280),
    'flat_mid': (1280, 1560),
    'edge_low': (1560, 2340),
    'edge_high': (2340, 3120),
}


def make_test_plane(width=WIDTH, height=64):
    """Build a synthetic packed Y0 Y1 Cb Cr plane with color bars, gray ramp, and a step edge."""
    assert width == WIDTH and width % 2 == 0
    plane = np.zeros((height, width // 2, 4), dtype=np.uint8)
    plane[..., 2] = 128
    plane[..., 3] = 128

    # Neutral gray ramp: linear Y from 32 to 223 across 320 columns (160 pairs).
    x0, x1 = REGIONS['gray_ramp']
    ramp = np.linspace(32, 223, x1 - x0, dtype=np.uint8)
    plane[:, x0 // 2:x1 // 2, 0] = ramp[0::2]
    plane[:, x0 // 2:x1 // 2, 1] = ramp[1::2]

    # Saturated BT.601 full-range color bars (blue, cyan, magenta) inside FX Blue's active band.
    bars = {
        'blue': (100, 220, 114),
        'cyan': (160, 162, 58),
        'magenta': (120, 185, 190),
    }
    for name, (y, cb, cr) in bars.items():
        a, b = REGIONS[name]
        plane[:, a // 2:b // 2, 0] = y
        plane[:, a // 2:b // 2, 1] = y
        plane[:, a // 2:b // 2, 2] = cb
        plane[:, a // 2:b // 2, 3] = cr

    a, b = REGIONS['flat_mid']
    plane[:, a // 2:b // 2, 0] = 128
    plane[:, a // 2:b // 2, 1] = 128

    # Sharp luma step edge at x = 2340 (Y=80 on [1560, 2340), Y=176 on [2340, 3120)).
    a, b = REGIONS['edge_low']
    plane[:, a // 2:b // 2, 0] = 80
    plane[:, a // 2:b // 2, 1] = 80
    a, b = REGIONS['edge_high']
    plane[:, a // 2:b // 2, 0] = 176
    plane[:, a // 2:b // 2, 1] = 176
    return plane



def plane_y(plane):
    """(height, width) luma of a packed (height, width / 2, 4) plane."""
    out = np.empty((plane.shape[0], plane.shape[1] * 2), dtype=np.uint8)
    out[:, 0::2] = plane[..., 0]
    out[:, 1::2] = plane[..., 1]
    return out


def plane_chroma(plane):
    """(height, width) Cb and Cr of a packed plane, each pair's chroma repeated on both pixels."""
    return (np.repeat(plane[..., 2], 2, axis=1), np.repeat(plane[..., 3], 2, axis=1))


def bt601_full(r, g, b):
    """Full-range BT.601 (Y, Cb, Cr) of an RGB color, as the film-effect libraries' color words."""
    return (0.299 * r + 0.587 * g + 0.114 * b,
            128 - 0.168736 * r - 0.331264 * g + 0.5 * b,
            128 + 0.5 * r - 0.418688 * g - 0.081312 * b)


# ---------------------------------------------------------------- build

def request_for(*mods):
    """Ninja request for the named mods (directories under decomp/mods) on xt3-511."""
    return mod_ninja_xpp.Request(tuple(str(MODS / name) for name in mods), target=FIRMWARE)


def load_linked_build(request):
    """Read Ninja's linked output for `request`: regions, symbols (manifest and the ELF's own symbol table).

    Only regions with a `file` carry bytes; uninitialized regions (no `file`) are left to RAM."""
    generation = mod_ninja_xpp.build(request)
    manifest = json.loads((generation / 'manifest.json').read_text())
    regions = [(int(r['address'], 16), (generation / r['file']).read_bytes()) for r in manifest['regions'] if 'file' in r]
    symbols = {name: int(value, 16) for name, value in manifest['symbols'].items()}
    elf_symbols = {}
    with (generation / 'mods.elf').open('rb') as stream:
        elf = ELFFile(stream)
        text_section = elf.get_section_by_name('.text')
        text_span = (text_section['sh_addr'], text_section['sh_addr'] + text_section['sh_size'])
        for symbol in elf.get_section_by_name('.symtab').iter_symbols():
            if symbol.name and symbol['st_shndx'] != 'SHN_UNDEF':
                elf_symbols.setdefault(symbol.name, symbol['st_value'])
    return dict(manifest=manifest, regions=regions, symbols=symbols, elf_symbols=elf_symbols, text_span=text_span)


def isolated_profile(ram_size=MIN_RAM, stock_code=()):
    """The isolated caller's profile; `stock_code` names boot-profile sections (the kernel unit) mapped beside the
    image streams."""
    entry = registry.load(FIRMWARE)
    manifest = registry.mapped_manifest(entry)
    if stock_code:
        boot = resolve_boot(FIRMWARE, configuration_id=FIRMWARE)._manifest
        manifest = dict(manifest, sections=[s for s in boot['sections'] if s['name'] in stock_code] +
                        list(manifest['sections']))
    board = dict(dram_address_space=dict(
        limit_bytes=ram_size,
        basis=f'{ram_size >> 20} MiB isolated caller allocation; places the plane and scratch buffers in '
              '[0x04000000, 0x40000000).',
    ))
    return ResolvedProfile(
        firmware_id=FIRMWARE,
        profile_file=None,
        soc=freeze(resolve_soc('xp4')),
        board=freeze(board),
        firmware=freeze({}),
        _manifest=freeze(manifest),
        flash_storage=b'',
        root=registry.ROOT,
    )


def symbol(build, name):
    """A symbol of the linked mods, exported or file-local."""
    for table in (build['symbols'], build['elf_symbols']):
        if name in table:
            return table[name]
    raise KeyError(f'{name} is not a symbol of the linked mods')


def calendar_patch(fields):
    """Replacement for stock `calendar_read(unsigned char *fields)`: stores the six bytes (year % 100, month, day, hour,
    minute, second) at r0 and returns. A code patch at the stock address, listed in the run's options."""
    assert len(fields) == 6
    first = fields[0] | fields[1] << 8 | fields[2] << 16 | fields[3] << 24
    second = fields[4] | fields[5] << 8
    code = struct.pack('<7I',
                       0xe59f100c,      # ldr r1, [pc, #12]   -> first
                       0xe5801000,      # str r1, [r0]
                       0xe59f1008,      # ldr r1, [pc, #8]    -> second
                       0xe1c010b4,      # strh r1, [r0, #4]
                       0xe12fff1e,      # bx lr
                       first, second)
    return CALENDAR_READ, code


# ---------------------------------------------------------------- the run

def run_still_begin(build, *, plane, state=None, counters=(), stock_returns=None, elapsed_ms=0, calendar=None,
                    calls=(), stock_code=(), max_instructions=MAX_INSTRUCTIONS, malloc_null=False):
    """Run the hooked entry `xpp_still_begin` once on `plane` (packed Y0 Y1 Cb Cr, shape (h, w / 2, 4)).

    state          {symbol: int32} written before the call (the mod's settings; the build's regions or RAM)
    counters       symbol names read back after the call as unsigned words (COMMON_COUNTERS are always read)
    stock_returns  {mod symbol: value}: that entry point returns the value without running (explicit stub)
    elapsed_ms     stock dispatch_elapsed_milliseconds' answer
    calendar       six bytes stock calendar_read writes, or None to leave calendar_read untouched (unmapped)
    calls          ((mod symbol, (args...)), ...) called in order before the shot, as the UI task's apply would
    stock_code     firmware sections (beside stream-00260274) loaded and allowed to run, e.g. ('kernel',) for stock
                   __aeabi_uldivmod
    Returns dict(result, stub_hits, counters, plane, options)."""
    height, pairs, _ = plane.shape
    width = pairs * 2
    plane_bytes = plane.tobytes()
    ram_size = max(MIN_RAM, (PLANE_ADDR + len(plane_bytes) + RAM_MARGIN + 0xfffff) & ~0xfffff)
    profile = isolated_profile(ram_size, stock_code)
    symbols = build['symbols']
    state = dict(state or {})
    stock_returns = dict(stock_returns or {})

    payloads = [(base, bytearray(data)) for base, data in build['regions']]
    ram_fixture = [
        (XPP_L1_TABLE_PTR, struct.pack('<I', L1_TABLE_ADDR)),
        (L1_TABLE_ADDR, struct.pack('<4096I', *(((mb << 20) | 0x1402) for mb in range(4096)))),
        (INPUT_SETTINGS, bytes(8)),
        (CURSOR_ADDR, struct.pack('<I', HEAP_START)),
        (HEAP_START, bytes(HEAP_SIZE)),
        (PLANE_ADDR, plane_bytes),
    ]
    for name, value in state.items():
        address = symbol(build, name)
        for base, data in payloads:
            if base <= address and address + 4 <= base + len(data):
                struct.pack_into('<i', data, address - base, value)
                break
        else:
            ram_fixture.append((address, struct.pack('<i', value)))

    regions = [(base, bytes(data)) for base, data in payloads]
    patches = []
    if stock_code:
        # The translation-table pointer lies in the kernel unit's data: with that image mapped it is a patch of it.
        l1_pointer = ram_fixture.pop(0)
        assert l1_pointer[0] == XPP_L1_TABLE_PTR
        patches.append(l1_pointer)
    bump_code = struct.pack(
        '<9I',
        0xe59fc018,  # ldr r12, [pc, #24] -> CURSOR_ADDR
        0xe59c1000,  # ldr r1, [r12]
        0xe2800007,  # add r0, r0, #7
        0xe3c00007,  # bic r0, r0, #7
        0xe0812000,  # add r2, r1, r0
        0xe58c2000,  # str r2, [r12]
        0xe1a00001,  # mov r0, r1
        0xe12fff1e,  # bx lr
        CURSOR_ADDR,
    )
    malloc_code = struct.pack('<2I', 0xe3a00000, 0xe12fff1e) if malloc_null else struct.pack('<2I', 0xe51ff004, BUMP_ADDR)
    patches.append((STOCK_MALLOC, malloc_code))
    patches.append((STOCK_FREE, struct.pack('<I', 0xe12fff1e)))
    allowed_code = [build['text_span'], (BUMP_ADDR, BUMP_ADDR + len(bump_code)),
                    (STOCK_MALLOC, STOCK_MALLOC + 8), (STOCK_FREE, STOCK_FREE + 4)]
    final_payloads = list(regions)
    final_payloads.append((METADATA_BEGIN_COMPRESSION, struct.pack('<I', 0xe12fff1e)))
    final_payloads.append((BUMP_ADDR, bump_code))
    if calendar is not None:
        address, code = calendar_patch(calendar)
        patches.append((address, code))
        allowed_code.append((address, address + len(code)))

    h = FirmwareHarness(
        profile=profile,
        sections=tuple(stock_code) + ('stream-00260274',),
        ram_fixture=ram_fixture,
        payloads=final_payloads,
        patches=patches,
        fetch_guard=True,
    )
    assert isinstance(h, Armv7aDriverHarness)
    allowed_code += [(s['address'], s['address'] + s['size']) for s in h.profile.sections if s['name'] in stock_code]

    h.stub(METADATA_BEGIN_COMPRESSION, 0, label='metadata_begin_compression')
    h.stub(DISPATCH_ELAPSED_MS, elapsed_ms, label='dispatch_elapsed_milliseconds')
    for name in ('FM_Caches_transfer', 'FM_Caches_transferEnclosing'):
        if name in symbols:
            h.stub(symbols[name], 1, label=name)
    for name, value in stock_returns.items():
        h.stub(symbol(build, name), value, label=name)

    req = bytearray(0x100)
    req[0xc] = 1  # primary picture flag, which stock begin and main_still both require
    struct.pack_into('<8I', req, 0xa0, width, 0, 0, width, height, 0, PLANE_ADDR, 0)
    req_addr = h.alloc(len(req), data=bytes(req))
    state_addr = h.alloc(0x40)
    h.write(state_addr + 0x20, struct.pack('<I', req_addr))
    ev_addr = h.alloc(0x40)
    h.write(ev_addr + 0x14, struct.pack('<I', state_addr))

    # The boot's FM_BootSettings enrollments (FM_XPP_STILL_ENROLL) that the build links: they register the passes with
    # the chain, as xp4_boot_deliver does on the camera before any shot.
    enrollments = tuple(sorted(name for name in build['elf_symbols'] if name.startswith('fm_enroll_')))
    for name in enrollments:
        enrolled = h.call(build['elf_symbols'][name], (), max_instructions=max_instructions,
                          allowed_code=allowed_code, record_stores=False)
        assert enrolled['failure'] is None and enrolled['returned'], (name, enrolled['failure'])

    for name, args in calls:
        prepared = h.call(symbol(build, name), tuple(args), max_instructions=max_instructions,
                          allowed_code=allowed_code, record_stores=False)
        assert prepared['failure'] is None and prepared['returned'], (name, prepared['failure'])

    result = h.call(
        symbols['xpp_still_begin'],
        (ev_addr,),
        max_instructions=max_instructions,
        allowed_code=allowed_code,
        record_stores=False,
    )
    assert result['failure'] is None, result['failure']
    assert result['returned']

    names = tuple(dict.fromkeys(COMMON_COUNTERS + tuple(counters)))
    read = {name: struct.unpack('<I', h.read(symbol(build, name), 4))[0] for name in names}
    after = np.frombuffer(h.read(PLANE_ADDR, len(plane_bytes)), dtype=np.uint8).reshape(plane.shape).copy()
    options = dict(state=state, stock_returns=stock_returns, elapsed_ms=elapsed_ms, calendar=calendar,
                   calls=calls, enrollments=enrollments, stock_code=stock_code, ram_size=ram_size, malloc_null=malloc_null,
                   plane=dict(width=width, height=height, address=PLANE_ADDR))
    return dict(result=result, stub_hits=result['stub_hits'], counters=read, plane=after, options=options)


def stub_hit_count(run, build, name):
    """How many times the explicit stub on mod symbol `name` was reached."""
    address = symbol(build, name)
    return sum(1 for hit in run['stub_hits'] if hit['address'] == address)
