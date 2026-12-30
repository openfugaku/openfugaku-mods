"""X-Processor 4 mods on FujiMod's SD card: composition and delivery.

The SD card (`fujimod.recovery.build`) uses `ffinit.bin` and `ffboot.bin` (and optional
`ffdata.bin` if present). A mod build in image mode places its region in a qualified
RAM range and patches stock words; the shared composer (`tools.sd_boot.mods.compose`)
checks both against the SD card image.

Dual-boot on X-Processor 4 uses `ffinit.bin` to prepare DRAM and load `ffboot.bin`.
The payload length and CRC32 of the composed `ffboot.bin` are patched into the
`ffinit_config` header in `ffinit.bin`. `--sd-card-read fast` selects FFINIT's
fast FFBOOT read (CMD18 with SDMA, the CRC32 overlapping the read, boot ROM
fallback); with `--packing packed` FFINIT also performs the packed stage
itself with the I-cache on. An X-T3 with both reaches live view in about 5 s;
the boot ROM read takes about 35 s to the green LED.
"""
import argparse
import io
import json
from pathlib import Path
import struct
import tempfile
import zlib

from tools import firmware_registry as registry
from .image import sha

DMA_IRQ_TARGET_PATCH = (0x013e67a0, 0x00000002, 0x00000001)


XT3_PRODUCTION_BOOT_PATCHES = [
    # 1. Flash-init returns 0 immediately (does not wait for NOR flash ready)
    (0x6df0, 0xe3500001, 0xe3a00000),  # cmp r0, #1 -> mov r0, #0
    (0x6df4, 0x8a000081, 0xe12fff1e),  # bhi #0x7000 -> bx lr
    # 2. Skip DMA BSS clear initialization and infinite wait loop at 0x72c / 0x734
    (0x714, 0xe3a02000, 0xea000007),   # mov r2, #0 -> b #0x738
]


XT3_STATIC_BOOT_PATCHES = [
    # 1. Flash-init returns 0 immediately (does not wait for NOR flash ready)
    (0x6df0, 0xe3500001, 0xe3a00000),  # cmp r0, #1 -> mov r0, #0
    (0x6df4, 0x8a000081, 0xe12fff1e),  # bhi #0x7000 -> bx lr
    # 2. Skip DMA BSS clear initialization and infinite wait loop at 0x72c / 0x734
    (0x714, 0xe3a02000, 0xea000007),   # mov r2, #0 -> b #0x738
    # 3. Skip loader four-core barrier
    (0x7a0, 0xe5923004, 0xea000007),    # ldr r3, [r2, #4] -> b #0x7c4
    # 5. Skip kernel four-core barrier before entering ThreadX scheduler
    (0x41fe0, 0x1afffff8, 0xe1a00000),  # bne #0x41fc8 -> nop
    # 9. Exception Abort Trap probes: low vectors and 0x57ae4/0x57a54 -> 0x3fec0 (BLINKING RED)
    (0x40, 0xeafffffe, 0xea00ff9e),     # early vector 0x04 undef -> b #0x3fec0
    (0x48, 0xeafffffe, 0xea00ff9c),     # early vector 0x0c prefetch abort -> b #0x3fec0
    (0x50, 0xeafffffe, 0xea00ff9a),     # early vector 0x10 data abort -> b #0x3fec0
    (0x57ae4, 0xeafffffe, 0xeaffa0f5),  # late abort spinloop -> b #0x3fec0
    (0x57a54, 0xe92d4800, 0xeaffa119),  # late unhandled abort entry -> b #0x3fec0
    (0x3fec0, 0xffffffff, 0xe3010380),  # movw r0, #0x1380
    (0x3fec4, 0xffffffff, 0xe34f0ff4),  # movt r0, #0xfff4
    (0x3fec8, 0xffffffff, 0xe3001004),  # movw r1, #0x0004
    (0x3fecc, 0xffffffff, 0xe340100c),  # movt r1, #0x000c (Red ON)
    (0x3fed0, 0xffffffff, 0xe3003000),  # movw r3, #0x0000
    (0x3fed4, 0xffffffff, 0xe340300c),  # movt r3, #0x000c (Red OFF)
    (0x3fed8, 0xffffffff, 0xe5801000),  # str r1, [r0]
    (0x3fedc, 0xffffffff, 0xe3a02601),  # mov r2, #0x100000 (delay)
    (0x3fee0, 0xffffffff, 0xe2522001),  # subs r2, r2, #1
    (0x3fee4, 0xffffffff, 0x1afffffd),  # bne #0x3fee0
    (0x3fee8, 0xffffffff, 0xe5803000),  # str r3, [r0]
    (0x3feec, 0xffffffff, 0xe3a02601),  # mov r2, #0x100000 (delay)
    (0x3fef0, 0xffffffff, 0xe2522001),  # subs r2, r2, #1
    (0x3fef4, 0xffffffff, 0x1afffffd),  # bne #0x3fef0
    (0x3fef8, 0xffffffff, 0xeafffff6),  # b #0x3fed8
]


