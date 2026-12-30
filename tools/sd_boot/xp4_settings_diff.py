"""Stock-vs-all-mods settings save byte-for-byte differential check for X-Processor 4.

Runs the identical native physical input sequence on the stock firmware (`StockInventory`)
and on an SD card image built with every available `decomp/mods/fujimod.json` mod, attaches
non-intrusive `instruction_points` across all CPU cores at the firmware's settings save
boundaries (`settings_record_save` Ch2 journal write/epilogue, `settings_custom_save` Ch3
journal write/epilogue, and `settings_backup_commit` canonical commit), and verifies that
every saved settings record and internal NOR journal slice matches byte for byte.

Traces store binary payloads in separate `.bin` files referenced by relative path and
SHA-256 from `saves.json`.
"""
from __future__ import annotations

import argparse
from dataclasses import dataclass
import hashlib
import json
from pathlib import Path
import struct
import sys

ROOT = Path(__file__).resolve().parents[2]
SAVES_SCHEMA = 'xp4-settings-saves-v1'
REPORT_SCHEMA = 'xp4-settings-diff-v1'
FLASH_SAVE_KINDS = (
    'record_save_write',
    'record_save_noop',
    'custom_save_write',
    'custom_save_noop',
    'canonical_boot',
    'canonical_final',
)
DEFAULT_REQUIRED_KINDS = ('record_save_write', 'canonical_boot', 'canonical_final')
MAX_RANGE_PREVIEW_BYTES = 16


def _number(value):
    return int(value, 0) if isinstance(value, str) else int(value)


def _sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


@dataclass(frozen=True)
class SaveSite:
    """Verified RAM hook addresses and record buffer for one firmware save path."""

    name: str
    entry_pc: int
    entry_word: int
    return_pc: int
    return_word: int
    buffer_address: int
    buffer_size: int
    write_call_pc: int | None = None
    write_call_word: int | None = None
    write_kind: str = ''
    noop_kind: str = ''


@dataclass(frozen=True)
class NorRegion:
    """Internal NOR flash journal partition slice [offset, offset + size)."""

    name: str
    offset: int
    size: int


@dataclass(frozen=True)
class SaveLayout:
    """Firmware-specific settings save sites and NOR journal ranges."""

    firmware_id: str
    record_save: SaveSite
    custom_save: SaveSite
    backup_commit: SaveSite
    nor_regions: tuple[NorRegion, ...]

    @property
    def sites(self) -> tuple[SaveSite, ...]:
        return (self.record_save, self.custom_save, self.backup_commit)

    @property
    def hook_pcs(self) -> tuple[int, ...]:
        pcs: list[int] = []
        for site in self.sites:
            if site.write_call_pc is not None:
                pcs.append(site.write_call_pc)
            pcs.append(site.return_pc)
        return tuple(sorted(set(pcs)))


@dataclass(frozen=True)
class SaveRecord:
    """One captured settings save or canonical commit payload."""

    index: int
    kind: str
    core: int
    instructions: int
    pc: int
    address: int
    size: int
    sha256: str
    data: bytes


@dataclass(frozen=True)
class NativeStep:
    """One physical input action applied identically to stock and modded runs."""

    action: str
    control: str = ''
    settle_instructions: int = 0
    repeat: int = 1
    until_false: bool = False
    port: int = 0
    pin: int = 0
    active_high: bool = True


# Identical physical inputs for X-T3 5.11 (stock and all-mods unmodified):
# 1. Open the REC Film Simulation picker via ADC channel 3 (`left`), step from
#    PROVIA to VELVIA (`down`), apply (`menu_ok`), and settle.
# 2. Press the physical playback button (`K_PLAY`, `control-ids.generated.json`
#    row 14, kind_2 source 0x80006 = GPIO port 8, pin 6, active-high) to switch
#    REC -> PLAYBACK (`0x103` -> `0x3040e`), which invokes `settings_flush_to_flash`
#    -> `settings_record_save` (`0x011244b4` -> `0x01124564`) and writes the Ch2
#    NOR flash settings journal.
DEFAULT_SCENARIO: tuple[NativeStep, ...] = (
    NativeStep('press', 'left', until_false=True),
    NativeStep('settle', settle_instructions=150_000_000),
    NativeStep('press', 'down', until_false=True),
    NativeStep('press', 'menu_ok', until_false=True),
    NativeStep('settle', settle_instructions=150_000_000),
    NativeStep('gpio_press', control='playback_button', port=8, pin=6,
               active_high=True, settle_instructions=100_000_000),
    NativeStep('run', settle_instructions=4_000_000_000),
)


