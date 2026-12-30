"""X-Processor Pro mods on FujiMod's SD card: placement, composition, delivery.

The card (`fujimod.recovery.build`) is the whole RAM image as `ffboot.bin`,
which the F+D boot ROM loads at RAM 0. A mod build in image mode places its
region in a qualified RAM range past the image and patches stock words; the
shared composer (`tools.sd_boot.mods.compose`) checks both against the card
image. Bytes the card builder already changed (the preloaded-section helper
and its loader edits) are reserved, so a mod cannot overwrite them.

Placement qualification (`qualify`) fills a candidate range with an
address-dependent pattern before the first instruction of a strict graph-board
cold boot, runs REC, one full shutter press, playback and a half press back to
REC, and keeps the 64 KiB blocks whose pattern survived. Static checks are separate: the target records
which stock references into the range were reviewed. Later modes (movie,
burst, Wi-Fi, menus beyond those runs) stay unobserved.

The firmware's page tables make RAM above segment 7 execute-never: the boot
memory setup (0xceb528, about 15M instructions into the boot, CPU0) maps
everything from 0x1384000 up RW and execute-never, and only the seg7 loader
later maps segment 7 itself RWX. The target's `card_words` edit the operands of
two of the setup's seven set_range calls (one is an empty range in stock), so
the mod region is RWX from the boot memory setup on. Hooks therefore may patch
stock functions that run during boot, as in an X70 image build.

Mod builds (`build`) delegate to the Ninja producer `decomp/tools/mod_ninja_xpp.py`
(the SD card build of `decomp/tools/mod_sd_card_a7.py`, X-Processor Pro body `mod_xpp.py`),
which compiles C sources with the `xprocessor-pro-mods` CPU profile (Arm GNU
13.2.Rel1, `decomp/toolchain/arm-gnu-13`), links them into one qualified region
with the target's stock symbols, and plans each hook record against the card
image (its docstring has the link contract). Only region hooks are supported:
bl, b, word and instruction records (`FM_HOOK_*`); overrides, init tables and
the runtime stub of the EXR II builder are not. A mod's `"libs"` name libraries
(`decomp/mods/lib/NAME/lib.json`, as for X70 builds): each is compiled once
per build, however many mods list it, so a library can own stock hooks that
several mods use.

    python -m tools.sd_boot.xpp_mods qualify xt20-211 0x2b60000 0x3000000
    python -m tools.sd_boot.xpp_mods build xt20-211 decomp/mods/xpp-hook-witness OUT_BUILD
    python -m tools.sd_boot.xpp_mods card xt20-211 OUT_BUILD OUT_CARD

No camera I/O.
"""
import argparse
import io
import os
import json
from pathlib import Path
import re
import struct
import sys

from fujimod.recovery import RamImage
from tools import firmware_registry as registry
from tools import stock_facts
from .image import sha
from . import mods

from decomp.tools import mod_sd_card_a7, mod_stock_package

GRANULE = 0x10000
PATTERN = 0xa5a5a5a5


def ui_settings(firmware_id):
    """The first-start steps a UI boot marks done: set-up, language and, where the body's
    settings layout locates one, the smartphone pairing prompt (X-H1)."""
    from emulator.boards.browser_media import _layout
    settings = {'setup': 'done', 'language': 'en'}
    if 'pairing' in _layout(firmware_id)['settings']:
        settings['pairing'] = 'done'
    return settings


def number(value):
    return int(value, 0) if isinstance(value, str) else value


def _changed_ranges(left, right, gap=16):
    """Half-open ranges where two equal-length images differ, merged across small gaps."""
    import numpy as np
    a, b = np.frombuffer(left, dtype=np.uint8), np.frombuffer(right, dtype=np.uint8)
    runs = []
    for index in np.nonzero(a != b)[0].tolist():
        if runs and index <= runs[-1][1] + gap:
            runs[-1][1] = index + 1
        else:
            runs.append([index, index + 1])
    return [(lo & ~3, (hi + 3) & ~3) for lo, hi in runs]


class ModMemory:
    """A build's linked regions, addressable as one image (the code region and the
    data region the XPP image builder reports separately)."""

    def __init__(self, build, manifest):
        self.regions = [(int(item['address'], 16), (Path(build) / item['file']).read_bytes())
                        for item in manifest['regions']]

    def at(self, address):
        for base, data in self.regions:
            if base <= address < base + len(data):
                return base, data
        raise KeyError(f'{address:#x} is in no linked region')

    def word(self, address):
        base, data = self.at(address)
        return struct.unpack_from('<I', data, address - base)[0]

    def words(self, address, count):
        base, data = self.at(address)
        return list(struct.unpack_from(f'<{count}I', data, address - base))

    def bytes(self, address, size):
        base, data = self.at(address)
        return data[address - base:address - base + size]

    def text(self, address):
        base, data = self.at(address)
        return data[address - base:].split(b'\0')[0]


def check_stock_selection(firmware_id, device_selector, stock_card):
    """Bind the explicit X-E3 selector, and the card a caller supplies, before looking up a build target."""
    from emulator.viewer.xe3_132.startup import FIRMWARE, STARTUP_IMAGES

    if firmware_id == FIRMWARE:
        if type(device_selector) is not int or device_selector not in STARTUP_IMAGES:
            raise ValueError('X-E3 SD builds require device selector 1 or 2')
    elif device_selector is not None or stock_card is not None:
        raise ValueError(f'{firmware_id} does not declare device-selected XPP stock cards')


def check_stock_ffboot(firmware_id, device_selector, data):
    """Check the stock image bytes read by the link verifier against the selected card."""
    from emulator.viewer.xe3_132.startup import FIRMWARE, STARTUP_IMAGES, checked_input

    if firmware_id != FIRMWARE or type(device_selector) is not int or device_selector not in STARTUP_IMAGES:
        raise ValueError('Unknown XPP stock image selector')
    size, digest = STARTUP_IMAGES[device_selector]
    checked_input(data, size, digest, 'ffboot.bin')
    return digest