def stock_image(name: str) -> bytes:
    """The unpatched stock recovery SD card ffboot.bin image bytes of a firmware id or card target name."""
    firmware_id = firmware_of(name)
    if not _has_recovery_recipe(firmware_id):
        return _stock_ram_image(firmware_id).data
    base, _, _ = base_image(firmware_id, boot_patches=[], sd_card_read='rom')
    return base.data


def _build_xt3_511_boot_patches(variant: str = 'monitor', probes=None, probes_path=None):
    from .xp4_monitor import Probe, build_monitor_patches
    stock_ram = stock_image('xt3-511')
    if variant == 'production':
        patches = list(XT3_PRODUCTION_BOOT_PATCHES)
        for offset, expected_old, _ in patches:
            stock_val, = struct.unpack_from('<I', stock_ram, offset)
            if stock_val != expected_old:
                raise ValueError(
                    f"Boot patch old value mismatch at {offset:#x}: expected {expected_old:#x}, found {stock_val:#x}"
                )
        patches.sort(key=lambda t: t[0])
        return patches

    static_patches = list(XT3_STATIC_BOOT_PATCHES)
    if variant in ('monitor-3core', 'monitor-3core-irq2'):
        static_patches = [p for p in static_patches if p[0] != 0x41fe0]
        stock_41fd4, = struct.unpack_from('<I', stock_ram, 0x41fd4)
        if stock_41fd4 != 0xe593200c:
            raise ValueError(
                f"Kernel barrier at 0x41fd4 holds 0x{stock_41fd4:08x}, expected stock 0xe593200c"
            )
        static_patches.append((0x41fd4, 0xe593200c, 0xe3a02000))

    monitor_patches = build_monitor_patches(
        probes=probes,
        probes_path=probes_path,
        stock_image=stock_ram,
        non_replaced_patches={addr for addr, _, _ in static_patches},
        variant=variant,
    )
    patches = list(static_patches) + list(monitor_patches)
    patches.sort(key=lambda t: t[0])
    return patches


def boot_patches_for(firmware_id: str, variant: str | None = None, probes=None, probes_path=None):
    """Return boot patches for a given firmware and routing variant.

    variant may be 'monitor' (default), 'core-test', 'monitor-core0', 'monitor-rdv-fix', 'monitor-dma-irq0', 'monitor-3core', 'monitor-3core-irq2', or 'production' for xt3-511.
    """
    if firmware_id == 'xt3-511':
        return _build_xt3_511_boot_patches(variant=variant or 'monitor', probes=probes, probes_path=probes_path)
    return list(XP4_BOOT_PATCHES.get(firmware_id, []))


class _BootPatchesDict(dict):
    """Dictionary of boot patches with lazy generation for xt3-511 monitor patches."""
    def __init__(self, *args, **kwargs):
        super().__init__(*args, **kwargs)
        self._factories = {'xt3-511': lambda: boot_patches_for('xt3-511', 'monitor')}

    def _ensure_loaded(self, key):
        if key in self._factories and not super().__contains__(key):
            super().__setitem__(key, self._factories[key]())

    def __getitem__(self, key):
        self._ensure_loaded(key)
        return super().__getitem__(key)

    def get(self, key, default=None):
        self._ensure_loaded(key)
        return super().get(key, default)

    def __contains__(self, key):
        return key in self._factories or super().__contains__(key)

    def __iter__(self):
        for k in self._factories:
            self._ensure_loaded(k)
        return super().__iter__()

    def keys(self):
        for k in self._factories:
            self._ensure_loaded(k)
        return super().keys()

    def values(self):
        for k in self._factories:
            self._ensure_loaded(k)
        return super().values()

    def items(self):
        for k in self._factories:
            self._ensure_loaded(k)
        return super().items()

    def __len__(self):
        for k in self._factories:
            self._ensure_loaded(k)
        return super().__len__()


XP4_BOOT_PATCHES = _BootPatchesDict({
    'xt30-201': [
        (0x6ea8, 0xe3500001, 0xe3a00000),  # cmp r0, #1 -> mov r0, #0
        (0x6eac, 0x8a00009f, 0xe12fff1e),  # bhi #0x7130 -> bx lr
        (0x720, 0xe3a02000, 0xea000007),   # mov r2, #0 -> b #0x744
        # The four-core barriers at 0x7ac (loader) and 0x41fe0 (kernel) stay stock. With 0x7ac skipped, a
        # cold boot with an AF lens attached hangs on the camera, and the boot ROM start stops before REC in
        # the emulator.
    ],
})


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