_FIRMWARE_LAYOUTS = {
    'xt3-511': dict(
        record_save=dict(
            entry_pc=0x011244B4,
            entry_word=0xE92D4830,
            write_call_pc=0x01124564,
            write_call_word=0xEBFFF8CD,
            return_pc=0x01124584,
            return_word=0xE8BD8830,
            buffer_address=0x0168E20C,
            buffer_size=0x8000,
            write_kind='record_save_write',
            noop_kind='record_save_noop',
        ),
        custom_save=dict(
            entry_pc=0x01127638,
            entry_word=0xE92D4830,
            write_call_pc=0x011276CC,
            write_call_word=0xEBFFEC73,
            return_pc=0x011276F4,
            return_word=0xE8BD8830,
            buffer_address=0x0169E214,
            buffer_size=0x1000,
            write_kind='custom_save_write',
            noop_kind='custom_save_noop',
        ),
        backup_commit=dict(
            entry_pc=0x01124BD4,
            entry_word=0xE92D48F0,
            return_pc=0x01124C4C,
            return_word=0xE8BD88F0,
            buffer_address=0x018D28B0,
            buffer_size=0x8318,
            write_kind='backup_commit',
            noop_kind='backup_commit',
        ),
        nor_regions=(
            NorRegion('ch2_settings_journal', 0x3FA0000, 0x40000),
            NorRegion('ch3_custom_journal', 0x3E00000, 0x40000),
        ),
    ),
}


def load_target(firmware_id: str, root: Path = ROOT) -> dict:
    path = Path(root) / 'decomp/mods/targets' / f'{firmware_id}.json'
    if not path.is_file():
        raise ValueError(f'No mod target document for {firmware_id}: {path}')
    return json.loads(path.read_text())


def load_layout(firmware_id: str, root: Path = ROOT) -> SaveLayout:
    """Resolve and cross-check settings save sites against `decomp/mods/targets/<id>.json`."""
    if firmware_id not in _FIRMWARE_LAYOUTS:
        raise ValueError(f'No verified settings save layout for {firmware_id}')
    spec = _FIRMWARE_LAYOUTS[firmware_id]
    target = load_target(firmware_id, root=root)
    audit = target.get('audit') or {}
    persistent = audit.get('persistent') or {}
    writers = audit.get('persistent_writers') or {}

    rec_writer = writers.get('settings_record_save')
    rec_buffers = persistent.get('flash_record_buffers')
    canonical = persistent.get('canonical_block')
    if not rec_writer or not rec_buffers or not canonical:
        raise ValueError(f'{firmware_id} target lacks settings_record_save or persistent buffer audit entries')

    rec_spec = spec['record_save']
    if _number(rec_writer['address']) != rec_spec['entry_pc']:
        raise ValueError(f'{firmware_id} target settings_record_save differs from save layout')
    if (_number(rec_buffers['address']) != rec_spec['buffer_address']
            or _number(rec_buffers['size']) < rec_spec['buffer_size'] * 2):
        raise ValueError(f'{firmware_id} target flash_record_buffers differs from save layout')

    commit_spec = spec['backup_commit']
    if (_number(canonical['address']) != commit_spec['buffer_address']
            or _number(canonical['size']) > commit_spec['buffer_size']):
        raise ValueError(f'{firmware_id} target canonical_block differs from save layout')

    return SaveLayout(
        firmware_id=firmware_id,
        record_save=SaveSite(name='record_save', **rec_spec),
        custom_save=SaveSite(name='custom_save', **spec['custom_save']),
        backup_commit=SaveSite(name='backup_commit', **commit_spec),
        nor_regions=spec['nor_regions'],
    )