def base_image(firmware_id, *, device_selector=None, stock_card=None):
    """The card's `ffboot.bin` as a composable RAM image with its load layout."""
    from fujimod import recovery
    entry = registry.load(firmware_id)
    if entry.get('generation', {}).get('processor') != 'X-Processor Pro':
        raise ValueError(f'{firmware_id} is not an X-Processor Pro firmware')
    check_stock_selection(firmware_id, device_selector, stock_card)
    source_path = registry.source_path(entry)
    if device_selector is None:
        source = source_path.read_bytes()
        recipe = recovery.recipe(firmware_id)
        inverted = registry.invert(source)
    else:
        from emulator.viewer.xe3_132.startup import read_card, read_payload
        from tools.firmware_bytes import read_inverted

        ffsys, ffboot = read_card(device_selector, stock_card)
        payload = read_payload(entry, device_selector)
        plan = payload['facts']['ram_plans']['value']['full']
        recipe = dict(generation='xpp', plan=plan, device_selector=device_selector)
        source = entry['source']
        inverted = read_inverted(source_path, sha256=source['sha256'], size=source['size'])
        files = {'ffsys.bin': ffsys, 'ffboot.bin': ffboot}
    if recipe['generation'] != 'xpp':
        raise ValueError('Recovery recipe is not the X-Processor Pro card')
    plain = recovery.transform(inverted, recipe['plan'])
    if device_selector is None:
        files = recovery.build(firmware_id, source)
    card = files['ffboot.bin']
    if len(card) != len(plain.data):
        raise ValueError('Card image and section layout differ in size')
    manifest = dict(plain.manifest, bytes=len(card), sha256=sha(card))
    # Card-builder changes (preloaded helper, loader edits) stay owned by the card.
    manifest['reserved_ram'] = [dict(name='card builder change', address=lo, end=hi)
                                for lo, hi in _changed_ranges(plain.data, card)]
    manifest['protected_words'] = [number(e['address']) for e in recipe['plan']['edits']]
    return recovery.RamImage(card, manifest), files, recipe


def stock_image(firmware_id, *, device_selector=None, stock_card=None):
    """The unmodified SD card RAM image a mod build plans its hook words against."""
    return base_image(firmware_id, device_selector=device_selector, stock_card=stock_card)[0].data


def _with_boot_blobs(base, target):
    """Place target-owned boot code before composing any mod regions or words."""
    boot_blobs = target.get('card_blobs', ())
    if not boot_blobs:
        return base
    directory = registry.ROOT / 'decomp/mods/targets'
    image = bytearray(base.data)
    layout = list(base.manifest['layout'])
    reserved = list(base.manifest.get('reserved_ram', ()))
    protected = {number(address) for address in base.manifest.get('protected_words', ())}
    redirects, blobs = set(), []
    for row in boot_blobs:
        name, address = row['name'], number(row['address'])
        file = (directory / row['file']).resolve()
        if not file.is_relative_to(directory.resolve()):
            raise ValueError(f'Card boot blob {name} escapes the target directory')
        data = bytes.fromhex(file.read_text())
        end = address + len(data)
        if not data or len(data) & 3 or address & 3 or not 0 <= address < end <= len(image):
            raise ValueError(f'Card boot blob {name} has an invalid image extent')
        if sha(data) != row['sha256']:
            raise ValueError(f'Card boot blob {name} differs from its declared hash')
        if not mods.fits_window(address, end, target['card_regions']):
            raise ValueError(f'Card boot blob {name} is outside the qualified target regions')
        if (not mods.fits_window(address, end, target.get('free_windows', ()))
                and any(address < number(region['end']) and number(region['ram']) < end
                        for region in layout if not region['name'].endswith('BSS (zero)'))):
            raise ValueError(f'Card boot blob {name} overlaps an initialized section')
        if (any(image[address:end])
                or any(address < region['end'] and region['address'] < end for region in reserved)
                or any(address <= word < end for word in protected)):
            raise ValueError(f'Card boot blob {name} overlaps initialized or reserved RAM')
        image[address:end] = data
        label = f'Card boot blob: {name}'
        layout.append(dict(name=label, ram=hex(address), end=hex(end), source=row['file']))
        reserved.append(dict(name=label, address=address, end=end))
        record = dict(name=name, address=hex(address), size=len(data), sha256=row['sha256'], file=row['file'])
        if (redirect := row.get('redirect')) is not None:
            at, old, new = (number(redirect[key]) for key in ('address', 'old', 'new'))
            if (at & 3 or not 0 <= at <= len(image) - 4 or at in redirects or new != address
                    or any(number(region['ram']) <= at < number(region['end'])
                           for region in layout if region['name'].startswith('Card boot blob: '))
                    or struct.unpack_from('<I', image, at)[0] != old):
                raise ValueError(f'Card boot blob {name} redirect does not match at {at:#x}')
            struct.pack_into('<I', image, at, new)
            protected.add(at)
            redirects.add(at)
            record['redirect'] = dict(address=hex(at), old=hex(old), new=hex(new))
        blobs.append(record)
    return RamImage(bytes(image), dict(base.manifest, layout=layout, reserved_ram=reserved,
                                       protected_words=sorted(protected), bytes=len(image),
                                       sha256=sha(image), boot_blobs=blobs))


def _sd_card_dram_header(firmware_id, target, recovery_header):
    """Return the target's selected mod SD card header and the recorded selection."""
    table = target.get('dram_headers')
    if table is None:
        return recovery_header, None
    selection = table['mod_card']
    row = table[selection]
    offset = number(table['image_offset']) + number(row['flash_offset'])
    with registry.source_path(registry.load(firmware_id)).open('rb') as update:
        update.seek(offset)
        header = registry.invert(update.read(0x800))
    if (len(header) != 0x800 or header[:16] != struct.pack('<4I', 0xffffffff, 0, 0x55555555, 0xaaaaaaaa)
            or sha(header) != row['sha256']):
        raise ValueError(f'{firmware_id}: DRAM header {selection} differs from the target record at {offset:#x}')
    return header, selection


def _composed(firmware_id, mod_directory, *, device_selector=None, stock_card=None):
    """One image-mode mod build composed onto the body's boot image: (manifest, card files, recipe,
    target, composition)."""
    manifest = json.loads((Path(mod_directory) / 'manifest.json').read_text())
    if manifest.get('mode') != 'image':
        raise ValueError(f'{mod_directory} is a {manifest.get("mode")!r} build; only image-mode '
                         'builds are composed into an SD card')
    check_stock_selection(firmware_id, device_selector, stock_card)
    declared = manifest.get('device_selector')
    if declared != device_selector or (declared is not None and type(declared) is not int):
        raise ValueError('Mod manifest identifies a different XPP device selector')
    base, files, recipe = base_image(firmware_id, device_selector=device_selector, stock_card=stock_card)
    if device_selector is not None and manifest.get('stock_ffboot_sha256') != base.manifest['sha256']:
        raise ValueError('Mod manifest identifies a different stock ffboot.bin')
    target = load_target(firmware_id, device_selector=device_selector)
    for region in manifest.get('regions', []):
        address, size = number(region['address']), number(region['size'])
        if not mods.fits_window(address, address + size, target['card_regions']):
            raise ValueError(f'Mod region {address:#x}+{size:#x} is outside the qualified target regions')
    base = _with_boot_blobs(base, target)
    result = mods.compose(base, mod_directory, firmware_id, target['firmware_sha256'],
                          free_windows=target.get('free_windows', ()))
    return manifest, files, recipe, target, result