def region_symbols(elf_bytes, low, high):
    """Entry points of a mod region's functions and the extents of its data objects.

    Returns sorted unique FUNC addresses and [start, end) ranges of OBJECT symbols with a size
    inside [low, high)."""
    from elftools.elf.elffile import ELFFile
    table = ELFFile(io.BytesIO(elf_bytes)).get_section_by_name('.symtab')
    entries, data = [], []
    for symbol in (table.iter_symbols() if table else ()):
        value, size, kind = symbol['st_value'], symbol['st_size'], symbol['st_info']['type']
        if not symbol.name or not low <= value < high:
            continue
        if kind == 'STT_FUNC':
            entries.append(value)
        elif kind == 'STT_OBJECT' and size:
            data.append([value, min(value + size, high)])
    return sorted(set(entries)), sorted(data)


def region_code_ranges(elf_bytes, low, high):
    """[start, end) of the region's .text, .rodata and text region sections, which a run must not change."""
    from elftools.elf.elffile import ELFFile
    from decomp.tools.mod_sd_card_a7 import TEXT_REGION_SECTION
    elf = ELFFile(io.BytesIO(elf_bytes))
    ranges = []
    for name in ('.text', '.rodata', TEXT_REGION_SECTION):
        section = elf.get_section_by_name(name)
        if section is not None and section['sh_size']:
            start = max(section['sh_addr'], low)
            end = min(section['sh_addr'] + section['sh_size'], high)
            if start < end:
                ranges.append([start, end])
    return sorted(ranges)


def card_target_name(name):
    """The SD card target for a firmware id or target name: `targets/NAME.json` when it is an XP4
    target, else `targets/NAME-xp4.json`. A firmware whose own target is another backend keeps
    its XP4 card target beside it (the X-Pro3 2.00: `xpro3-200.json` is the emulator-only arm32
    target, `xpro3-200-xp4.json` the card's)."""
    for stem in (name, f'{name}-xp4'):
        path = registry.ROOT / 'decomp/mods/targets' / f'{stem}.json'
        if path.is_file() and json.loads(path.read_text()).get('backend') == 'xp4':
            return stem
    return name


def firmware_of(name):
    """The firmware id of a firmware id or target name (`xpro3-200-xp4` is the X-Pro3 2.00)."""
    path = registry.ROOT / 'decomp/mods/targets' / f'{name}.json'
    return json.loads(path.read_text()).get('firmware', name) if path.is_file() else name


def load_target(name):
    """Read and validate the SD card target of an X-Processor 4 firmware id or target name."""
    stem = card_target_name(name)
    target = json.loads((registry.ROOT / 'decomp/mods/targets' / f'{stem}.json').read_text())
    if (stem not in (target['firmware'], f"{target['firmware']}-xp4")
            or target['firmware_sha256'] != registry.load(target['firmware'])['source']['sha256']):
        raise ValueError('Mod target identifies other firmware')
    if not target.get('card_regions'):
        raise ValueError('Mod target has no qualified SD card region')
    # A free window lets a card region cover a stock section the firmware never uses (the X-S10's module 4):
    # composition then skips the initialized-RAM check there, so each window must lie in a qualified card
    # region and name its evidence.
    from . import mods

    for window in target.get('free_windows', ()):
        low, size = number(window['address']), number(window['size'])
        if size <= 0 or not window.get('evidence') or not mods.fits_window(low, low + size, target['card_regions']):
            raise ValueError(f'Mod target free window {low:#x}+{size:#x} needs evidence and a qualified card region')
    return target


def card_free_windows(firmware_id):
    """The checked free windows of an X-Processor 4 firmware's mod target (load_target), else none: the release
    card builder (card.build) composes with them as compose_sd_card does."""
    if registry.load(firmware_id).get('generation', {}).get('processor') != 'X-Processor 4':
        return ()
    path = registry.ROOT / 'decomp/mods/targets' / f'{card_target_name(firmware_id)}.json'
    if not path.is_file() or json.loads(path.read_text()).get('backend') != 'xp4':
        return ()
    return tuple(load_target(firmware_id).get('free_windows', ()))


