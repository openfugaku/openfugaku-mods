"""Build ARM32 boot-patch artifacts from checked firmware inputs."""

import struct


# The X70 decoder at 0x2278..0x2344 saves LR for its return and does not
# otherwise consume it. Its nested calls keep their original return addresses.
# A sibling loader's callee carries the same evidence when its instructions
# match these bytes apart from moved data (firmware_update.same_code_but_data).
# Unknown callees cannot be relocated safely without the same evidence.
VERIFIED_CALLS = {
    (0x1d84, 0xeb00013b): (0x2278, 0xcc,
        '26e3c5e9d5876e68bd637f7ada6c786a7a38fdc4c11dc44d69e84934f871e46d'),
    # X20 1.03's section 4 reader: X70's 0x2278 for 16 KiB instead of 128 KiB blocks
    # (`lsr #0xe` for `lsr #0x11`, one more instruction for the remainder test). LR
    # appears only in its push {r4, r5, r6, fp, lr} and pop {r4, r5, r6, fp, pc}.
    (0x456c, 0xeb00013c): (0x4a64, 0xd0,
        '01870d1b65b52f72c0d7ed4b957a3952de9f7513868f59899d35fd7e93d13fb7'),
}
CALL_PROOF_FIRMWARE = 'x70-110'
# Every field of a published trigger. A fact this builder would not act on is refused.
TRIGGER_FIELDS = {'name', 'site', 'expected', 'kind', 'units', 'base_register', 'length_register',
                  'address_mask', 'access_alias', 'mod_barrier'}


class BuildError(ValueError):
    """An input or instruction cannot be represented safely."""


def arm_branch(site, target, *, link=False):
    """Encode an unconditional ARM B or BL, refusing out-of-range targets."""
    delta = target - (site + 8)
    if site & 3 or target & 3 or not -(1 << 25) <= delta < (1 << 25):
        raise BuildError('ARM branch target is unaligned or out of range')
    return (0xEB000000 if link else 0xEA000000) | ((delta >> 2) & 0xFFFFFF)


def arm_trampoline(site, original, address, apply_entry, group, *, range_registers=None,
                   address_mask=0xffffffff, access_alias=None, deferred_group=None):
    """Return (site instruction, trampoline) for a supported trigger.

    Supported displaced instructions are unconditional ARM BL, MOVW, and
    ordinary PC-independent MOV and ADD register instructions. Other
    instructions are refused until relocation has a verified implementation.
    BL runs before the group; the other instructions run afterward. The
    trampoline preserves registers and condition flags across the resident
    call, including the displaced call's result.

    `access_alias` is the alias stock copied a range through when the reported
    base is the linked address; runs are reached at run address + alias.
    """
    if not 0 <= group <= 255 or apply_entry & 3 or address & 3:
        raise BuildError('invalid ARM trampoline arguments')
    is_call = original >> 24 == 0xEB
    is_movw = (original & 0xFFF00000) == 0xE3000000 and ((original >> 12) & 15) != 15
    # MOV/MOVS Rd, Rm with an immediate shift, without PC operands.
    is_mov = (original & 0x0FEF0010) == 0x01A00000 and original >> 28 != 15
    is_mov = is_mov and ((original >> 12) & 15) != 15 and (original & 15) != 15
    # ADD/ADDS Rd, Rn, Rm with an immediate shift and no PC operands.
    is_add = (original & 0x0FE00010) == 0x00800000 and original >> 28 != 15
    is_add = is_add and all(reg != 15 for reg in
                            ((original >> 16) & 15, (original >> 12) & 15, original & 15))
    if not (is_call or is_movw or is_mov or is_add):
        raise BuildError(f'unsupported displaced ARM instruction {original:#010x}')
    words = []
    if is_call:
        offset = (original & 0xffffff) << 2
        if offset & (1 << 25):
            offset -= 1 << 26
        target = site + 8 + offset
        words.append(arm_branch(address, target, link=True))
        # A leaf callee returns with LR still holding our BL's return address;
        # restore its stock value. Otherwise preserve the LR the callee left.
        # Preserve the callee's flags and scratch registers during the check.
        words.extend((0xE92D0003, 0xE10F0000, 0xE59F1000, 0xE15E0001,
                      0x059FE000, 0xE12CF000, 0xE8BD0003))
    words.extend((
        0xE92D5FFF,  # push r0-r12, lr
        0xE10F0000,  # mrs r0, cpsr
        0xE92D0003,  # push r0, r1
        0xE1A0C00D,  # mov r12, sp (saved-register frame)
        0xE3CDD007,  # bic sp, sp, #7
        0xE24DD008,  # reserve an aligned word pair
        0xE58DC000,  # save the frame pointer across the C calls
    ))
    pc_loads = []
    mask_load = None
    if not isinstance(address_mask, int) or not 0 <= address_mask <= 0xffffffff:
        raise BuildError('invalid range address mask')
    if range_registers is not None:
        if (not isinstance(range_registers, (tuple, list)) or len(range_registers) != 2
                or any(not isinstance(reg, int) or isinstance(reg, bool) or not 0 <= reg <= 15
                       for reg in range_registers)):
            raise BuildError('invalid range registers')
        for destination, source in zip((1, 2), range_registers):
            if source == 13:
                words.append(0xE28C0000 | destination << 12 | 64)  # original SP
            elif source == 15:
                pc_loads.append(len(words))
                words.append(0xE59F0000 | destination << 12)  # original site PC
            else:
                offset = 60 if source == 14 else 8 + source * 4
                words.append(0xE59C0000 | destination << 12 | offset)
        if access_alias is not None:
            if not isinstance(access_alias, int) or not 0 < access_alias <= 0xffffffff \
                    or address_mask != 0xffffffff:
                raise BuildError('an access alias needs a nonzero alias and no address mask')
            mask_load = len(words)
            words.append(0)  # ldr r3, alias
        elif address_mask != 0xffffffff:
            # r3 = the reported base's alias bits, r1 = the base without them:
            # runs match on r1 and are reached at run address + r3.
            mask_load = len(words)
            words.extend((0, 0xE1C13003, 0xE0411003))  # ldr r3, mask; bic r3, r1, r3; sub r1, r1, r3
        else:
            words.append(0xE3A03000)  # mov r3, #0
    else:
        if access_alias is not None:
            raise BuildError('an access alias needs range registers')
        words.extend((0xE3A01000, 0xE3E02000, 0xE3A03000))  # whole range, no alias
    words.append(0xE3A00000 | group)
    load_index = len(words)
    words.extend((0, 0xE12FFF3C))  # ldr r12, apply address; blx r12
    extra_load = None
    if deferred_group is not None:
        if range_registers is None or not 0 <= deferred_group <= 255:
            raise BuildError('invalid deferred range group')
        if address_mask != 0xffffffff or access_alias is not None:
            # A deferred attempt runs while the reported block is unpublished
            # and guarded at its linked address; it has no safe access path.
            raise BuildError('deferred runs behind a guarded range trigger are unsupported')
        words.extend((0xE3A00000 | deferred_group, 0xE3A01000, 0xE3E02000, 0xE3A03000))
        extra_load = len(words)
        words.extend((0, 0xE12FFF3C))
    words.extend((
        0xE59DD000,  # restore the saved-register frame
        0xE8BD0003,  # pop r0, r1
        0xE12CF000,  # msr cpsr_fs, r0
        0xE8BD5FFF,  # pop r0-r12, lr
    ))
    if not is_call:
        words.append(original)
    words.append(0)  # ldr pc, resume address
    resume_index = len(words) - 1
    apply_literal = len(words)
    words.append(apply_entry)
    resume_literal = len(words)
    words.append(site + 4)
    if is_call:
        return_literal = len(words)
        words.append(address + 4)
        words[3] |= 4 * (return_literal - 3 - 2)
        words[5] |= 4 * (resume_literal - 5 - 2)
    if pc_loads:
        pc_literal = len(words)
        words.append(site + 8)
        for index in pc_loads:
            words[index] |= 4 * (pc_literal - index - 2)
    if mask_load is not None:
        mask_literal = len(words)
        words.append(access_alias if access_alias is not None else address_mask)
        words[mask_load] = 0xE59F3000 | (4 * (mask_literal - mask_load - 2))
    words[load_index] = 0xE59FC000 | (4 * (apply_literal - load_index - 2))
    if extra_load is not None:
        words[extra_load] = 0xE59FC000 | (4 * (apply_literal - extra_load - 2))
    words[resume_index] = 0xE59FF000 | (4 * (resume_literal - resume_index - 2))
    return arm_branch(site, address, link=is_call), struct.pack('<%dI' % len(words), *words)