def ffboot_image(firmware_id, mod_directory, *, device_selector=None, stock_card=None):
    """The composed ffboot.bin of one image-mode mod build, as compose_card writes it."""
    return _composed(firmware_id, mod_directory, device_selector=device_selector, stock_card=stock_card)[-1].data


def compose_card(firmware_id, mod_directory, output, *, device_selector=None, stock_card=None, autostart=False):
    """Write ffsys.bin and the composed ffboot.bin for one image-mode mod build."""
    manifest, files, recipe, target, result = _composed(
        firmware_id, mod_directory, device_selector=device_selector, stock_card=stock_card)
    # The audit's entry points and data extents come from the linked ELF the build wrote beside
    # the manifest; a card without them could not be audited.
    elf_path = Path(mod_directory) / 'mods.elf'
    if not elf_path.is_file():
        raise ValueError(f'{mod_directory}: no mods.elf beside the build manifest')
    from . import xpp_stack_gate
    stack_gate = xpp_stack_gate.build_report(firmware_id, mod_directory, device_selector=device_selector)
    if stack_gate['failures']:
        raise ValueError('\n'.join(stack_gate['lines']))
    elf_bytes = elf_path.read_bytes()
    owned_regions = [(number(row['address']), number(row['address']) + number(row['size']))
                     for row in manifest.get('regions', [])
                     if row.get('address') and number(row['size'])]
    region_entries, region_data = region_symbols(elf_bytes, owned_regions) if owned_regions else ([], [])
    region_code = region_code_ranges(elf_bytes, owned_regions) if owned_regions else []
    instruction_spans = region_instruction_spans(elf_bytes, owned_regions) if owned_regions else []
    output = Path(output)
    ffsys, dram_header = _sd_card_dram_header(firmware_id, target, files['ffsys.bin'])
    card = {'ffsys.bin': ffsys, 'ffboot.bin': result.data}
    if autostart:
        if 'xpp_autostart_restore' in manifest.get('symbols', {}):
            raise ValueError('The stock boot restore card requires the ROM button chord')
        from . import xpp_sd_autostart
        facts = xpp_sd_autostart.load_facts(firmware_id)
        card[xpp_sd_autostart.MANIFEST_NAME] = xpp_sd_autostart.sd_card_manifest(result.data, facts)
    output.mkdir(parents=True, exist_ok=False)
    for name, data in card.items():
        (output / name).write_bytes(data)
    audit = manifest.get('audit')
    if audit and audit.get('target'):
        audit = dict(audit)
        target_audit_record = dict(audit['target'])
        defined = set(manifest.get('symbols') or {})
        hook_sites = {number(word['address']) for word in (manifest.get('words') or [])}
        target_audit_record['stock_tailcalls'] = [
            row for row in target_audit_record.get('stock_tailcalls', [])
            if row['symbol'] in defined and number(row['hook_site']) in hook_sites]
        audit['target'] = target_audit_record
    record = dict(schema='xpp-mod-card-v1', firmware_id=firmware_id, firmware_sha256=target['firmware_sha256'],
                  generation=recipe['generation'], accepted=False, camera_actions=0,
                  files={name: dict(bytes=len(data), sha256=sha(data)) for name, data in card.items()},
                  ram_mods=result.manifest['mods'], ram_libs=manifest.get('libs', []), layout=result.manifest['layout'],
                  # The card's audit input: the resolved declarations and the region's entry points
                  # and data extents, as the build manifest holds them (the audit reads them back).
                  audit=audit, regions=manifest.get('regions'),
                  words=manifest.get('words'), symbols=manifest.get('symbols'),
                  region_entries=region_entries, region_data=region_data,
                  region_code=region_code, instruction_spans=instruction_spans, stack_gate=stack_gate)
    if device_selector is not None:
        record.update(device_selector=device_selector, stock_ffboot_sha256=manifest['stock_ffboot_sha256'])
    if dram_header is not None:
        record['dram_header'] = dram_header
    if result.manifest.get('boot_blobs'):
        record['blobs'] = result.manifest['boot_blobs']
    (output / 'manifest.json').write_text(json.dumps(record, indent=2) + '\n')
    return record


# Audit declarations (mod.json "audit"): the UI modes a mod may declare directly,
# and the keys of the declaration object and its entries. Other mode names are
# allowed only inside an exception, where the target's mode table validates them.
UI_MODES = ('REC', 'PLAY', 'SETUP_REC', 'SETUP_PLAY')
AUDIT_KEYS = ('modes', 'persistent_writes', 'stock_reads', 'exceptions', 'rec_menu')
# A library declares only what its own code does: the persistent ranges its stock writers touch
# and its exact stock reads. Modes and exceptions stay an explicit decision of each consumer.
LIBRARY_AUDIT_KEYS = ('persistent_writes', 'stock_reads')
# Who answers MENU in REC: the stock menu (default) or a mod page that leaves it closed.
REC_MENU_OWNERS = ('stock', 'mod-page')
STOCK_READ_KEYS = ('data', 'reader')
EXCEPTION_KEYS = ('id', 'hooks', 'modes', 'purpose')
EXCEPTION_ID = re.compile(r'[a-z0-9]+(?:-[a-z0-9]+)*')
TARGET_AUDIT_KEYS = ('ui_mode', 'modes', 'ui_modes', 'mode_evidence', 'persistent', 'persistent_writers',
                     'current_thread', 'read_sites', 'stock_tailcalls', 'emulator_input_reads',
                     'rec_menu_status', 'updater')
UPDATER_KEYS = ('progress', 'error', 'final', 'disp_back', 'evidence')
EMULATOR_INPUT_READ_KEYS = ('id', 'reader', 'base_pointer', 'offsets', 'condition', 'evidence', 'closes_when')


def request_build(firmware_id, mod_directories, output, *, region='located-0', mode='image', nonce=None,
                  thumb=False, arm_size_policy=False, device_selector=None, stock_card=None, hook_profile=None):
    """Request one XPP Ninja generation and export a writable test copy."""
    from decomp.tools import mod_sd_card_a7, mod_ninja_xpp
    from decomp.tools.ninja_artifacts import clone_generation
    # These are explicit payloads, so a reduced SD card image cannot satisfy the request.
    # The Ninja graph builds the body's target; device_selector and stock_card select the
    # stock boot image when the card is composed (base_image/compose_card below).
    generation = mod_ninja_xpp.build(mod_ninja_xpp.Request(tuple(mod_directories),
        region=region if mode == 'image' else None, mode=mode, nonce=nonce,
        target=firmware_id, library_root=mod_sd_card_a7.LIBS, require_all=True, thumb=thumb,
        arm_size_policy=arm_size_policy, device_selector=device_selector, stock_card=stock_card,
        hook_profile=hook_profile))
    return clone_generation(generation, output)