def verify_save_sites(ram: bytes, layout: SaveLayout) -> None:
    """Verify exact ARM32 instruction words at every settings save hook site."""
    for site in layout.sites:
        checks = [
            ('entry', site.entry_pc, site.entry_word),
            ('return', site.return_pc, site.return_word),
        ]
        if site.write_call_pc is not None:
            checks.append(('write_call', site.write_call_pc, site.write_call_word))
        for role, address, expected in checks:
            if address + 4 > len(ram):
                raise ValueError(f'{site.name} {role} {address:#x} lies past firmware RAM ({len(ram):#x})')
            actual, = struct.unpack_from('<I', ram, address)
            if actual != expected:
                raise ValueError(
                    f'{layout.firmware_id} {site.name} {role} at {address:#x}: '
                    f'expected {expected:#010x}, found {actual:#010x}'
                )


class SaveObserver:
    """Attach instruction points on all cores to capture settings saves without modifying guest RAM."""

    def __init__(self, board, layout: SaveLayout):
        from fujimod.emulator.processor import InstructionAction
        self.board = board
        self.layout = layout
        self.records: list[SaveRecord] = []
        self._pending: dict[tuple[str, int], bool] = {}
        self._previous_observer = board.instruction_observer
        self._action_continue = InstructionAction.CONTINUE

        self._write_pcs: dict[int, SaveSite] = {}
        self._return_pcs: dict[int, SaveSite] = {}
        for site in layout.sites:
            if site.write_call_pc is not None:
                self._write_pcs[site.write_call_pc] = site
            self._return_pcs[site.return_pc] = site

        points = list(layout.hook_pcs)
        for core in range(len(board.cpus)):
            board.instruction_points(core, points)
        board.instruction_observer = self._on_instruction

    def _on_instruction(self, cpu, core: int, pc: int):
        if pc in self._write_pcs:
            site = self._write_pcs[pc]
            self._pending[(site.name, core)] = True
        if pc in self._return_pcs:
            site = self._return_pcs[pc]
            wrote = self._pending.pop((site.name, core), False)
            if site.write_call_pc is None:
                kind = site.write_kind
            else:
                kind = site.write_kind if wrote else site.noop_kind
            data = bytes(self.board.read_memory(site.buffer_address, site.buffer_size))
            self.records.append(SaveRecord(
                index=len(self.records),
                kind=kind,
                core=core,
                instructions=int(self.board.instructions),
                pc=pc,
                address=site.buffer_address,
                size=site.buffer_size,
                sha256=_sha256(data),
                data=data,
            ))
        if self._previous_observer is not None:
            return self._previous_observer(cpu, core, pc)
        return self._action_continue

    def detach(self) -> None:
        """Clear installed instruction points and restore any previous observer."""
        for core in range(len(self.board.cpus)):
            self.board.instruction_points(core, [])
        if self.board.instruction_observer == self._on_instruction:
            self.board.instruction_observer = self._previous_observer


def diff_bytes(stock: bytes, modded: bytes, *, max_ranges: int = 32) -> dict:
    """Compute exact byte-for-byte difference summary and bounded contiguous ranges."""
    common = min(len(stock), len(modded))
    ranges: list[dict] = []
    differing = abs(len(stock) - len(modded))
    start: int | None = None

    def flush(end: int) -> None:
        if len(ranges) >= max_ranges:
            return
        preview = min(end - start, MAX_RANGE_PREVIEW_BYTES)
        ranges.append(dict(
            offset=start,
            length=end - start,
            stock_hex=stock[start:start + preview].hex(),
            mod_hex=modded[start:start + preview].hex(),
        ))

    for idx in range(common):
        if stock[idx] != modded[idx]:
            differing += 1
            if start is None:
                start = idx
        elif start is not None:
            flush(idx)
            start = None
    if start is not None:
        flush(common)
    if len(stock) != len(modded) and len(ranges) < max_ranges:
        ranges.append(dict(
            offset=common,
            length=abs(len(stock) - len(modded)),
            stock_hex=stock[common:common + MAX_RANGE_PREVIEW_BYTES].hex(),
            mod_hex=modded[common:common + MAX_RANGE_PREVIEW_BYTES].hex(),
        ))
    return dict(
        differing_bytes=differing,
        stock_size=len(stock),
        mod_size=len(modded),
        ranges=ranges,
    )