def base_image(firmware_id, *, boot_patches=None, variant=None, probes=None, probes_path=None,
               sd_card_read):
    """The SD card's `ffboot.bin` as a composable RAM image with its load layout."""
    from fujimod import recovery
    entry = registry.load(firmware_id)
    if entry.get('generation', {}).get('processor') != 'X-Processor 4':
        raise ValueError(f'{firmware_id} is not an X-Processor 4 firmware')
    source = registry.source_path(entry).read_bytes()
    recipe = recovery.recipe(firmware_id)
    if recipe['generation'] != 'xp4':
        raise ValueError('Recovery recipe is not the X-Processor 4 SD card')
    plain = recovery.transform(registry.invert(source), recipe['plan'])
    files = recovery.build(firmware_id, source, sd_card_read=sd_card_read)
    card = bytearray(files['ffboot.bin'])
    if len(card) != len(plain.data):
        raise ValueError('SD card image and section layout differ in size')
    if boot_patches is None:
        boot_patches = boot_patches_for(firmware_id, variant=variant, probes=probes, probes_path=probes_path)
    for offset, old_val, new_val in boot_patches:
        current_le, = struct.unpack_from('<I', card, offset)
        current_be, = struct.unpack_from('>I', card, offset)
        if old_val not in (current_le, current_be):
            raise ValueError(f'Boot patch old value mismatch at {offset:#x}: expected {old_val:#x}, found {current_le:#x}')
        struct.pack_into('<I', card, offset, new_val)
    if boot_patches:
        files['ffboot.bin'] = bytes(card)
    card = bytes(card)
    manifest = dict(plain.manifest, bytes=len(card), sha256=sha(card))
    manifest['reserved_ram'] = [dict(name='SD card builder change', address=lo, end=hi)
                                for lo, hi in _changed_ranges(plain.data, card)]
    manifest['protected_words'] = [number(e['address']) for e in recipe['plan']['edits']]
    for offset, _, _ in boot_patches:
        if offset not in manifest['protected_words']:
            manifest['protected_words'].append(offset)
    return recovery.RamImage(card, manifest), files, recipe


def bound_ffinit(firmware_id, ffinit, boot_data, packing_record, sd_card_read):
    """`ffinit` with the composed FFBOOT's length and CRC32 in `ffinit_config`.
    A fast-read FFINIT also records a packed FFBOOT's stage, so FFINIT
    expands the image itself with the I-cache on."""
    from . import xp4_sd_autostart

    init = bytearray(xp4_sd_autostart.bind_ffboot(ffinit, boot_data))
    if sd_card_read == 'fast' and packing_record is not None:
        from fujimod import recovery
        from . import sd_boot_v1_packed
        _, symbols = sd_boot_v1_packed.stage()
        header = symbols['packed_scratch']
        if [symbols[name] for name in sd_boot_v1_packed.HEADER] != list(range(header, header + 32, 4)):
            raise ValueError("Packed-image stage header is not FFINIT's eight consecutive words")
        stage = packing_record['stage']
        init = recovery.bind_sd_card_packed_stage(
            firmware_id, bytes(init), address=stage['address'], header=header,
            records=symbols['packed_records'], size=stage['size'])
    return bytes(init)


SD_AUTOSTART_SETTINGS = {'install': {'enabled': True}, 'remove': {'enabled': False}, 'rescue': {'restore': True}}
# The rescue SD card's copy of the stock block 0, which sd-autostart's restore writes back.
RESCUE_BLOCK = 'FUJIMOD/BLOCK0.BIN'
# The flash loader checks the installed firmware's identity before it boots it. The rescue SD card's
# does not check `header`, the first 2 KiB of block 0, the part an interrupted install damages.
RESCUE_SKIPS_IDENTITY = ('header',)


def _validate_sd_autostart(sd_autostart):
    if sd_autostart is not None and sd_autostart not in SD_AUTOSTART_SETTINGS:
        raise ValueError(f'Unknown sd_autostart {sd_autostart!r}; expected install, remove or rescue')


def _write_sd_autostart_setting(output, sd_autostart, firmware_id):
    """Write FUJIMOD/SETTINGS.JSN on the SD card when sd_autostart is explicitly requested. The rescue
    SD card also gets FUJIMOD/BLOCK0.BIN, the stock block 0 of `firmware_id` from its update: its
    bytes are the firmware's, so the card is built from the owner's own update and never published."""
    _validate_sd_autostart(sd_autostart)
    if sd_autostart is None:
        return
    if sd_autostart == 'rescue':
        from . import xp4_sd_autostart
        block = xp4_sd_autostart.stock_block(firmware_id)
        path = Path(output) / RESCUE_BLOCK
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(block)
    settings_path = Path(output) / 'FUJIMOD' / 'SETTINGS.JSN'
    settings_path.parent.mkdir(parents=True, exist_ok=True)
    if settings_path.is_file():
        data = json.loads(settings_path.read_text())
        if not isinstance(data, dict):
            raise ValueError(f'{settings_path} must contain a JSON object')
    else:
        data = {}
    data['sd_autostart'] = dict(SD_AUTOSTART_SETTINGS[sd_autostart])
    settings_path.write_text(json.dumps(data) + '\n')