def load_target(firmware_id, *, device_selector=None):
    target = json.loads(mod_sd_card_a7.target_path(firmware_id, device_selector).read_text())
    entry = registry.load(firmware_id)
    if target['firmware'] != firmware_id or target['firmware_sha256'] != entry['source']['sha256']:
        raise ValueError('Mod target identifies other firmware')
    declared = target.get('device_selector')
    if declared != device_selector or (declared is not None and type(declared) is not int):
        raise ValueError('Mod target identifies a different XPP device selector')
    if device_selector is not None and target.get('name') != firmware_id:
        raise ValueError('Selected mod target name differs from the firmware identity')
    if mod_stock_package.ADDRESSES in target:
        target['symbols'] = mod_stock_package.address_declarations(registry.ROOT, target)
    # Local build experiments only: XPP_UNQUALIFIED_DRAFT_REGIONS=<firmware id> promotes the
    # target's card_regions_draft/card_words_draft (unqualified) so a mod can be compiled and
    # linked before the emulator qualifies a region. Never set it for a card.
    if os.environ.get('XPP_UNQUALIFIED_DRAFT_REGIONS') == firmware_id and not target.get('card_regions'):
        print(f'WARNING: {firmware_id}: using UNQUALIFIED draft card regions and card words', file=sys.stderr)
        target['card_regions'] = target.get('card_regions_draft', [])
        target['card_words'] = target.get('card_words_draft', [])
        target['symbols'] = {**target.get('symbols', {}), **target.get('symbols_draft', {})}
    if not target.get('card_regions'):
        raise ValueError('Mod target has no qualified card region')
    return target


# ----------------------------------------------------------------- audit

def _names(value, what, empty=False):
    """A list of unique nonempty names; `empty` allows an empty list."""
    if (not isinstance(value, list) or (not value and not empty)
            or any(not isinstance(name, str) or not name for name in value)
            or len(set(value)) != len(value)):
        raise ValueError(f'{what} must be a {"possibly empty " if empty else ""}list of unique names')
    return value


def target_audit(target):
    """The target's validated `audit` block as recorded in build manifests: the
    mode byte, the mode name table, the UI mode names a mod may declare and the
    named persistent ranges, with every bound resolved and as hex, and the
    optional per-core current-thread cell. None when the target declares no audit
    block."""
    audit = target.get('audit')
    if audit is None:
        return None
    name = target.get('name', 'target')
    unknown = sorted(set(audit) - set(TARGET_AUDIT_KEYS))
    if unknown:
        raise ValueError(f'{name}: audit has unknown key {unknown[0]!r}')
    modes = audit.get('modes')
    if (not isinstance(modes, dict) or not modes
            or any(not isinstance(value, int) or isinstance(value, bool) for value in modes.values())):
        raise ValueError(f'{name}: audit.modes must map mode names to numbers')
    ui_modes = list(audit.get('ui_modes') or UI_MODES)
    for mode in ui_modes:
        if mode not in modes:
            raise ValueError(f'{name}: audit.ui_modes names {mode!r}, which audit.modes does not define')
    ui_mode = audit.get('ui_mode')
    if not isinstance(ui_mode, dict) or 'address' not in ui_mode:
        raise ValueError(f'{name}: audit.ui_mode needs an address')
    address = number(ui_mode['address'])
    if address <= 0 or address & 3:
        raise ValueError(f'{name}: audit.ui_mode address {ui_mode["address"]!r} is invalid')
    persistent = {}
    rows = audit.get('persistent')
    if not isinstance(rows, dict):
        raise ValueError(f'{name}: audit.persistent must map range names to address and size')
    for range_name, row in rows.items():
        if not isinstance(row, dict) or 'address' not in row or 'size' not in row:
            raise ValueError(f'{name}: audit.persistent[{range_name!r}] needs an address and a size')
        start, size = number(row['address']), number(row['size'])
        if start <= 0 or start & 3 or size <= 0:
            raise ValueError(f'{name}: audit.persistent[{range_name!r}] is invalid')
        persistent[range_name] = dict(start=start, size=size, evidence=row.get('evidence', ''))
    writers = {}
    raw_writers = audit.get('persistent_writers', {})
    if not isinstance(raw_writers, dict):
        raise ValueError(f'{name}: audit.persistent_writers must map stock functions to their ranges')
    for writer, row in raw_writers.items():
        if not isinstance(row, dict) or 'address' not in row or not row.get('ranges'):
            raise ValueError(f'{name}: audit.persistent_writers[{writer!r}] needs an address and ranges')
        writer_address = number(row['address'])
        if writer_address <= 0 or writer_address & 3:
            raise ValueError(f'{name}: audit.persistent_writers[{writer!r}] address is invalid')
        for range_name in row['ranges']:
            if range_name not in persistent:
                raise ValueError(f'{name}: audit.persistent_writers[{writer!r}] names unknown range {range_name!r}')
        writers[writer] = dict(address=writer_address, ranges=list(row['ranges']),
                               evidence=row.get('evidence', ''))
    current_thread = audit.get('current_thread')
    if current_thread is not None:
        if not isinstance(current_thread, dict) or 'address' not in current_thread:
            raise ValueError(f'{name}: audit.current_thread needs an address')
        cell = number(current_thread['address'])
        if cell <= 0 or cell & 3:
            raise ValueError(f'{name}: audit.current_thread address {current_thread["address"]!r} is invalid')
        current_thread = dict(address=cell, evidence=current_thread.get('evidence', ''))
    read_sites = {}
    raw_sites = audit.get('read_sites', {})
    if not isinstance(raw_sites, dict):
        raise ValueError(f'{name}: audit.read_sites must map names to exact reader PCs')
    for site, row in raw_sites.items():
        if (not isinstance(site, str) or not site or site in (target.get('symbols') or {})
                or not isinstance(row, dict) or set(row) != {'addresses', 'evidence'}
                or not isinstance(row['evidence'], str) or not row['evidence'].strip()):
            raise ValueError(f'{name}: audit.read_sites[{site!r}] needs a unique name, addresses and evidence')
        if not isinstance(row['addresses'], list) or not row['addresses']:
            raise ValueError(f'{name}: audit.read_sites[{site!r}] addresses must be a nonempty list')
        addresses = [number(value) for value in row['addresses']]
        if (any(type(value) is not int or not 0 < value < 1 << 32 or value % 4 for value in addresses)
                or len(set(addresses)) != len(addresses)):
            raise ValueError(f'{name}: audit.read_sites[{site!r}] addresses are invalid or duplicated')
        read_sites[site] = dict(addresses=addresses, evidence=row['evidence'])
    stock_tailcalls = []
    raw_tailcalls = audit.get('stock_tailcalls', [])
    if not isinstance(raw_tailcalls, list):
        raise ValueError(f'{name}: audit.stock_tailcalls must be a list')
    tailcall_symbols, tailcall_sites = set(), set()
    required_keys = {'symbol', 'hook_site', 'target', 'continuation', 'evidence'}
    for row in raw_tailcalls:
        if not isinstance(row, dict) or not required_keys <= set(row) <= required_keys | {'continuation_symbol'}:
            raise ValueError(f'{name}: audit.stock_tailcalls entries need symbol, hook_site, target, '
                             'continuation, and evidence, with optional continuation_symbol')
        symbol = row['symbol']
        if not isinstance(symbol, str) or not symbol or symbol in tailcall_symbols:
            raise ValueError(f'{name}: audit.stock_tailcalls symbols must be unique nonempty names')
        hook_site = number(row['hook_site'])
        target_address = number(row['target'])
        continuation = number(row['continuation'])
        if (hook_site <= 0 or hook_site & 3 or target_address <= 0 or target_address & 3
                or continuation != hook_site + 4):
            raise ValueError(f'{name}: audit.stock_tailcalls[{symbol!r}] has invalid addresses')
        if hook_site in tailcall_sites:
            raise ValueError(f'{name}: audit.stock_tailcalls hook sites must be unique')
        evidence = row['evidence']
        if not isinstance(evidence, str) or not evidence.strip():
            raise ValueError(f'{name}: audit.stock_tailcalls[{symbol!r}] needs evidence')
        record = dict(symbol=symbol, hook_site=hook_site, target=target_address,
                      continuation=continuation, evidence=evidence)
        if 'continuation_symbol' in row:
            resume = row['continuation_symbol']
            if not isinstance(resume, str) or not resume.strip() or resume == symbol:
                raise ValueError(f'{name}: audit.stock_tailcalls[{symbol!r}] needs a distinct continuation_symbol')
            record['continuation_symbol'] = resume
        stock_tailcalls.append(record)
        tailcall_symbols.add(symbol)
        tailcall_sites.add(hook_site)
    return dict(ui_mode=dict(address=address, fact=ui_mode.get('fact'), evidence=ui_mode.get('evidence', '')),
                modes=modes, ui_modes=ui_modes, mode_evidence=audit.get('mode_evidence', {}),
                persistent=persistent, persistent_writers=writers, current_thread=current_thread,
                read_sites=read_sites, stock_tailcalls=stock_tailcalls,
                emulator_input_reads=emulator_input_reads(name, audit.get('emulator_input_reads', [])),
                rec_menu_status=rec_menu_status(name, audit.get('rec_menu_status'), persistent),
                updater=updater_scenario(name, audit.get('updater')))