def read_board_nor(board) -> bytes:
    """Return the post-run NOR medium bytes, including overlay writes past initial storage length."""
    try:
        return bytes(board.nor_medium())
    except Exception as error:
        if 'beyond contiguous backed media' not in str(error):
            raise
    from tools.emulator.prepare import xp4_serial_flash
    [state] = board.device_states('xp4-serial-flash')
    stream = state.get('stream') or {}
    if (state.get('next') is not None or state['nor'].get('pending') is not None
            or state.get('program_fifo') is not None or stream.get('write')):
        raise RuntimeError('Cannot capture NOR image while a flash command or program is pending')
    return xp4_serial_flash.modified_storage(board._storage, {'xp4-serial-flash': state})


def extract_nor_slices(nor_bytes: bytes, layout: SaveLayout) -> dict[str, bytes]:
    """Slice each declared NOR journal partition (clipped cleanly if the retained NOR buffer is shorter)."""
    slices: dict[str, bytes] = {}
    total = len(nor_bytes)
    for region in layout.nor_regions:
        if region.offset >= total:
            slices[region.name] = b''
        else:
            slices[region.name] = nor_bytes[region.offset:min(total, region.offset + region.size)]
    return slices


def compare_nor_regions(stock_slices: dict[str, bytes], mod_slices: dict[str, bytes]) -> list[dict]:
    """Compare named NOR flash journal partitions byte for byte."""
    diffs: list[dict] = []
    for name in sorted(set(stock_slices) | set(mod_slices)):
        stock = stock_slices.get(name)
        modded = mod_slices.get(name)
        if stock is None or modded is None:
            diffs.append(dict(
                region=name,
                reason='missing_region',
                stock_size=None if stock is None else len(stock),
                mod_size=None if modded is None else len(modded),
            ))
            continue
        if stock != modded:
            detail = diff_bytes(stock, modded)
            diffs.append(dict(
                region=name,
                reason='bytes_differ',
                stock_sha256=_sha256(stock),
                mod_sha256=_sha256(modded),
                **detail,
            ))
    return diffs