def compose_sd_card(firmware_id, mod_directory, output, *, packing=None, variant=None, boot_patches=None, probes=None, probes_path=None,
                    sd_card_read, sd_autostart=None):
    """Write ffinit.bin and the composed ffboot.bin (and ffdata.bin if present) for one mod build, or with no mods."""
    _validate_sd_autostart(sd_autostart)
    base, files, recipe = base_image(firmware_id, boot_patches=boot_patches, variant=variant, probes=probes, probes_path=probes_path,
                                     sd_card_read=sd_card_read)
    target = load_target(firmware_id)

    is_no_mods = mod_directory is None or str(mod_directory).lower() == 'none'
    if is_no_mods:
        boot_data = base.data
        packing_record = None
        if packing == 'packed':
            from . import sd_boot_v1_packed
            boot_data, packing_record = sd_boot_v1_packed.pack(boot_data, reserved_ram=base.manifest.get('reserved_ram', ()))

        init = bound_ffinit(firmware_id, files['ffinit.bin'], boot_data, packing_record, sd_card_read)

        output = Path(output)
        output.mkdir(parents=True, exist_ok=True)
        card = {'ffinit.bin': init, 'ffboot.bin': boot_data}
        if 'ffdata.bin' in files:
            card['ffdata.bin'] = files['ffdata.bin']

        for name, data in card.items():
            (output / name).write_bytes(data)

        record = dict(
            schema='xp4-mod-card-v1',
            firmware_id=firmware_id,
            firmware_sha256=target['firmware_sha256'],
            generation=recipe['generation'],
            accepted=False,
            camera_actions=0,
            mods='none',
            sd_card_read=sd_card_read,
            files={name: dict(bytes=len(data), sha256=sha(data)) for name, data in card.items()},
            ram_mods=None,
            layout=base.manifest['layout'],
            packing=packing_record,
            audit=None,
            regions=[],
            words=[],
            region_entries=[],
            region_data=[],
            region_code=[],
        )
        (output / 'manifest.json').write_text(json.dumps(record, indent=2) + '\n')
        _write_sd_autostart_setting(output, sd_autostart, firmware_id)
        return record

    mod_directory = Path(mod_directory)
    manifest = json.loads((mod_directory / 'manifest.json').read_text())
    for region in manifest.get('regions', []):
        address, size = number(region['address']), number(region['size'])
        if not any(number(r['address']) <= address and address + size <= number(r['address']) + number(r['size'])
                   for r in target['card_regions']):
            raise ValueError(f'Mod region {address:#x}+{size:#x} is outside the qualified target regions')
    elf_path = mod_directory / 'mods.elf'
    if not elf_path.is_file():
        raise ValueError(f'{mod_directory}: no mods.elf beside the build manifest')
    elf_bytes = elf_path.read_bytes()
    # Every executable region the build links: the primary region first, then a text region.
    executable = {r['name'] for r in target['card_regions'] if r.get('executable')}
    region_entries, region_data, region_code = [], [], []
    for region in manifest.get('regions') or ():
        if region['name'] not in executable:
            continue
        low = number(region['address'])
        high = low + number(region['size'])
        entries, data = region_symbols(elf_bytes, low, high)
        region_entries += entries
        region_data += data
        region_code += region_code_ranges(elf_bytes, low, high)
    region_entries, region_data, region_code = sorted(region_entries), sorted(region_data), sorted(region_code)
    from . import mods

    result = mods.compose(base, mod_directory, firmware_id, target['firmware_sha256'],
                          free_windows=target.get('free_windows', ()))

    boot_data = result.data
    packing_record = None
    if packing == 'packed':
        from . import sd_boot_v1_packed
        boot_data, packing_record = sd_boot_v1_packed.pack(boot_data, reserved_ram=result.manifest.get('reserved_ram', ()))

    init = bound_ffinit(firmware_id, files['ffinit.bin'], boot_data, packing_record, sd_card_read)

    output = Path(output)
    output.mkdir(parents=True, exist_ok=True)
    card = {'ffinit.bin': init, 'ffboot.bin': boot_data}
    if 'ffdata.bin' in files:
        card['ffdata.bin'] = files['ffdata.bin']

    for name, data in card.items():
        (output / name).write_bytes(data)

    record = dict(schema='xp4-mod-card-v1', firmware_id=firmware_id, firmware_sha256=target['firmware_sha256'],
                  generation=recipe['generation'], accepted=False, camera_actions=0, sd_card_read=sd_card_read,
                  files={name: dict(bytes=len(data), sha256=sha(data)) for name, data in card.items()},
                  ram_mods=result.manifest['mods'], layout=result.manifest['layout'],
                  packing=packing_record,
                  audit=manifest.get('audit'), regions=manifest.get('regions'),
                  words=manifest.get('words'), region_entries=region_entries, region_data=region_data,
                  region_code=region_code)
    (output / 'manifest.json').write_text(json.dumps(record, indent=2) + '\n')
    _write_sd_autostart_setting(output, sd_autostart, firmware_id)
    return record