def updater_scenario(name, row):
    """`audit.updater`: what the card-start updater scenario needs from this body, or None when
    the target declares none (the updater check then stays unchecked). `progress` and `error` are
    the stock updater's progress and error reporters (r0 the step or code), `final` the last
    progress step of a complete install, and `disp_back` the ADC channel and sample that hold
    DISP/BACK from power-on, which with the update file on the SD card starts the updater."""
    if row is None:
        return None
    if not isinstance(row, dict) or set(row) != set(UPDATER_KEYS):
        raise ValueError(f'{name}: audit.updater needs exactly {", ".join(UPDATER_KEYS)}')
    progress, error = number(row['progress']), number(row['error'])
    if any(value <= 0 or value & 3 for value in (progress, error)) or progress == error:
        raise ValueError(f'{name}: audit.updater progress and error must be distinct code addresses')
    final = row['final']
    if type(final) is not int or final < 0:
        raise ValueError(f'{name}: audit.updater final must be a progress step number')
    disp_back = row['disp_back']
    if (not isinstance(disp_back, dict) or set(disp_back) != {'channel', 'value'}
            or any(type(disp_back[key]) is not int or disp_back[key] < 0 for key in disp_back)):
        raise ValueError(f'{name}: audit.updater disp_back needs an ADC channel and value')
    if not isinstance(row['evidence'], str) or not row['evidence'].strip():
        raise ValueError(f'{name}: audit.updater needs evidence')
    return dict(progress=progress, error=error, final=final,
                disp_back=dict(disp_back), evidence=row['evidence'])


def rec_menu_status(name, row, persistent):
    """The target's `rec_menu_status`: one persistent byte stock sets while its REC menu is
    open. A card whose mod declares `rec_menu: "mod-page"` keeps the stock menu closed, so in the
    scenario's menu phases this byte alone holds `closed` on the mod card and `open` on the stock
    card (the one-byte rule). None when the target declares none."""
    if row is None:
        return None
    if not isinstance(row, dict) or set(row) != {'address', 'open', 'closed', 'evidence'}:
        raise ValueError(f'{name}: audit.rec_menu_status needs exactly address, open, closed, evidence')
    address = number(row['address'])
    if not any(r['start'] <= address < r['start'] + r['size'] for r in persistent.values()):
        raise ValueError(f'{name}: audit.rec_menu_status address is not in a persistent range')
    values = (row['open'], row['closed'])
    if any(type(v) is not int or not 0 <= v <= 0xff for v in values) or values[0] == values[1]:
        raise ValueError(f'{name}: audit.rec_menu_status open and closed must be distinct bytes')
    if not isinstance(row['evidence'], str) or not row['evidence'].strip():
        raise ValueError(f'{name}: audit.rec_menu_status needs evidence')
    return dict(address=address, open=row['open'], closed=row['closed'], evidence=row['evidence'])