def _number(value):
    return int(value, 0) if isinstance(value, str) else value


def _overlap(a, size, b, other_size):
    return a < b + other_size and b < a + size


def split_range_run(run, block_size):
    """Split a run where aligned stream blocks meet."""
    from tools.boot_patch.format import Run
    if block_size <= 0:
        raise BuildError('invalid stream block size')
    parts = []
    offset = 0
    while offset < len(run.new):
        address = run.address + offset
        length = min(len(run.new) - offset, block_size - (address % block_size))
        parts.append(Run(address, run.old[offset:offset+length],
                         run.new[offset:offset+length], run.executable,
                         unchecked=run.unchecked))
        offset += length
    return tuple(parts)


def scan_references(all_runs, masks):
    """Return recognizable run-to-run references for diagnostics."""
    from bisect import bisect_right
    ordered = sorted((run.address, run.address + len(run.new), index)
                     for index, (run, _) in enumerate(all_runs))
    starts = [row[0] for row in ordered]
    edges = set()
    for source_index, (run, _) in enumerate(all_runs):
        if run.address & 3:
            raise BuildError('referencing run is not word-aligned')
        for offset in range(0, len(run.new) - 3, 4):
            value = struct.unpack_from('<I', run.new, offset)[0]
            source = run.address + offset
            targets = {value & mask for mask in masks}
            if (run.executable and value & 0x0E000000 == 0x0A000000
                    and value >> 28 != 15):
                displacement = (value & 0xFFFFFF) << 2
                if displacement & (1 << 25):
                    displacement -= 1 << 26
                target = source + 8 + displacement
                targets.update(target & mask for mask in masks)
            for target in targets:
                index = bisect_right(starts, target) - 1
                if index >= 0:
                    low, high, target_index = ordered[index]
                    if target < high and target_index != source_index:
                        edges.add((source_index, target_index, source, target))

    return edges