def resolve_loader(firmware_id, variant, loader=None):
    """Resolve SD card loader mode ('flash' or 'full') from firmware facts and variant."""
    from . import xp4_flash_loader
    has_record = xp4_flash_loader.has_facts(firmware_id)
    if loader is None:
        return 'flash' if xp4_flash_loader.is_default_loader(firmware_id) and variant == 'production' else 'full'
    if loader == 'flash':
        if not has_record:
            raise ValueError(f'{firmware_id} has no XP4 flash-loader record; use --loader full')
        if variant != 'production':
            raise ValueError(
                f'--loader flash requires --variant production (got {variant or "default"!r}); use --loader full'
            )
        return 'flash'
    if loader == 'full':
        return 'full'
    raise ValueError(f'Unknown loader {loader!r}; expected flash or full')


def use_ffinit_flash(firmware_id, output):
    """Replace the card's ffinit.bin with the FFINIT that runs the camera's own stage one
    (firmware/x-processor-4/sd-boot-v2-ffinit), bound to the card's ffboot.bin. The card then
    carries no stage-one bytes. Returns the updated manifest."""
    from . import xp4_ffinit_flash, xp4_sd_autostart
    facts = xp4_sd_autostart.load_facts(firmware_id)
    if 'ffinit_flash' not in facts:
        raise ValueError(f'{firmware_id}: its sd-autostart facts have no ffinit_flash section')
    xp4_ffinit_flash.check_stage_one(facts, xp4_ffinit_flash.stock_block(firmware_id))
    output = Path(output)
    data = xp4_ffinit_flash.ffinit(xp4_ffinit_flash.build_image(facts), (output / 'ffboot.bin').read_bytes())
    (output / 'ffinit.bin').write_bytes(data)
    manifest_path = output / 'manifest.json'
    manifest = json.loads(manifest_path.read_text())
    manifest['files']['ffinit.bin'] = dict(bytes=len(data), sha256=sha(data), crc32=f'{zlib.crc32(data):08x}')
    manifest['ffinit'] = 'flash'
    manifest_path.write_text(json.dumps(manifest, indent=2) + '\n')
    return manifest


def _record_rescue(output):
    """Name the rescue SD card's FUJIMOD/BLOCK0.BIN in its manifest. Returns the updated manifest."""
    output = Path(output)
    block = (output / RESCUE_BLOCK).read_bytes()
    manifest_path = output / 'manifest.json'
    manifest = json.loads(manifest_path.read_text())
    manifest['rescue'] = dict(path=RESCUE_BLOCK, bytes=len(block), sha256=sha(block),
                              crc32=f'{zlib.crc32(block):08x}', firmware_bytes=True)
    manifest_path.write_text(json.dumps(manifest, indent=2) + '\n')
    return manifest


def _check_rescue(firmware_id, mod_directory, chosen, ffinit):
    """A rescue SD card starts a camera whose block 0 may be damaged, so it carries its own stage one
    (the setup FFINIT) and boots the installed firmware through the flash loader; its mods must
    include sd-autostart's restore."""
    if chosen != 'flash':
        raise ValueError(f'{firmware_id}: a rescue SD card is a flash-loader card')
    if ffinit != 'setup':
        raise ValueError('A rescue SD card needs --ffinit setup: --ffinit flash runs stage one from block 0, '
                         'which is what the rescue SD card writes back')
    if mod_directory is None or str(mod_directory).lower() == 'none':
        raise ValueError('A rescue SD card needs a mod build with sd-autostart')
    manifest = json.loads((Path(mod_directory) / 'manifest.json').read_text())
    if 'SdAutostart_restoreWrite' not in manifest.get('symbols', {}):
        raise ValueError(f'{mod_directory}: the mod build has no sd-autostart restore')


def _has_recovery_recipe(firmware_id):
    """True when the bundled fujimod catalog has a complete buildable v1 recovery recipe."""
    from fujimod import recovery
    try:
        recipe = recovery.recipe(firmware_id)
    except (KeyError, ValueError):
        return False
    return not recipe.get('missing')


def _flash_ffinit_base(firmware_id):
    """Build an ffinit_flash image with blank ffinit_config words for flash-loader staging checks."""
    from . import xp4_ffinit_flash, xp4_sd_autostart
    facts = xp4_sd_autostart.load_facts(firmware_id)
    if 'ffinit_flash' not in facts:
        raise ValueError(f'{firmware_id}: its sd-autostart facts have no ffinit_flash section')
    xp4_ffinit_flash.check_stage_one(facts, xp4_ffinit_flash.stock_block(firmware_id))
    image = xp4_ffinit_flash.build_image(facts)
    prefix = xp4_sd_autostart.num(facts['card']['ffinit_prefix_bytes'])
    return image.code + bytes(prefix - len(image.code))