def emulator_input_reads(name, rows):
    """The target's `emulator_input_reads`: stock reads that leave their table only because an
    emulator input differs from the camera (an erased calibration byte, for example).

    Each entry names one stock read instruction (`reader`), the offsets it reads relative to the
    word at `base_pointer`, and the `condition`: the byte at `base_pointer` + `offset` that holds
    `value` only in the emulator. `stock-reads` reports a matching read as UNCHECKED, never as
    passing, and only in a run whose condition byte held that value at its end."""
    if not isinstance(rows, list):
        raise ValueError(f'{name}: audit.emulator_input_reads must be a list')
    resolved, seen = [], set()
    for row in rows:
        if not isinstance(row, dict) or set(row) - set(EMULATOR_INPUT_READ_KEYS):
            raise ValueError(f'{name}: audit.emulator_input_reads entries take {EMULATOR_INPUT_READ_KEYS}')
        ident = row.get('id')
        if not isinstance(ident, str) or not EXCEPTION_ID.fullmatch(ident) or ident in seen:
            raise ValueError(f'{name}: audit.emulator_input_reads needs unique kebab-case ids')
        seen.add(ident)
        offsets, condition = row.get('offsets'), row.get('condition')
        if (not isinstance(offsets, list) or len(offsets) != 2 or not isinstance(condition, dict)
                or set(condition) != {'offset', 'value'} or not row.get('evidence')
                or not row.get('closes_when')):
            raise ValueError(f'{name}: audit.emulator_input_reads[{ident!r}] needs offsets [low, high], '
                             'a condition {offset, value}, evidence and closes_when')
        reader, pointer = number(row.get('reader', 0)), number(row.get('base_pointer', 0))
        low, high = number(offsets[0]), number(offsets[1])
        value = condition['value']
        if (reader <= 0 or reader & 3 or pointer <= 0 or pointer & 3 or not 0 <= low < high
                or not isinstance(value, int) or isinstance(value, bool) or not 0 <= value <= 0xff):
            raise ValueError(f'{name}: audit.emulator_input_reads[{ident!r}] is invalid')
        resolved.append(dict(id=ident, reader=reader, base_pointer=pointer, offsets=[low, high],
                             condition=dict(offset=number(condition['offset']), value=value),
                             evidence=row['evidence'], closes_when=row['closes_when']))
    return resolved


# Modes no exception may name (mod code never runs in the updater or JIG).
NO_EXCEPTION_MODES = ('UPDATE', 'PCUPDATE', 'JIG')


def _target_audit_data(target):
    """The target's audit data, or the empty table a target without one resolves against."""
    return target_audit(target) or dict(ui_mode=dict(address=0), modes={}, ui_modes=list(UI_MODES),
                                        mode_evidence={}, persistent={}, persistent_writers={},
                                        read_sites={}, stock_tailcalls=[])


def declared_ranges(owner, target_data, names):
    """Resolve persistent range names to the manifest rows the audit reads back."""
    writes = []
    for range_name in _names(names, f'{owner}: audit.persistent_writes', empty=True):
        row = target_data['persistent'].get(range_name)
        if row is None:
            known = ', '.join(sorted(target_data['persistent'])) or 'none'
            raise ValueError(f'{owner}: audit.persistent_writes names unknown range {range_name!r} '
                             f'(target ranges: {known})')
        writes.append(dict(name=range_name, start=hex(row['start']), end=hex(row['start'] + row['size'])))
    return writes


def library_audit(name, target, declaration, imports=()):
    """Validate and resolve one linked library's own audit block for the build manifest.

    A library declares the persistent ranges the stock writers its own objects reference touch,
    like a mod, so that a writer only the library calls is attributed to and checked against the
    library once instead of every consumer. Library declarations never carry modes or exceptions.
    Returns the record the manifest keeps: its ranges and the writer imports its own objects
    resolve, each with the ranges it has not declared."""
    owner = f'library {name}'
    if declaration is None:
        declaration = {}
    if not isinstance(declaration, dict):
        raise ValueError(f'{owner}: audit must be an object')
    unknown = sorted(set(declaration) - set(LIBRARY_AUDIT_KEYS))
    if unknown:
        raise ValueError(f'{owner}: audit has unknown key {unknown[0]!r} '
                         f'(use {", ".join(LIBRARY_AUDIT_KEYS)})')
    target_data = _target_audit_data(target)
    writes = declared_ranges(owner, target_data, declaration.get('persistent_writes', []))
    return dict(name=name, persistent_writes=writes,
                writer_calls=writer_calls(target_data, imports, {row['name'] for row in writes}))