def schedule_runs(all_runs, triggers, containing, clears, names, hook_trigger=0, *, startup_data=(),
                  code_phases=None):
    """Keep regions early and order every stock run after all regions.

    `hook_trigger` is the first trigger by which every unit the FujiMod flash
    update preloads is in RAM. Startup data hooks are installed earlier when
    their units and mod regions are available.
    """
    # Stock words and overrides wait for every mod region, including when no
    # recognizable reference exists. Regions retain their earliest safe group.
    # Mods are tested on SD boot v1, whose single RAM image holds the mod
    # regions and every unit before stock runs, so a hook may call into any of
    # them the moment it is live.
    assignments = []
    for run, group in all_runs:
        phase = 2 * group
        if triggers[group]['kind'] == 'range':
            previous = set(triggers[group-1]['units']) if group else set()
            arriving = set(triggers[group]['units']) - previous
            unit = containing(run.address, len(run.new))
            if unit is None or unit['name'] not in arriving:
                phase += 1
        assignments.append(phase)
    region_phases = [assignments[index] for index, (run, _) in enumerate(all_runs)
                     if containing(run.address, len(run.new)) is None]
    region_floor = max(region_phases, default=0)
    floor = max(region_floor, 2 * hook_trigger)
    startup_data = set(startup_data)
    code_phases = code_phases or {}
    for index, (run, _) in enumerate(all_runs):
        unit = containing(run.address, len(run.new))
        if run.address in code_phases:
            trigger_index = code_phases[run.address]
            desired = 2 * trigger_index
            # An overlay instruction becomes executable when its own block
            # is published, before the loader returns. Patch it through the
            # range trigger; earlier resident sites still wait for the final
            # overlays-ready barrier.
            source_trigger = assignments[index] // 2
            streamed = (triggers[trigger_index].get('mod_barrier', False)
                        and triggers[source_trigger]['kind'] == 'range'
                        and assignments[index] % 2 == 0)
            if streamed:
                trigger_index = source_trigger
                desired = assignments[index]
            if (unit is None or trigger_index >= len(triggers)
                    or assignments[index] > desired or region_floor > desired
                    or not all(unit['name'] in trigger['units']
                               for trigger in triggers[trigger_index:])
                    or any(_overlap(run.address, len(run.new), clear['address'], clear['size'])
                           and names.index(clear['done_after']) > trigger_index for clear in clears)):
                raise BuildError(f'code hook at {run.address:#x} cannot be installed at its declared phase')
            if triggers[trigger_index]['kind'] == 'range' and not streamed:
                raise BuildError('code phase needs a complete-load trigger')
            assignments[index] = desired
            continue
        if run.address in startup_data:
            if unit is None or assignments[index] != 0 or region_floor != 0:
                raise BuildError(f'startup data hook at {run.address:#x} cannot be installed at startup')
            continue
        if unit is None or assignments[index] >= floor:
            continue
        desired = floor
        trigger_index = desired // 2
        trigger = triggers[trigger_index]
        if trigger['kind'] == 'range' and desired % 2 == 0:
            previous = set(triggers[trigger_index-1]['units']) if trigger_index else set()
            if unit['name'] not in set(trigger['units']) - previous:
                desired += 1
        if not all(unit['name'] in t['units'] for t in triggers[trigger_index:]):
            raise BuildError(f'run at {run.address:#x} cannot move: source unit is not resident')
        later_clears = [clear['name'] for clear in clears
                        if _overlap(run.address, len(run.new), clear['address'], clear['size'])
                        and names.index(clear['done_after']) > trigger_index]
        if later_clears:
            raise BuildError(f'run at {run.address:#x} cannot move past clear {later_clears[0]}')
        assignments[index] = desired

    return assignments


def resident_restart(firmware_id):
    """The freestanding camera restart the resident part links for this body.

    The boot-patch library calls fm_camera_restart() through the
    processor-neutral restart interface; each processor generation's
    restart library implements it, and the firmware's link selects one.
    """
    from tools import firmware_registry

    processor = firmware_registry.load(firmware_id).get('generation', {}).get('processor')
    if processor == 'EXR Processor II':
        return 'restart/exr2', ('restart.c',)
    if processor == 'X-Processor Pro':
        return 'restart/xpp', ('park.c',)
    raise BuildError(f'no resident camera restart for {processor!r}')


def resident_marks(firmware_id):
    """Sources and include directories that record the resident apply's group times.

    Repository-relative paths. A processor without a boot timeline returns none,
    and resident.c's weak fm_boot_patch_group_mark does nothing.
    """
    from tools import firmware_registry

    processor = firmware_registry.load(firmware_id).get('generation', {}).get('processor')
    if processor == 'EXR Processor II':
        record = 'decomp/mods/lib/sd-boot-v2-stage2-record'
        return (('firmware/exr-processor/sd-boot-v2-stage3/resident_marks.c',),
                (f'{record}/include', f'{record}/exr2/include'))
    return (), ()


def link_resident(address, firmware_id):
    """Compile the resident apply implementation at its final RAM address.

    Returns the resident code, the apply entry offset and the camera restart
    offset, all relative to ``address``.
    """
    if resident_restart(firmware_id)[0] == 'restart/xpp':
        from tools.boot_patch.xpp_resident import link
        return link(address, firmware_id)
    import importlib.util
    import shlex
    import subprocess
    import sys
    import tempfile
    from pathlib import Path
    from elftools.elf.elffile import ELFFile

    root = Path(__file__).resolve().parents[2]
    from tools.boot_patch import format as fmt
    spec = importlib.util.spec_from_file_location('_boot_patch_toolchain', root / 'decomp/tools/build.py')
    toolchain = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(toolchain)
    component = root / 'decomp/mods/lib/patching'
    restart_lib, restart_sources = resident_restart(firmware_id)
    flags = shlex.split(toolchain.COMMON_FLAGS) + shlex.split(toolchain.DEFAULT_FLAGS)
    flags += ['-std=gnu99', '-O2', '-ffunction-sections', '-fdata-sections',
              '-I', str(component / 'include'),
              '-I', str(component.parent / 'boot-patch-format/include'),
              '-I', str(component.parent / 'caches/include'), '-I', str(component.parent / 'libc/include'),
              '-I', str(component.parent / 'restart/include'),
              '-I', str(component.parent / 'boot-handoff/include'),
              '-I', str(component.parent / 'word-access/include')]
    sources = [('resident', component / 'camera/resident.c'),
               ('cache_arm32', component.parent / 'caches/exr2/boot/cache_arm32.c'),
               ('word_access', component.parent / 'word-access/word_access.c')]
    sources += [(Path(name).stem, component.parent / restart_lib / name)
                for name in restart_sources]
    mark_sources, mark_includes = resident_marks(firmware_id)
    for include in mark_includes:
        flags += ['-I', str(root / include)]
    sources += [(Path(name).stem, root / name) for name in mark_sources]
    (root / '.tools').mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='boot-patch-link-', dir=root / '.tools') as temp:
        temp = Path(temp)
        objects = []
        for label, source in sources:
            obj = temp / (label + '.o')
            subprocess.run([str(toolchain.CC), *flags, '-c', str(source), '-o', str(obj)],
                           check=True, timeout=120)
            objects.append(str(obj))
        script = temp / 'resident.ld'
        script.write_text('ENTRY(fm_boot_patch_apply_group)\nSECTIONS {\n'
            f'  fm_boot_patch_resident = 0x{address:x};\n'
            f'  . = 0x{address + fmt.RESIDENT_DATA_OFFSET:x};\n'
            '  .text : { *(.text*) *(.rodata*) }\n'
            '  .data : { *(.data*) }\n  .bss : { *(.bss*) *(COMMON) }\n}\n')
        output = temp / 'resident.elf'
        subprocess.run([str(toolchain.CC), '-nostdlib', '-Wl,--gc-sections', '-T', str(script),
                        *objects, '-o', str(output)], check=True, timeout=120)
        with output.open('rb') as stream:
            elf = ELFFile(stream)
            symbols = {s.name: s['st_value'] for s in elf.get_section_by_name('.symtab').iter_symbols()}
            if symbols.get('fm_boot_patch_resident') != address:
                raise BuildError('resident header linked at the wrong address')
            code = bytearray()
            for section in elf.iter_sections():
                if not section['sh_flags'] & 2 or not section['sh_size']:
                    continue
                start = section['sh_addr'] - address - fmt.RESIDENT_DATA_OFFSET
                if start < 0 or section['sh_type'] == 'SHT_NOBITS' or section['sh_flags'] & 1:
                    raise BuildError('resident code has writable or uninitialized storage')
                if start < len(code):
                    raise BuildError('resident sections overlap')
                code.extend(bytes(start - len(code)))
                code.extend(section.data())
            entry = symbols['fm_boot_patch_apply_group'] - address
            restart = symbols['fm_camera_restart'] - address
            return bytes(code), entry, restart