def _stock_ram_image(firmware_id):
    """Build the unpatched stock RAM image directly from update-load-map.json (no v1 preloaded edits)."""
    from fujimod import recovery
    from . import image as sd_image
    _, document, inverted = sd_image.load_facts(firmware_id)
    plan = dict(document['facts']['ram_plans']['value']['full'])
    plan['edits'] = []
    return recovery.transform(inverted, plan)


def _compose_stock_ram_with_mods(firmware_id, mod_directory):
    """Compose a mod build directly onto the stock update-load-map RAM image (no v1 preloaded edits)."""
    from . import mods
    target = load_target(firmware_id)
    base = _stock_ram_image(firmware_id)
    mod_directory = Path(mod_directory)
    manifest = json.loads((mod_directory / 'manifest.json').read_text())
    for region in manifest.get('regions', []):
        address, size = number(region['address']), number(region['size'])
        if not any(number(r['address']) <= address and address + size <= number(r['address']) + number(r['size'])
                   for r in target['card_regions']):
            raise ValueError(f'Mod region {address:#x}+{size:#x} is outside the qualified target regions')
    composed = mods.compose(base, mod_directory, firmware_id, target['firmware_sha256'],
                            free_windows=target.get('free_windows', ()))
    return composed.data, dict(composed.manifest, regions=manifest.get('regions', []))


def build_sd_card(firmware_id, mod_directory, output, *, packing=None, variant=None, boot_patches=None,
                  probes=None, probes_path=None, sd_card_read='rom', loader=None, sd_autostart=None,
                  ffinit='setup'):
    """Build an SD card for `firmware_id`, selecting flash-loader or full-firmware output. `ffinit`
    'flash' writes the FFINIT that runs the camera's own stage one (flash loader only)."""
    _validate_sd_autostart(sd_autostart)
    if ffinit not in ('setup', 'flash'):
        raise ValueError(f'Unknown ffinit {ffinit!r}; expected setup or flash')
    from . import xp4_flash_loader
    if variant is None and (loader == 'flash' and xp4_flash_loader.has_facts(firmware_id)
                            or loader is None and xp4_flash_loader.is_default_loader(firmware_id)):
        # A user card is the production flash loader unless a full image is requested (or, for a record whose
        # default_loader is full, unless the flash loader is).
        variant = 'production'
        packing = packing or 'packed'
    chosen = resolve_loader(firmware_id, variant, loader)
    if sd_autostart == 'rescue':
        _check_rescue(firmware_id, mod_directory, chosen, ffinit)
    if chosen == 'full' and ffinit == 'flash':
        raise ValueError('--ffinit flash loads a flash-loader ffboot.bin; the full-firmware card has none')
    if chosen == 'full':
        return compose_sd_card(
            firmware_id, mod_directory, output, packing=packing, variant=variant,
            boot_patches=boot_patches, probes=probes, probes_path=probes_path, sd_card_read=sd_card_read,
            sd_autostart=sd_autostart,
        )
    is_no_mods = mod_directory is None or str(mod_directory).lower() == 'none'
    use_direct = not _has_recovery_recipe(firmware_id)
    if use_direct:
        if is_no_mods:
            if ffinit == 'flash':
                base_ffinit = _flash_ffinit_base(firmware_id)
                with tempfile.TemporaryDirectory(prefix='xp4-ffinit-base-') as tmp_dir:
                    base_path = Path(tmp_dir) / 'ffinit.bin'
                    base_path.write_bytes(base_ffinit)
                    result = xp4_flash_loader.build_from_card(firmware_id, None, Path(output),
                                                              base_ffinit=base_path, exist_ok=True)
            else:
                result = xp4_flash_loader.build_from_card(firmware_id, None, Path(output), exist_ok=True)
            _write_sd_autostart_setting(output, sd_autostart, firmware_id)
            return use_ffinit_flash(firmware_id, output) if ffinit == 'flash' else result.manifest
        base_ffinit = (_flash_ffinit_base(firmware_id) if ffinit == 'flash'
                       else xp4_flash_loader.base_ffinit_for(firmware_id))
        complete, composed_manifest = _compose_stock_ram_with_mods(firmware_id, mod_directory)
        result = xp4_flash_loader.build_from_ram_image(
            firmware_id, complete, composed_manifest, Path(output),
            base_ffinit=base_ffinit, exist_ok=True, source_dir=Path(mod_directory),
            skip_identity=RESCUE_SKIPS_IDENTITY if sd_autostart == 'rescue' else (),
        )
        _write_sd_autostart_setting(output, sd_autostart, firmware_id)
        if ffinit == 'flash':
            return use_ffinit_flash(firmware_id, output)
        return _record_rescue(output) if sd_autostart == 'rescue' else result.manifest
    if is_no_mods:
        result = xp4_flash_loader.build_from_card(firmware_id, None, Path(output), exist_ok=True)
        _write_sd_autostart_setting(output, sd_autostart, firmware_id)
        return use_ffinit_flash(firmware_id, output) if ffinit == 'flash' else result.manifest
    with tempfile.TemporaryDirectory(prefix='xp4-flash-card-') as tmp_dir:
        reader = xp4_flash_loader.card_reader(xp4_flash_loader.load_facts(firmware_id))
        compose_sd_card(
            firmware_id, mod_directory, Path(tmp_dir), packing=packing, variant=variant,
            boot_patches=boot_patches, probes=probes, probes_path=probes_path, sd_card_read=reader,
        )
        result = xp4_flash_loader.build_from_card(firmware_id, Path(tmp_dir), Path(output), exist_ok=True,
                                                  skip_identity=RESCUE_SKIPS_IDENTITY if sd_autostart == 'rescue' else ())
        _write_sd_autostart_setting(output, sd_autostart, firmware_id)
        if ffinit == 'flash':
            return use_ffinit_flash(firmware_id, output)
        return _record_rescue(output) if sd_autostart == 'rescue' else result.manifest