def resolve_audit(spec, target, hooks, defined, symbols, imports=(), *, discarded=None):
    """Validate and resolve one mod's mod.json `audit` declarations.

    hooks: {stock symbol: address} of the hook records of this mod and the libraries it links.
    defined: {symbol: ELF symbol type} of the symbols its own objects and linked libraries define.
    symbols: the linked ELF's global symbols ({name: {value, size, type}}).
    imports: the target symbols its own objects reference. A linked library's writers are its own
    declarations (`library_audit`), not this mod's.
    discarded: sizes of uniquely defined library objects removed by the linker. Validate the
    declaration against the input size and omit the read because it has no linked address.
    Returns the resolved declaration recorded in the build manifest."""
    name = spec.get('name') or 'mod'
    target_data = _target_audit_data(target)
    declared = spec.get('audit')
    if declared is None:
        return dict(name=name, modes=list(target_data['ui_modes']), persistent_writes=[],
                    stock_reads=[], exceptions=[],
                    writer_calls=writer_calls(target_data, imports, set()))
    if not isinstance(declared, dict):
        raise ValueError(f'{name}: audit must be an object')
    unknown = sorted(set(declared) - set(AUDIT_KEYS))
    if unknown:
        raise ValueError(f'{name}: audit has unknown key {unknown[0]!r} (use {", ".join(AUDIT_KEYS)})')
    modes = _names(declared.get('modes', target_data['ui_modes']), f'{name}: audit.modes', empty=True)
    for mode in modes:
        if mode not in target_data['ui_modes']:
            raise ValueError(f'{name}: audit.modes names {mode!r}, which is not a UI mode '
                             f'({", ".join(target_data["ui_modes"])}); only an exception may name other modes')
    writes = declared_ranges(name, target_data, declared.get('persistent_writes', []))
    reads = []
    stock_symbols = target.get('symbols') or {}
    if target.get('symbol_map'):
        # A generated target names its stock symbols through its symbol map; a hand-qualified one
        # with a symbol map (the X-S10 3.11) adds its own `symbols`, as the link does.
        from decomp.tools import mod_port
        stock_symbols = {**{name: hex(address) for name, address in mod_port.stock_symbols(target).items()},
                         **stock_symbols}
    raw_reads = declared.get('stock_reads', [])
    if not isinstance(raw_reads, list):
        raise ValueError(f'{name}: audit.stock_reads must be a list')
    for item in raw_reads:
        if (not isinstance(item, dict) or not set(STOCK_READ_KEYS) <= item.keys()
                or item.keys() - {*STOCK_READ_KEYS, 'offsets', 'stride'}):
            raise ValueError(f'{name}: audit.stock_reads entries need data and reader '
                             'with optional offsets and stride')
        data, reader = item['data'], item['reader']
        if (not isinstance(data, str) or not data or not isinstance(reader, str) or not reader):
            raise ValueError(f'{name}: audit.stock_reads needs a data symbol and a reader symbol')
        site = target_data.get('read_sites', {}).get(reader)
        if reader not in stock_symbols and site is None:
            raise ValueError(f'{name}: audit.stock_reads reader {reader!r} is not a target symbol')
        if data not in defined:
            raise ValueError(f'{name}: audit.stock_reads data {data!r} is not defined by this mod or its libraries')
        if defined[data] != 'STT_OBJECT':
            raise ValueError(f'{name}: audit.stock_reads data {data!r} is not a data symbol')
        info = symbols.get(data)
        size = info['size'] if info is not None else (discarded or {}).get(data, 0)
        if size <= 0:
            raise ValueError(f'{name}: audit.stock_reads data {data!r} has no linked data range')
        offsets = item.get('offsets', [0, size])
        stride = item.get('stride', size)
        if ('stride' in item and 'offsets' not in item
                or not isinstance(offsets, list) or len(offsets) != 2
                or any(type(offset) is not int for offset in offsets)
                or type(stride) is not int
                or not 0 <= offsets[0] < offsets[1] <= stride <= size
                or size % stride):
            raise ValueError(f'{name}: audit.stock_reads offsets must fit inside the data symbol '
                             'or a stride that evenly divides its size')
        if info is None:
            continue
        low, high = offsets
        base = info['value']
        for reader_address in (site['addresses'] if site is not None else [number(stock_symbols[reader])]):
            for row in range(0, size, stride):
                reads.append(dict(data=data, data_start=hex(base + row + low),
                                  data_end=hex(base + row + high),
                                  reader=reader, reader_address=hex(reader_address)))
    exceptions, ids = [], set()
    raw_exceptions = declared.get('exceptions', [])
    if not isinstance(raw_exceptions, list):
        raise ValueError(f'{name}: audit.exceptions must be a list')
    for item in raw_exceptions:
        if not isinstance(item, dict) or set(item) != set(EXCEPTION_KEYS):
            raise ValueError(f'{name}: audit.exceptions entries need exactly '
                             f'{", ".join(EXCEPTION_KEYS)}')
        exception_id, purpose = item['id'], item['purpose']
        if not isinstance(exception_id, str) or not EXCEPTION_ID.fullmatch(exception_id):
            raise ValueError(f'{name}: audit exception id {exception_id!r} is not kebab-case')
        if exception_id in ids:
            raise ValueError(f'{name}: audit exception id {exception_id!r} appears twice')
        ids.add(exception_id)
        if not isinstance(purpose, str) or not purpose.strip():
            raise ValueError(f'{name}: audit exception {exception_id} has an empty purpose')
        exception_modes = _names(item['modes'], f'{name}: audit exception {exception_id} modes')
        for mode in exception_modes:
            if mode not in target_data['modes']:
                raise ValueError(f'{name}: audit exception {exception_id} names unknown mode {mode!r}')
            if mode in NO_EXCEPTION_MODES:
                raise ValueError(f'{name}: audit exception {exception_id} names {mode}: mod code never '
                                 f'runs in the updater or JIG')
        resolved = []
        for hook in _names(item['hooks'], f'{name}: audit exception {exception_id} hooks'):
            if hook not in stock_symbols:
                raise ValueError(f'{name}: audit exception {exception_id} names {hook!r}, '
                                 f'which is not a target symbol')
            if hook not in hooks:
                raise ValueError(f'{name}: audit exception {exception_id} names {hook!r}, '
                                 f'which is not a hook of this mod or a library it links')
            resolved.append(dict(name=hook, address=hex(hooks[hook])))
        exceptions.append(dict(id=exception_id, hooks=resolved, modes=exception_modes, purpose=purpose))
    rec_menu = declared.get('rec_menu', 'stock')
    if rec_menu not in REC_MENU_OWNERS:
        raise ValueError(f'{name}: audit.rec_menu must be one of {", ".join(REC_MENU_OWNERS)}')
    # Only a mod page is recorded, so manifests of mods that leave MENU to stock stay unchanged.
    owner = {} if rec_menu == 'stock' else dict(rec_menu=rec_menu)
    return dict(name=name, modes=modes, persistent_writes=writes, stock_reads=reads,
                exceptions=exceptions, **owner,
                writer_calls=writer_calls(target_data, imports, {row['name'] for row in writes}))


def writer_calls(target_data, imports, declared):
    """The target's persistent writers a mod references, with the ranges it has not declared."""
    rows = []
    for writer, row in sorted((target_data.get('persistent_writers') or {}).items()):
        if writer in imports:
            rows.append(dict(name=writer, address=hex(row['address']), ranges=row['ranges'],
                             undeclared=[name for name in row['ranges'] if name not in declared]))
    return rows


def region_symbols(elf_bytes, ranges):
    """Entry points of a mod region's functions and the extents of its data objects.

    Returns sorted unique FUNC addresses and [start, end) ranges of OBJECT symbols whose starts
    fall within any owned card region, including the data region."""
    from elftools.elf.elffile import ELFFile
    table = ELFFile(io.BytesIO(elf_bytes)).get_section_by_name('.symtab')
    entries, data = [], []
    for symbol in (table.iter_symbols() if table else ()):
        value, size, kind = symbol['st_value'], symbol['st_size'], symbol['st_info']['type']
        address = value & ~1 if kind == 'STT_FUNC' else value
        if not symbol.name or not any(low <= address < high for low, high in ranges):
            continue
        if kind == 'STT_FUNC':
            entries.append(value)
        elif kind == 'STT_OBJECT' and size:
            high = next(end for low, end in ranges if low <= value < end)
            data.append([value, min(value + size, high)])
    return sorted(set(entries)), sorted(data)


def region_code_ranges(elf_bytes, owned_ranges):
    """[start, end) ranges of the immutable code and read-only data sections."""
    from elftools.elf.elffile import ELFFile
    elf = ELFFile(io.BytesIO(elf_bytes))
    code_ranges = []
    for name in ('.text', '.rodata', '.x70mod.data_region', '.xpp.stock_veneers', '.x70mod.cold_text',
                 '.x70mod.data_text'):
        section = elf.get_section_by_name(name)
        if section is not None and section['sh_size']:
            section_low, section_high = section['sh_addr'], section['sh_addr'] + section['sh_size']
            for low, high in owned_ranges:
                start, end = max(section_low, low), min(section_high, high)
                if start < end:
                    code_ranges.append([start, end])
    return sorted(code_ranges)