def compare_saves(
    stock_saves: list[SaveRecord],
    mod_saves: list[SaveRecord],
    *,
    require_kinds: tuple[str, ...] = DEFAULT_REQUIRED_KINDS,
    ordered_kinds: tuple[str, ...] | None = None,
    stock_nor: dict[str, bytes] | None = None,
    mod_nor: dict[str, bytes] | None = None,
) -> dict:
    """Compare stock and modded settings saves in order, byte for byte."""
    all_kinds = sorted({r.kind for r in stock_saves} | {r.kind for r in mod_saves})
    by_kind_stock = {k: [r for r in stock_saves if r.kind == k] for k in all_kinds}
    by_kind_mod = {k: [r for r in mod_saves if r.kind == k] for k in all_kinds}

    counts = {
        k: dict(stock=len(by_kind_stock[k]), mod=len(by_kind_mod[k]))
        for k in all_kinds
    }
    mismatches: list[dict] = []
    for kind in all_kinds:
        s_list, m_list = by_kind_stock[kind], by_kind_mod[kind]
        strict_order = (kind != 'backup_commit') if ordered_kinds is None else (kind in ordered_kinds)
        if strict_order:
            if len(s_list) != len(m_list):
                mismatches.append(dict(
                    kind=kind,
                    reason='count_mismatch',
                    stock_count=len(s_list),
                    mod_count=len(m_list),
                ))
            for seq, (s_rec, m_rec) in enumerate(zip(s_list, m_list)):
                if s_rec.data != m_rec.data:
                    detail = diff_bytes(s_rec.data, m_rec.data)
                    mismatches.append(dict(
                        kind=kind,
                        reason='bytes_differ',
                        sequence=seq,
                        stock_index=s_rec.index,
                        mod_index=m_rec.index,
                        stock_instructions=s_rec.instructions,
                        mod_instructions=m_rec.instructions,
                        stock_sha256=s_rec.sha256,
                        mod_sha256=m_rec.sha256,
                        **detail,
                    ))
        else:
            if (len(s_list) == 0) != (len(m_list) == 0):
                mismatches.append(dict(
                    kind=kind,
                    reason='count_mismatch',
                    stock_count=len(s_list),
                    mod_count=len(m_list),
                ))
            elif s_list and m_list and s_list[-1].data != m_list[-1].data:
                s_rec, m_rec = s_list[-1], m_list[-1]
                detail = diff_bytes(s_rec.data, m_rec.data)
                mismatches.append(dict(
                    kind=kind,
                    reason='bytes_differ',
                    sequence=len(s_list) - 1,
                    stock_index=s_rec.index,
                    mod_index=m_rec.index,
                    stock_instructions=s_rec.instructions,
                    mod_instructions=m_rec.instructions,
                    stock_sha256=s_rec.sha256,
                    mod_sha256=m_rec.sha256,
                    **detail,
                ))

    nor_diffs = (
        compare_nor_regions(stock_nor or {}, mod_nor or {})
        if (stock_nor is not None or mod_nor is not None)
        else []
    )
    missing_required = [
        kind for kind in require_kinds
        if not by_kind_stock.get(kind) and not by_kind_mod.get(kind)
    ]

    if mismatches or nor_diffs:
        result = 'fail'
        reason = ('NOR journal partitions differ between stock and all-mods'
                  if nor_diffs and not mismatches
                  else 'settings saves differ between stock and all-mods')
    elif missing_required:
        result = 'unchecked'
        reason = 'missing required settings save kind(s): ' + ', '.join(missing_required)
    else:
        result = 'pass'
        reason = 'every observed settings save and NOR journal partition matches byte for byte'

    return dict(
        schema=REPORT_SCHEMA,
        id='settings-stock-diff',
        result=result,
        reason=reason,
        evidence=dict(
            counts=counts,
            require_kinds=list(require_kinds),
            missing_required_kinds=missing_required,
            mismatches=mismatches,
            nor_diffs=nor_diffs,
            stock_hashes={k: [r.sha256 for r in by_kind_stock[k]] for k in all_kinds},
            mod_hashes={k: [r.sha256 for r in by_kind_mod[k]] for k in all_kinds},
        ),
    )


def write_trace(
    directory: Path,
    *,
    firmware_id: str,
    role: str,
    scenario: tuple[NativeStep, ...],
    saves: list[SaveRecord],
    nor_slices: dict[str, bytes] | None = None,
    metadata: dict | None = None,
) -> Path:
    """Persist captured save payloads as `.bin` files and metadata in `saves.json`."""
    directory = Path(directory)
    saves_dir = directory / 'saves'
    nor_dir = directory / 'nor'
    saves_dir.mkdir(parents=True, exist_ok=True)
    nor_dir.mkdir(parents=True, exist_ok=True)

    save_rows = []
    for rec in saves:
        rel = f'saves/save-{rec.index:04d}-{rec.kind}.bin'
        (directory / rel).write_bytes(rec.data)
        save_rows.append(dict(
            index=rec.index,
            kind=rec.kind,
            core=rec.core,
            instructions=rec.instructions,
            pc=hex(rec.pc),
            address=hex(rec.address),
            size=rec.size,
            sha256=rec.sha256,
            file=rel,
        ))

    nor_rows = {}
    for name, payload in sorted((nor_slices or {}).items()):
        rel = f'nor/{name}.bin'
        (directory / rel).write_bytes(payload)
        nor_rows[name] = dict(
            size=len(payload),
            sha256=_sha256(payload),
            file=rel,
        )

    doc = dict(
        schema=SAVES_SCHEMA,
        firmware_id=firmware_id,
        role=role,
        scenario=[
            dict(
                action=s.action,
                control=s.control,
                settle_instructions=s.settle_instructions,
                repeat=s.repeat,
                until_false=s.until_false,
                **({'port': s.port, 'pin': s.pin, 'active_high': s.active_high}
                   if s.action == 'gpio_press' else {}),
            )
            for s in scenario
        ],
        saves=save_rows,
        nor_slices=nor_rows,
        metadata=metadata or {},
    )
    manifest = directory / 'saves.json'
    manifest.write_text(json.dumps(doc, indent=2) + '\n')
    return manifest