BOOT_FILES_MAGIC = 0x46424D46  # lib/boot-files FM_BOOT_FILES_MAGIC
BOOT_FILE_PATH_SIZE = 52
BOOT_FILE_UNREAD = -1


def boot_file_directory(manifest, resident_space):
    """The image's boot-file directory: (address, bytes without buffers), or None.

    Every linked library's "boot_files" get a record and a buffer one byte
    larger than max_bytes, for the NUL stage 3 writes after the text. The
    directory sits at the top of the resident space, on a cache line."""
    files = {}
    for lib in manifest.get('libs', []):
        for item in lib.get('boot_files', []):
            files[item['path']] = max(files.get(item['path'], 0), item['max_bytes'])
    if not files:
        return None
    records = 16 + 64 * len(files)
    table, cursor = bytearray(), records
    for path, size in sorted(files.items()):
        capacity = size + 1
        name = path.encode('ascii')
        if len(name) >= BOOT_FILE_PATH_SIZE:
            raise BuildError(f'boot file path too long: {path}')
        table += name.ljust(BOOT_FILE_PATH_SIZE, b'\0') + struct.pack('<IIi', capacity, cursor,
                                                                       BOOT_FILE_UNREAD)
        cursor += (capacity + 3) & ~3
    end = resident_space['address'] + resident_space['size']
    address = (end - cursor) & ~31
    return address, struct.pack('<4I', BOOT_FILES_MAGIC, len(files), cursor, 0) + bytes(table)


def stage1_start_runs(firmware_id):
    """Write stock's start address back into stage 1's first instruction's literal.

    Automatic boot replaces that address in internal flash so the boot ROM
    starts its loader. The button SD boot loader starts stage 1 through the
    same address after this patch is applied, so without this write a button
    boot on a camera with automatic boot installed runs FujiMod's boot a second
    time. The address in RAM is stock or the automatic-boot loader's, so the
    write is unchecked. Firmwares without NAND-boot facts get no run.
    """
    import struct
    from tools import firmware_registry, sd_boot_v2_stage1_internal_flash as flash
    from tools.boot_patch import format as fmt
    if not flash.document_path(firmware_registry.load(firmware_id)).is_file():
        return []
    vector = flash.load_facts(firmware_id)[1]['stage1']['entry']
    return [fmt.Run(vector['literal_address'], bytes(4), struct.pack('<I', vector['literal']),
                    True, unchecked=True)]