def region_instruction_spans(elf_bytes, owned_ranges):
    """Executable A32 and Thumb spans, excluding ELF-mapped literal data."""
    from elftools.elf.elffile import ELFFile
    elf = ELFFile(io.BytesIO(elf_bytes))
    mappings = {}
    for symbol in elf.get_section_by_name('.symtab').iter_symbols():
        state = symbol.name.split('.', 1)[0]
        section = symbol['st_shndx']
        if state in ('$a', '$t', '$d') and isinstance(section, int):
            mappings.setdefault(section, {})[symbol['st_value']] = state
    spans = []
    for index, markers in mappings.items():
        section = elf.get_section(index)
        if not section['sh_flags'] & 4:  # SHF_EXECINSTR
            continue
        starts = sorted(markers)
        ends = starts[1:] + [section['sh_addr'] + section['sh_size']]
        for low, high in zip(starts, ends):
            state = markers[low]
            if state == '$d':
                continue
            for start, end in owned_ranges:
                if max(start, low) < min(end, high):
                    spans.append([max(start, low), min(end, high), state == '$t'])
    return sorted(spans)


def _pattern(lo, hi):
    import numpy as np
    return (np.arange(lo, hi, 4, dtype=np.uint64).astype(np.uint32) ^ np.uint32(PATTERN))


def qualify(firmware_id, lo, hi, *, on_progress=None):
    """Pattern survival of [lo, hi) through a strict cold boot, REC, one shot, playback and REC."""
    import numpy as np
    from fujimod.emulator.board import make_board
    from emulator.boards.boot_profile import resolve_boot
    from tools.emulator.prepare.xpp import graph_definition
    if lo % GRANULE or hi % GRANULE or hi <= lo:
        raise ValueError('Qualification range must be 64 KiB aligned')
    entry = registry.load(firmware_id)
    facts = json.loads(stock_facts.firmware_file(entry, 'facts.json').read_text())['facts']
    ui_mode, modes = facts['ui_mode']['value'], facts['ui_modes']['value']
    from emulator.viewer.camera_catalog import CameraCatalog
    from emulator.viewer.xpp.walkthrough import gpio_lines
    # The body's shutter, PLAY and focus selector lines, as its walkthrough catalog declares them.
    lines, focus = gpio_lines(CameraCatalog.load(firmware_id, entry=entry).data['inputs'])
    shutter_s1, shutter_s2, play = lines['shutter_half'], lines['shutter_full'], lines['playback']
    definition, assets, _ = graph_definition(resolve_boot(firmware_id), storage_profile='profile',
                                             camera_settings=ui_settings(firmware_id))
    board = make_board(definition, assets)
    try:
        board.set_execution_policy('exact')
        expected = _pattern(lo, hi)
        chunk = 0x1000000
        for at in range(lo, hi, chunk):
            n = min(chunk, hi - at)
            board.write_physical(at, expected[(at - lo) // 4:(at - lo + n) // 4].tobytes())
        for bank, pin, high in focus['mf']:
            board.native.xpp_gpio_input('gpio', bank, pin, high)
        trace = []

        def run(instructions):
            for _ in range(instructions // 10_000_000):
                board.run(10_000_000)
                board.native.take_frames()
                if board.failure is not None:
                    raise RuntimeError(f'Strict qualification run failed: {board.failure}')

        def mode():
            return board.read_memory(ui_mode, 1, 0)[0]

        def gpio(line, high):
            board.native.xpp_gpio_input('gpio', *line, high)

        while mode() != modes['rec']:
            if board.instructions > 600_000_000:
                raise RuntimeError('REC not reached')
            run(10_000_000)
        run(200_000_000)
        trace.append(dict(step='rec', instructions=board.instructions, mode=mode()))
        gpio(shutter_s1, False)
        run(20_000_000)
        gpio(shutter_s2, False)
        run(400_000_000)
        gpio(shutter_s2, True)
        gpio(shutter_s1, True)
        run(600_000_000)
        trace.append(dict(step='shot', instructions=board.instructions, mode=mode()))
        # PLAY enters playback; a shutter half press returns to REC.
        for step, line in (('play', play), ('rec-again', shutter_s1)):
            gpio(line, False)
            run(40_000_000)
            gpio(line, True)
            run(400_000_000)
            trace.append(dict(step=step, instructions=board.instructions, mode=mode()))
        if [t['mode'] for t in trace] != [modes['rec'], modes['rec'], modes['play'], modes['rec']]:
            raise RuntimeError('Qualification run did not pass REC, shot, playback and REC: ' + json.dumps(trace))
        got = np.concatenate([np.frombuffer(bytes(board.read_physical(at, min(chunk, hi - at))), dtype=np.uint32)
                              for at in range(lo, hi, chunk)])
    finally:
        board.close()
    intact = (got == expected).reshape(-1, GRANULE // 4).all(axis=1).tolist()
    runs, start = [], None
    for index, value in enumerate(intact + [False]):
        if value and start is None:
            start = index
        elif not value and start is not None:
            runs.append(dict(address=lo + start * GRANULE, size=(index - start) * GRANULE))
            start = None
    return dict(firmware_id=firmware_id, firmware_sha256=entry['source']['sha256'], range=[lo, hi],
                granule=GRANULE, trace=trace, intact=runs)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest='command', required=True)
    q = sub.add_parser('qualify')
    q.add_argument('firmware')
    q.add_argument('low', type=lambda v: int(v, 0))
    q.add_argument('high', type=lambda v: int(v, 0))
    b = sub.add_parser('build')
    b.add_argument('firmware')
    b.add_argument('mods', type=Path, nargs='+')
    b.add_argument('output', type=Path)
    b.add_argument('--region', default='located-0')
    c = sub.add_parser('card')
    c.add_argument('firmware')
    c.add_argument('mod_build', type=Path)
    c.add_argument('output', type=Path)
    for command in (b, c):
        command.add_argument('--device-selector', type=int)
        command.add_argument('--stock-card', type=Path, help='verified stock startup directory for the selector')
    c.add_argument('--autostart', action='store_true', help='write FFAUTO.BIN for normal power-on')
    args = parser.parse_args(argv)
    if args.command == 'qualify':
        result = qualify(args.firmware, args.low, args.high)
        print(json.dumps(dict(result, intact=[dict(address=hex(r['address']), size=hex(r['size']))
                                              for r in result['intact']]), indent=2))
    elif args.command == 'build':
        print(json.dumps(request_build(args.firmware, args.mods, args.output, region=args.region,
                                       device_selector=args.device_selector, stock_card=args.stock_card),
                         indent=2, default=str))
    else:
        print(json.dumps(compose_card(args.firmware, args.mod_build, args.output,
                                      device_selector=args.device_selector, stock_card=args.stock_card,
                                      autostart=args.autostart), indent=2, default=str))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