def load_trace(directory: Path) -> dict:
    """Load and SHA-256-verify a saved trace directory written by `write_trace`."""
    directory = Path(directory)
    doc = json.loads((directory / 'saves.json').read_text())
    if doc.get('schema') != SAVES_SCHEMA:
        raise ValueError(f'{directory / "saves.json"} is not a {SAVES_SCHEMA} document')

    saves: list[SaveRecord] = []
    for row in doc['saves']:
        path = directory / row['file']
        data = path.read_bytes()
        if len(data) != row['size'] or _sha256(data) != row['sha256']:
            raise ValueError(f'{path} failed length or SHA-256 verification')
        saves.append(SaveRecord(
            index=row['index'],
            kind=row['kind'],
            core=row['core'],
            instructions=row['instructions'],
            pc=_number(row['pc']),
            address=_number(row['address']),
            size=row['size'],
            sha256=row['sha256'],
            data=data,
        ))

    nor_slices: dict[str, bytes] = {}
    for name, row in (doc.get('nor_slices') or {}).items():
        path = directory / row['file']
        data = path.read_bytes()
        if len(data) != row['size'] or _sha256(data) != row['sha256']:
            raise ValueError(f'{path} failed length or SHA-256 verification')
        nor_slices[name] = data

    return dict(
        firmware_id=doc['firmware_id'],
        role=doc['role'],
        scenario=doc['scenario'],
        saves=saves,
        nor_slices=nor_slices,
        metadata=doc.get('metadata') or {},
    )


def build_all_mods_card(firmware_id: str, output: Path, *, mods: tuple[str, ...] | None = None) -> tuple[Path, Path, dict]:
    """Build every available `decomp/mods/fujimod.json` mod for `firmware_id` and compose its SD card."""
    from decomp.tools import mod_ninja_xpp
    from decomp.tools.ninja_artifacts import clone_generation
    from tools import build_fujimod
    from tools.sd_boot import xp4_mods

    output = Path(output)
    selection = build_fujimod.read_selection(firmware_id)
    specs = tuple(selection['mods']) if mods is None else tuple(mods)
    generation = mod_ninja_xpp.build(mod_ninja_xpp.Request(
        specs,
        region='located-0',
        target=firmware_id,
        require_all=False,
        options=build_fujimod.request_options(selection),
    ))
    mods_dir = clone_generation(generation, output / 'mods')
    manifest = json.loads((mods_dir / 'manifest.json').read_text())
    missing = build_fujimod.check_availability(selection, manifest['availability'])
    card_dir = output / 'card'
    card_record = xp4_mods.compose_sd_card(
        firmware_id,
        mods_dir,
        card_dir,
        packing='packed',
        variant='production',
        sd_card_read='rom',
    )
    info = dict(
        available=[row['name'] for row in manifest['availability'] if row['available']],
        unavailable=[
            dict(name=row['name'], reasons=[r.get('message', str(r)) for r in row.get('reasons', ())])
            for row in missing
        ],
        regions=manifest.get('regions'),
        card_files=card_record.get('files'),
    )
    return card_dir, mods_dir, info


def _run_chunks(camera, instructions: int, chunk: int = 50_000_000) -> None:
    remaining = int(instructions)
    while remaining > 0:
        step = min(remaining, chunk)
        camera._run(step)
        remaining -= step