def build_boot_patch(facts, official_dat, mod_image, our_dat=None):
    """Build a patch from a catalog document, the stock DAT and an image-build directory.

    A supplied FujiMod DAT, for a body whose mod target has a flash-update
    policy, is independently decoded and checked against the runs and preload
    storage before the patch is returned.
    """
    import hashlib
    import json
    from pathlib import Path
    from tools import firmware_registry
    from tools.boot_patch import dat, format as fmt
    from tools.sd_boot import mods

    if firmware_registry.load(facts['firmware_id']).get('generation', {}).get('processor') == 'X-Processor Pro':
        from tools.boot_patch.xpp import build
        if our_dat is not None:
            raise BuildError('XPP boot patches consume image builds, not modified DAT files')
        return build(facts, official_dat, mod_image)
    stock = dat.decode(official_dat)
    if facts.get('isa') != 'arm32' or stock.source_sha256 != facts.get('update_sha256'):
        raise BuildError('firmware identity or ISA differs from boot-patch facts')
    directory = Path(mod_image)
    manifest = json.loads((directory / 'manifest.json').read_text())
    firmware_id = facts['firmware_id']
    if (manifest.get('target') != firmware_id or manifest.get('mode') != 'image' or
            manifest.get('firmware_sha256') != stock.source_sha256):
        raise BuildError('mod image identifies a different firmware or mode')
    from decomp.tools import mod_phase

    try:
        mod_phase.enforce_streamed(directory, manifest, firmware_registry.load(firmware_id))
    except (KeyError, OSError, ValueError) as error:
        raise BuildError(f'streamed residency check failed: {error}') from error
    identity = firmware_registry.release_identity(firmware_id)
    triggers = list(facts['triggers'])
    if not triggers:
        raise BuildError('no boot-patch triggers')
    code_hooks = [word for word in manifest.get('words', []) if word.get('site_kind') == 'code']
    code_overrides = [row for row in manifest.get('overrides', [])
                      if row.get('placement') == 'in-place' and 'phase' in row]
    overlay_hooks = any(row.get('phase') == 'overlays' for row in (*code_hooks, *code_overrides))
    if overlay_hooks:
        barriers = [row for row in manifest.get('symbols', []) if row['name'] == 'x70mod_overlays_ready']
        if len(barriers) != 1:
            raise BuildError('overlay-phase code hooks need one overlays-ready barrier')
        triggers.append(dict(name='mod-overlays-ready', kind='once',
                             site=_number(barriers[0]['address']), expected=0xe1a00000,
                             units=list(triggers[-1]['units']), mod_barrier=True))
    for trigger in triggers:
        unknown = set(trigger) - TRIGGER_FIELDS
        if unknown:
            raise BuildError(f"trigger {trigger.get('name')} has fields this builder does not know: "
                             + ', '.join(sorted(unknown)))
        if trigger['kind'] == 'once':
            if any(trigger.get(field) is not None for field in
                   ('base_register', 'length_register', 'access_alias')):
                raise BuildError('once trigger names range operands')
        elif trigger['kind'] == 'range':
            for field in ('base_register', 'length_register'):
                reg = trigger.get(field)
                if not isinstance(reg, str) or not reg.startswith('r') or not reg[1:].isdigit() or int(reg[1:]) > 15:
                    raise BuildError('invalid range trigger register')
        else:
            raise BuildError('unknown trigger kind')
    names = [t['name'] for t in triggers]
    if len(set(names)) != len(names):
        raise BuildError('duplicate trigger name')
    fact_units = facts['units']
    unit_names = {unit['name'] for unit in fact_units}
    if len(unit_names) != len(fact_units) or not set(facts['stage3_resident']) <= unit_names:
        raise BuildError('invalid catalog unit names or stage-3 residency')
    for trigger in triggers:
        if not set(trigger['units']) <= unit_names:
            raise BuildError('trigger names an unknown unit')
    spaces = (facts['resident_space'], facts['trampoline_space'])
    for index, space in enumerate(spaces):
        if (space['address'] & 3 or space['size'] <= 0 or
                space['address'] + space['size'] > 0x40000000):
            raise BuildError('invalid boot-patch space')
        if any(_overlap(space['address'], space['size'], row['address'], row['size'])
               for row in (*fact_units, *facts['clears'], *spaces[:index])):
            raise BuildError('boot-patch space overlaps a unit, clear, or other space')
    for row in fact_units:
        unit = stock.covering(row['address'], row['size'])
        if unit is None or hashlib.sha256(unit.data[row['address']-unit.address:
                row['address']-unit.address+row['size']]).hexdigest() != row['sha256']:
            raise BuildError('unit differs from catalog: ' + row['name'])

    def containing(address, size):
        found = [u for u in fact_units if u['address'] <= address and
                 address + size <= u['address'] + u['size']]
        if len(found) > 1:
            raise BuildError('overlapping catalog units')
        return found[0] if found else None

    def group_for(address, size, unit):
        last = -1
        for clear in facts['clears']:
            if _overlap(address, size, clear['address'], clear['size']):
                try:
                    last = max(last, names.index(clear['done_after']))
                except ValueError as error:
                    raise BuildError('clear refers to an unknown trigger') from error
        for index, trigger in enumerate(triggers):
            if index >= last and (unit is None or all(
                    unit['name'] in later['units'] for later in triggers[index:])):
                return index
        raise BuildError(f'no safe trigger for {address:#x}+{size:#x}')

    groups = [[] for _ in triggers]
    all_runs = []
    for word in manifest.get('words', []):
        address, old, new = (_number(word[k]) for k in ('address', 'old', 'new'))
        unit = containing(address, 4)
        source = stock.covering(address, 4)
        if address & 3 or unit is None or source is None:
            raise BuildError(f'word does not fit a catalog unit: {address:#x}')
        original = source.data[address - source.address:address - source.address + 4]
        if original != struct.pack('<I', old):
            raise BuildError(f'stock word differs at {address:#x}')
        run = fmt.Run(address, original, struct.pack('<I', new), unit['executable'])
        all_runs.append((run, group_for(address, 4, unit)))
    for override in manifest.get('overrides', []):
        if override['placement'] == 'region':
            continue  # Its stock redirect is already in the word table.
        if override['placement'] != 'in-place':
            raise BuildError('unknown override placement')
        address = _number(override['address'])
        size = _number(override['size'])
        if address != _number(override['stock']) or size <= 0 or size > _number(override['extent']):
            raise BuildError('invalid in-place override extent')
        unit = containing(address, size)
        source = stock.covering(address, size)
        candidates = [entry for entry in manifest.get('sections', {}).values()
                      if _number(entry['address']) <= address and
                      address + size <= _number(entry['address']) + _number(entry['size'])]
        if unit is None or source is None or len(candidates) != 1:
            raise BuildError('in-place override does not fit a stock unit and image section')
        entry = candidates[0]
        data = mods.read_file(directory, entry)
        offset = address - _number(entry['address'])
        if len(data) != _number(entry['size']):
            raise BuildError('override image section size differs')
        original = source.data[address-source.address:address-source.address+size]
        run = fmt.Run(address, original, data[offset:offset+size], unit['executable'])
        all_runs.append((run, group_for(address, size, unit)))
    zero_runs = []
    boot_files = boot_file_directory(manifest, facts['resident_space'])
    pending_words = {}
    if boot_files is not None:
        rows = [row for row in manifest.get('symbols', [])
                if row['name'] == 'fm_boot_files_directory']
        if len(rows) != 1 or rows[0].get('size') != 4:
            raise BuildError('boot files need lib/boot-files linked into the image')
        pending_words[_number(rows[0]['load_address'])] = boot_files[0]
    for region in manifest.get('regions', []):
        data = mods.read_file(directory, region)
        address = _number(region['address'])
        for word, value in list(pending_words.items()):
            if address <= word and word + 4 <= address + len(data):
                if region.get('initialization') == 'runtime-zero':
                    raise BuildError('boot-file directory word is not initialized data')
                data = data[:word - address] + struct.pack('<I', value) + data[word - address + 4:]
                del pending_words[word]
        if region.get('initialization') == 'runtime-zero':
            # Stock never writes this RAM, so it holds power-on contents. Stage 3
            # zeroes it before stock runs: mod hooks can read it before the mod
            # initializers clear it.
            if any(data) or address & 3 or len(data) != _number(region['size']):
                raise BuildError('invalid runtime-zero region')
            zero_runs.append(fmt.Run(address, bytes(len(data)), data, False, unchecked=True))
            continue
        if not data or address & 3 or len(data) != _number(region['size']):
            raise BuildError('invalid mod region')
        if any(_overlap(address, len(data), u['address'], u['size']) for u in fact_units):
            raise BuildError('mod region overlaps an initialized unit')
        run = fmt.Run(address, bytes(len(data)), data, True, unchecked=True)
        all_runs.append((run, group_for(address, len(data), None)))
    for i, (run, group) in enumerate(all_runs):
        if any(_overlap(run.address, len(run.new), other.address, len(other.new))
               for other, _ in all_runs[:i]):
            raise BuildError('mod runs overlap')
        for space in (facts['resident_space'], facts['trampoline_space']):
            if _overlap(run.address, len(run.new), space['address'], space['size']):
                raise BuildError('mod run overlaps boot-patch space')

    # The image sections are the mod builder's complete stock-unit outputs.
    # Refuse any changes not represented by the word and override runs.
    for name, section in manifest.get('sections', {}).items():
        if not section.get('changed'):
            continue
        address, size = _number(section['address']), _number(section['size'])
        source = stock.covering(address, size)
        if source is None:
            raise BuildError('modified image section is not a stock unit: ' + name)
        expected = bytearray(source.data[address-source.address:address-source.address+size])
        for run, _ in all_runs:
            if address <= run.address and run.address + len(run.new) <= address + size:
                offset = run.address - address
                expected[offset:offset+len(run.new)] = run.new
        if bytes(expected) != mods.read_file(directory, section):
            raise BuildError('image section contains unaccounted changes: ' + name)

    # Reference detection reports incomplete evidence; it never schedules.
    masks = {0xffffffff}
    masks.update(trigger.get('address_mask', 0xffffffff) for trigger in triggers)
    masks.update(~trigger['access_alias'] & 0xffffffff for trigger in triggers
                 if trigger.get('access_alias') is not None)
    edges = scan_references(all_runs, masks)
    from tools.firmware_update import boot_schedule
    try:
        policy = boot_schedule(firmware_id)
    except ValueError as error:
        raise BuildError(f'stock loader preload ABI unavailable: {error}') from error
    # The stock loader streams overlay units in blocks of the flash alignment.
    block_size = policy['alignment']
    hook_trigger = hook_trigger_index(policy, stock, fact_units, triggers)
    startup_data = {_number(word['address']) for word in manifest.get('words', [])
                    if word.get('site_kind') == 'data-word' and word.get('phase') == 'startup'}
    phase_indices = {'startup': 0, 'main': hook_trigger}
    if overlay_hooks:
        phase_indices['overlays'] = len(triggers) - 1
    code_phases = {}
    for row in (*code_hooks, *code_overrides):
        phase = row.get('phase')
        if phase not in phase_indices:
            raise BuildError(f'invalid code hook phase {phase!r}')
        code_phases[_number(row['address'])] = phase_indices[phase]
    assignments = schedule_runs(all_runs, triggers, containing, facts['clears'], names,
                                hook_trigger, startup_data=startup_data, code_phases=code_phases)
    later = sum(assignments[source] < assignments[target] for source, target, _, _ in edges)
    print(f'boot-patch: {len(edges)} detected references; {later} point to later groups '
          '(diagnostic only)')

    phases = []
    for index, trigger in enumerate(triggers):
        phases.append(2 * index)
        if trigger['kind'] == 'range' and 2 * index + 1 in assignments:
            phases.append(2 * index + 1)
    phase_group = {phase: index for index, phase in enumerate(phases)}
    groups = [[] for _ in phases]
    # A startup data hook can expose a pointer immediately. Initialize every
    # mod region before publishing any stock hook in the same group.
    ordered = sorted(zip(all_runs, assignments),
                     key=lambda item: containing(item[0][0].address, len(item[0][0].new)) is not None)
    for (run, _), phase in ordered:
        group = phase_group[phase]
        trigger_index = phase // 2
        if triggers[trigger_index]['kind'] == 'range':
            if phase % 2 == 0:
                groups[group].extend(split_range_run(run, block_size))
            else:
                # A deferred run in a streamed unit must wait for every block
                # it occupies, even if all of its targets are also deferred.
                unit = containing(run.address, len(run.new))
                previous = set(triggers[trigger_index-1]['units']) if trigger_index else set()
                arriving = set(triggers[trigger_index]['units']) - previous
                if unit is not None and unit['name'] in arriving:
                    anchor = fmt.Run(run.address, run.old, run.old)
                    groups[phase_group[phase-1]].extend(split_range_run(anchor, block_size))
                groups[group].extend(split_range_run(run, block_size)
                                     if unit is None else (run,))
        else:
            groups[group].extend(split_range_run(run, block_size)
                                 if containing(run.address, len(run.new)) is None else (run,))
    all_runs = [(run, phase_group[phase]) for (run, _), phase in zip(all_runs, assignments)]

    # The early-init bl at cpu_process_entry runs before stock hooks may go
    # live on this path, so when it was held back the early inits are called
    # once its group is written, before any other hook in that group runs.
    symbols = {row['name']: _number(row['address']) for row in manifest.get('symbols', [])}
    for index, word in enumerate(manifest.get('words', [])):
        if word.get('name') != 'x70mod_init_thunk':
            continue
        run, group = all_runs[index]
        natural = group_for(run.address, 4, containing(run.address, 4))
        if assignments[index] == 2 * natural:
            continue
        if triggers[assignments[index] // 2]['kind'] != 'once':
            raise BuildError('early inits deferred to a range trigger')
        if 'x70mod_init_early_call' not in symbols:
            raise BuildError('mod image lacks x70mod_init_early_call')
        groups[group].append(fmt.Run(symbols['x70mod_init_early_call'], b'', b'', call=True))

    code, entry, _ = link_resident(facts['resident_space']['address'], firmware_id)
    checks, immediate, restores = [], list(zero_runs) + stage1_start_runs(firmware_id), []
    cursor = facts['trampoline_space']['address']
    for index, trigger in enumerate(triggers):
        site, expected = trigger['site'], trigger['expected']
        unit = containing(site, 4)
        source = stock.covering(site, 4)
        old = struct.pack('<I', expected)
        barrier = trigger.get('mod_barrier', False)
        if not barrier and (unit is None or source is None or source.data[site-source.address:site-source.address+4] != old):
            raise BuildError(f'trigger stock instruction differs at {site:#x}')
        if expected >> 24 == 0xEB:
            proof = VERIFIED_CALLS.get((site, expected))
            if proof is None:
                raise BuildError('displaced call has no LR-independence proof')
            call_address, call_size, digest = proof
            call_unit = stock.covering(call_address, call_size)
            if call_unit is None:
                raise BuildError('displaced call proof does not match stock bytes')
            callee = call_unit.data[call_address-call_unit.address:
                                    call_address-call_unit.address+call_size]
            if hashlib.sha256(callee).hexdigest() != digest:
                from tools.firmware_update import same_code_but_data
                reference = dat.decode(firmware_registry.source_path(
                    firmware_registry.load(CALL_PROOF_FIRMWARE)))
                proven = reference.covering(call_address, call_size)
                proven = proven and proven.data[call_address-proven.address:
                                                call_address-proven.address+call_size]
                if (not proven or hashlib.sha256(proven).hexdigest() != digest
                        or not same_code_but_data(callee, proven)):
                    raise BuildError('displaced call proof does not match stock bytes')
        range_registers = None
        if trigger['kind'] == 'range':
            range_registers = tuple(int(trigger[field][1:]) for field in
                                    ('base_register', 'length_register'))
        group_index = phase_group[2 * index]
        deferred = phase_group.get(2 * index + 1)
        hook, trampoline = arm_trampoline(site, expected, cursor,
                                          facts['resident_space']['address'] + entry, group_index,
                                          range_registers=range_registers,
                                          address_mask=trigger.get('address_mask', 0xffffffff),
                                          access_alias=trigger.get('access_alias'),
                                          deferred_group=deferred)
        if cursor + len(trampoline) > facts['trampoline_space']['address'] + facts['trampoline_space']['size']:
            raise BuildError('trampolines exceed reserved space')
        # Reserved trampoline RAM is never initialized by stock, so its
        # power-on contents are arbitrary on the camera; it is not checked.
        immediate.append(fmt.Run(cursor, bytes(len(trampoline)), trampoline, True))
        hook_run = fmt.Run(site, old, struct.pack('<I', hook), True)
        if barrier:
            matches = [(group, position, run) for group in groups[:group_index]
                       for position, run in enumerate(group)
                       if run.address <= site and site + 4 <= run.address + len(run.new)
                       and containing(run.address, len(run.new)) is None]
            if len(matches) != 1:
                raise BuildError('overlays-ready barrier is not in one earlier mod-region run')
            group, position, run = matches[0]
            offset = site - run.address
            if run.new[offset:offset + 4] != old:
                raise BuildError('overlays-ready barrier is not a NOP')
            data = run.new[:offset] + hook_run.new + run.new[offset + 4:]
            group[position] = fmt.Run(run.address, run.old, data, run.executable,
                                      unchecked=run.unchecked)
            groups[group_index].append(fmt.Run(site, hook_run.new, old, True))
            cursor += len(trampoline)
            continue
        if trigger['kind'] == 'range':
            # A range trigger fires again after its last block; the final
            # group restores its stock instruction.
            restores.append(fmt.Run(site, struct.pack('<I', hook), old, True))
        if any(_overlap(site, 4, run.address, len(run.new)) for run, _ in all_runs):
            raise BuildError('trigger hook overlaps a mod run')
        if (unit['name'] in facts['stage3_resident'] and not any(
                _overlap(site, 4, clear['address'], clear['size']) for clear in facts['clears'])):
            checks.append(fmt.Check(site, old))
            immediate.append(hook_run)
        else:
            installer = group_for(site, 4, unit)
            if installer >= index:
                raise BuildError('trigger cannot be installed before it fires')
            groups[phase_group[2 * installer]].append(hook_run)
        cursor += len(trampoline)
    for index, group in enumerate(groups):
        for run in group:
            for other in group:
                if run is not other and _overlap(run.address, len(run.new), other.address, len(other.new)):
                    raise BuildError('trigger hook overlaps a mod run')
    if pending_words:
        raise BuildError('boot-file directory word is outside the mod regions')
    patch = fmt.Patch(identity, tuple(checks), tuple(immediate),
        tuple(fmt.Group(tuple(group), triggers[phase // 2]['site'])
              for group, phase in zip(groups, phases)) +
        ((fmt.Group(tuple(restores), 0),) if restores else ()),
        facts['resident_space']['address'], code, entry,
        **(dict(boot_files=boot_files[1], boot_files_address=boot_files[0]) if boot_files else {}),
        pack_resident=True)
    encoded = fmt.encode(patch)
    resident_size = struct.unpack_from('<I', encoded, fmt.HEADER_FIELDS['resident_size'])[0]
    limit = (boot_files[0] - facts['resident_space']['address'] if boot_files
             else facts['resident_space']['size'])
    if resident_size > limit:
        raise BuildError('resident part exceeds reserved space' +
                         (' below the boot-file directory' if boot_files else ''))
    if len(encoded) > facts['resident_space']['size']:
        raise BuildError('patch file exceeds the resident space stage 3 reads it into')
    if in_place_shortfall(encoded, facts['resident_space']['size']) > 0:
        raise BuildError('the packed resident part cannot decode in place: stage 3 would '
                         'overwrite patch bytes it has not read')
    if our_dat is not None:
        cross_check(facts, stock, directory, manifest, all_runs, our_dat)
    return encoded


# EXR II stage 3's FM_STAGE3_PATCH_STAGE_ALIGNMENT: its SD driver reads a
# destination off a sector boundary one sector at a time over PIO.
STAGE_ALIGNMENT = 512


def in_place_shortfall(encoded, buffer_size):
    """Bytes missing for stage 3 to decode ``encoded`` in place, or zero or less.

    Stage 3 stages the file as high in its patch buffer as it fits on a
    sector boundary (``STAGE_ALIGNMENT``) and writes the resident part from the buffer's start
    (the resident address). The head copy and the decode must stay at or
    below the next literal word they read."""
    from tools.boot_patch import format as fmt, word_lz

    fields = fmt.HEADER_FIELDS
    size, = struct.unpack_from('<I', encoded, fields['file_size'])
    resident_offset, = struct.unpack_from('<I', encoded, fields['resident_offset'])
    staged = (buffer_size - size) & ~(STAGE_ALIGNMENT - 1)
    if not struct.unpack_from('<H', encoded, fields['flags'])[0] & fmt.FLAG_RESIDENT_PACKED:
        return 0 - (staged + resident_offset)
    stored, literal_size = struct.unpack_from('<II', encoded, fields['resident_stored_size'])
    head, = struct.unpack_from('<I', encoded, resident_offset + 0x14)
    literals = encoded[resident_offset + head:resident_offset + head + literal_size]
    control = encoded[resident_offset + head + literal_size:resident_offset + stored]
    return word_lz.lead(literals, control) - (staged + resident_offset)


def flash_preload_policy(firmware_id):
    """The mod target's checked FujiMod flash-update policy, with its storage."""
    import json
    from pathlib import Path
    from tools import firmware_registry as registry

    entry = registry.load(firmware_id)
    root = Path(__file__).resolve().parents[2]
    target = json.loads((root / 'decomp/mods/targets' / (firmware_id + '.json')).read_text())
    if target['firmware'] != firmware_id or target['firmware_sha256'] != entry['source']['sha256']:
        raise BuildError('mod target differs from the firmware')
    policy = target.get('flash_update')
    if not policy or policy.get('format') != 'exr2-type4':
        raise BuildError('firmware has no checked flash preload policy')
    return policy


def hook_trigger_index(policy, stock, fact_units, triggers):
    """The first trigger by which every flash-preloaded unit is in RAM."""
    preloaded = set()
    for unit_id in policy['preload_units']:
        sources = [unit for unit in stock.units if unit.section_id == unit_id]
        if len(sources) != 1:
            raise BuildError('preload unit is missing or ambiguous')
        names = [row['name'] for row in fact_units if row['address'] == sources[0].address]
        if len(names) != 1:
            raise BuildError('preload unit has no catalog unit')
        preloaded.add(names[0])
    for index, trigger in enumerate(triggers):
        if preloaded <= set(trigger['units']):
            return index
    raise BuildError('no trigger has every flash-preloaded unit in RAM')


def cross_check(facts, stock, directory, manifest, runs, our_dat):
    """Compare decoded initialized units and the flash preload allocation."""
    from pathlib import Path
    from tools import firmware_registry as registry, sd_boot_v2_stage1_internal_flash
    from tools.boot_patch import dat
    from tools.sd_boot import mods

    supplied = Path(our_dat).read_bytes() if not isinstance(our_dat, (bytes, bytearray)) else bytes(our_dat)
    try:
        delivered = dat.decode(supplied)
    except (dat.DatError, ValueError) as error:
        raise BuildError(f'FujiMod DAT differs or cannot be decoded: {error}') from error
    entry = registry.load(facts['firmware_id'])
    if entry['source']['sha256'] != stock.source_sha256:
        raise BuildError('catalog firmware differs from registered stock DAT')
    policy = flash_preload_policy(facts['firmware_id'])
    regions = []
    for item in manifest.get('regions', []):
        if item.get('initialization') != 'runtime-zero':
            regions.append((_number(item['address']), mods.read_file(directory, item)))
    exempt = []
    if regions:
        _, document, _ = sd_boot_v2_stage1_internal_flash.load_facts(facts['firmware_id'])
        space = document['code_space']
        exempt = [(space['address'], space['capacity']), (policy['preload']['call'], 4)]

    for source in stock.units:
        address, size = source.address, source.size
        output = delivered.covering(address, size)
        if output is None or output.address != address or output.size != size:
            raise BuildError('FujiMod DAT differs in unit layout: ' + source.name)
        expected = bytearray(source.data[address-source.address:address-source.address+size])
        for run, _ in runs:
            if address <= run.address and run.address + len(run.new) <= address + size:
                offset = run.address - address
                expected[offset:offset + len(run.new)] = run.new
        actual = bytearray(output.data[address-output.address:address-output.address+size])
        for low, length in exempt:
            start, end = max(address, low), min(address + size, low + length)
            if start < end:
                actual[start-address:end-address] = expected[start-address:end-address]
        if actual != expected:
            raise BuildError('FujiMod DAT differs in unit: ' + source.name)

    if regions:
        for unit_id in policy['preload_units']:
            candidates = [unit for unit in delivered.units if unit.section_id == unit_id]
            if len(candidates) != 1:
                raise BuildError('preload unit is missing or ambiguous')
            unit = candidates[0]
            regions.append((unit.address, unit.data))
        storage = policy['preload_flash_offset']
        end = storage + policy['preload_flash_capacity']
        alignment = policy['alignment']
        inverted = registry.invert(supplied)
        stock_inverted = registry.invert(registry.source_path(entry).read_bytes())
        bias = delivered.section_table['bias']
        for _, data in regions:
            allocated = (len(data) + alignment - 1) // alignment * alignment
            if storage + allocated > end or inverted[bias + storage:bias + storage + len(data)] != data:
                raise BuildError('FujiMod DAT differs in preload storage')
            padding = slice(bias + storage + len(data), bias + storage + allocated)
            if inverted[padding] != stock_inverted[padding]:
                raise BuildError('FujiMod DAT differs in preload padding')
            storage += allocated
        remainder = slice(bias + storage, bias + end)
        if inverted[remainder] != stock_inverted[remainder]:
            raise BuildError('FujiMod DAT has unexpected preload storage bytes')


def main(argv=None):
    import argparse
    import json
    from pathlib import Path

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--facts', required=True, type=Path)
    parser.add_argument('--official-dat', required=True, type=Path)
    parser.add_argument('--mod-image', required=True, type=Path)
    parser.add_argument('--our-dat', required=True, type=Path)
    parser.add_argument('--output', required=True, type=Path)
    args = parser.parse_args(argv)
    facts = json.loads(args.facts.read_text())
    result = build_boot_patch(facts, args.official_dat, args.mod_image, args.our_dat)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes(result)
    print(f'{args.output}: {len(result)} bytes')


if __name__ == '__main__':
    main()