def request_build(firmware_id, mod_directories, output, *, region='located-0', bare_image=False):
    """Request one Ninja generation of image-mode mods and export a writable copy to `output`:
    region.bin, mods.elf, mods.map and manifest.json."""
    from decomp.tools import mod_ninja_xpp
    from decomp.tools.ninja_artifacts import clone_generation

    generation = mod_ninja_xpp.build(mod_ninja_xpp.Request(
        tuple(mod_directories), region=region, target=card_target_name(firmware_id), bare_image=bare_image,
        require_all=True))
    return clone_generation(generation, output)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest='command', required=True)
    b = sub.add_parser('build')
    b.add_argument('firmware')
    b.add_argument('mods', type=Path, nargs='+')
    b.add_argument('output', type=Path)
    b.add_argument('--region', default='located-0')
    b.add_argument('--bare-image', action='store_true',
                   help="leave out the target's required mods (a standalone image such as the X-S10 NOR backup)")
    c = sub.add_parser('card')
    c.add_argument('firmware')
    c.add_argument('mod_build', type=str, help="Path to mod build directory or 'none'")
    c.add_argument('output', type=Path)
    c.add_argument('--packing', choices=['packed', 'none'], default=None)
    c.add_argument('--variant', choices=['monitor', 'core-test', 'monitor-core0', 'monitor-rdv-fix', 'monitor-dma-irq0', 'monitor-3core', 'monitor-3core-irq2', 'production'], default=None)
    c.add_argument('--probes', type=Path, default=None, help='Path to probes JSON file')
    c.add_argument('--sd-card-read', choices=['rom', 'fast'], default='rom',
                   help="FFINIT's FFBOOT read for --loader full: one boot ROM read, or CMD18 with SDMA and boot ROM fallback; the flash loader selects the reader from its firmware record")
    c.add_argument('--loader', choices=['flash', 'full'], default=None,
                   help="SD card loader: 'flash' boots installed firmware from flash (default when the firmware has a flash-loader record, with the production variant and packed stages), 'full' writes the full-firmware image")
    c.add_argument('--ffinit', choices=['setup', 'flash'], default='setup',
                   help="ffinit.bin: 'setup' carries the update's stage-one DDR setup; 'flash' runs the camera's own "
                        "stage one from internal flash and carries no firmware bytes (flash loader only)")
    c.add_argument('--sd-autostart', choices=sorted(SD_AUTOSTART_SETTINGS), default=None,
                   help="Write FUJIMOD/SETTINGS.JSN sd_autostart on the SD card: 'install' sets enabled true, 'remove' sets "
                        "enabled false, 'rescue' sets restore true and writes FUJIMOD/BLOCK0.BIN, the stock block 0 from this "
                        "firmware's update (a rescue SD card: --ffinit setup, mods with sd-autostart); omitted writes no setting")
    args = parser.parse_args(argv)
    if args.command == 'build':
        build = request_build(args.firmware, args.mods, args.output, region=args.region,
                              bare_image=args.bare_image)
        manifest = json.loads((build / 'manifest.json').read_text())
        unavailable = [item for item in manifest.get('availability', ()) if not item.get('available')]
        if unavailable:
            details = '; '.join(
                f"{item['name']}: {', '.join(reason.get('message', str(reason)) for reason in item.get('reasons', ())) or 'unavailable'}"
                for item in unavailable)
            raise ValueError(f'Requested mods unavailable for {args.firmware}: {details}')
        print(json.dumps(manifest, indent=2))
    else:
        print(json.dumps(build_sd_card(firmware_of(args.firmware), args.mod_build, args.output,
                                       packing=args.packing, variant=args.variant, probes_path=args.probes,
                                       sd_card_read=args.sd_card_read, loader=args.loader,
                                       sd_autostart=args.sd_autostart, ffinit=args.ffinit), indent=2))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