def _record_canonical_snapshot(board, observer: SaveObserver, layout: SaveLayout, kind: str) -> None:
    data = bytes(board.read_memory(layout.backup_commit.buffer_address, layout.backup_commit.buffer_size))
    observer.records.append(SaveRecord(
        index=len(observer.records),
        kind=kind,
        core=0,
        instructions=int(board.instructions),
        pc=0,
        address=layout.backup_commit.buffer_address,
        size=layout.backup_commit.buffer_size,
        sha256=_sha256(data),
        data=data,
    ))


def execute_scenario(camera, scenario: tuple[NativeStep, ...]) -> None:
    """Drive `scenario` using only physical inputs and settles on `camera`."""
    for step in scenario:
        if step.action == 'press':
            for _ in range(step.repeat):
                if step.until_false:
                    camera.press(step.control, until=False)
                else:
                    camera.press(step.control)
        elif step.action == 'settle':
            camera.settle(step.settle_instructions)
        elif step.action == 'gpio_press':
            hold = step.settle_instructions or 100_000_000
            for _ in range(step.repeat):
                camera.board.set_gpio_input(step.port, step.pin, step.active_high)
                _run_chunks(camera, hold)
                camera.board.set_gpio_input(step.port, step.pin, not step.active_high)
        elif step.action == 'run':
            _run_chunks(camera, step.settle_instructions)
        else:
            raise ValueError(f'Unknown native input step action: {step.action!r}')


def run_side(
    firmware_id: str,
    inventory,
    output: Path,
    *,
    role: str,
    scenario: tuple[NativeStep, ...] = DEFAULT_SCENARIO,
    layout: SaveLayout | None = None,
    metadata: dict | None = None,
) -> dict:
    """Boot one strict `XT3Camera` (`StockInventory` or `CardBuild`), run `scenario`, and record all saves."""
    from emulator.viewer.camera_catalog import CameraCatalog
    from emulator.viewer.xt3_511.walkthrough import XT3Camera
    from fujimod import recovery
    from tools import firmware_registry as registry

    output = Path(output)
    layout = layout or load_layout(firmware_id)
    entry = registry.load(firmware_id)
    source = registry.source_path(entry).read_bytes()
    recipe = recovery.recipe(firmware_id)
    plain = recovery.transform(registry.invert(source), recipe['plan'])
    verify_save_sites(plain.data, layout)

    observer_holder: list[SaveObserver] = []

    class ObservedXT3Camera(XT3Camera):
        def _boot(self):
            observer = SaveObserver(self.board, layout)
            observer_holder.append(observer)
            super()._boot()
            _record_canonical_snapshot(self.board, observer, layout, 'canonical_boot')

    catalog = CameraCatalog.load(firmware_id)
    camera = ObservedXT3Camera(inventory, output / 'camera', catalog=catalog)
    try:
        execute_scenario(camera, scenario)
        _record_canonical_snapshot(camera.board, observer_holder[0], layout, 'canonical_final')
        nor_slices = extract_nor_slices(read_board_nor(camera.board), layout)
        saves = list(observer_holder[0].records)
        observer_holder[0].detach()
    finally:
        camera.board.native.close()

    trace_dir = output / 'trace'
    write_trace(
        trace_dir,
        firmware_id=firmware_id,
        role=role,
        scenario=scenario,
        saves=saves,
        nor_slices=nor_slices,
        metadata=metadata,
    )
    return dict(
        trace_dir=trace_dir,
        saves=saves,
        nor_slices=nor_slices,
    )


def run_diff(
    firmware_id: str,
    output: Path,
    *,
    card: Path | None = None,
    build: Path | None = None,
    scenario: tuple[NativeStep, ...] = DEFAULT_SCENARIO,
    require_kinds: tuple[str, ...] = DEFAULT_REQUIRED_KINDS,
) -> dict:
    """Run the identical native scenario on stock and all-mods, and compare every save byte for byte."""
    from emulator.viewer.camera_catalog import CameraCatalog
    from emulator.viewer.xt3_511.card import CardBuild
    from tools.walkthroughs.stock.inventory import StockInventory

    output = Path(output)
    output.mkdir(parents=True, exist_ok=True)
    layout = load_layout(firmware_id)
    catalog = CameraCatalog.load(firmware_id)

    build_info: dict = {}
    if card is None or build is None:
        if (card is None) != (build is None):
            raise ValueError('Provide both --card and --build together, or omit both to build all mods')
        card, build, build_info = build_all_mods_card(firmware_id, output / 'build')

    stock_inventory = StockInventory(firmware_id)
    mod_inventory = CardBuild.load(
        card,
        build,
        firmware_id=catalog.firmware_id,
        firmware_sha256=catalog.data['firmware_sha256'],
    )

    stock_run = run_side(
        firmware_id,
        stock_inventory,
        output / 'stock',
        role='stock',
        scenario=scenario,
        layout=layout,
    )
    mod_run = run_side(
        firmware_id,
        mod_inventory,
        output / 'mod',
        role='all-mods',
        scenario=scenario,
        layout=layout,
        metadata=build_info,
    )

    report = compare_saves(
        stock_run['saves'],
        mod_run['saves'],
        require_kinds=require_kinds,
        stock_nor=stock_run['nor_slices'],
        mod_nor=mod_run['nor_slices'],
    )
    report['firmware_id'] = firmware_id
    if build_info:
        report['build'] = build_info
    (output / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


def _exit_code_for(result: str) -> int:
    if result == 'pass':
        return 0
    if result == 'fail':
        return 1
    return 2


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    sub = parser.add_subparsers(dest='command', required=True)

    cmp_cmd = sub.add_parser('compare', help='compare two saved settings trace directories')
    cmp_cmd.add_argument('--stock', type=Path, required=True)
    cmp_cmd.add_argument('--mod', type=Path, required=True)
    cmp_cmd.add_argument('--out', type=Path)
    cmp_cmd.add_argument('--require-kind', action='append', dest='require_kinds')

    stock_cmd = sub.add_parser('record-stock', help='run stock firmware with native input and record saves')
    stock_cmd.add_argument('--firmware', default='xt3-511')
    stock_cmd.add_argument('--out', type=Path, required=True)

    run_cmd = sub.add_parser('run', help='run stock vs all-mods on the strict emulator and diff saves')
    run_cmd.add_argument('--firmware', default='xt3-511')
    run_cmd.add_argument('--out', type=Path, required=True)
    run_cmd.add_argument('--card', type=Path)
    run_cmd.add_argument('--build', type=Path)
    run_cmd.add_argument('--require-kind', action='append', dest='require_kinds')

    args = parser.parse_args(argv)
    if args.command == 'compare':
        stock_trace = load_trace(args.stock)
        mod_trace = load_trace(args.mod)
        require = tuple(args.require_kinds) if args.require_kinds else DEFAULT_REQUIRED_KINDS
        report = compare_saves(
            stock_trace['saves'],
            mod_trace['saves'],
            require_kinds=require,
            stock_nor=stock_trace['nor_slices'],
            mod_nor=mod_trace['nor_slices'],
        )
        if args.out is not None:
            args.out.parent.mkdir(parents=True, exist_ok=True)
            args.out.write_text(json.dumps(report, indent=2) + '\n')
        print(json.dumps(report, indent=2))
        return _exit_code_for(report['result'])

    if args.command == 'record-stock':
        from tools.walkthroughs.stock.inventory import StockInventory
        result = run_side(args.firmware, StockInventory(args.firmware), args.out, role='stock')
        print(json.dumps(dict(trace_dir=str(result['trace_dir']), saves=len(result['saves'])), indent=2))
        return 0

    require = tuple(args.require_kinds) if args.require_kinds else DEFAULT_REQUIRED_KINDS
    report = run_diff(
        args.firmware,
        args.out,
        card=args.card,
        build=args.build,
        require_kinds=require,
    )
    print(json.dumps(report, indent=2))
    return _exit_code_for(report['result'])


if __name__ == '__main__':
    sys.exit(main())
