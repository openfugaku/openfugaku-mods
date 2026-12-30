"""Inspect linked relocations for references to not-yet-loaded stock units."""
from bisect import bisect_right
from collections import deque
import hashlib
import json
import struct

from elftools.elf.relocation import RelocationSection

from decomp.tools import mod_elf, mod_entry, mod_thumb
from tools import stock_facts

PHASES = ('startup', 'main', 'overlays')
# lib/work's scheduling calls: before the main phase they only mark work
# pending (work.c schedule()), and the work runs as a root at its own phase.
SCHEDULING = frozenset(('FM_Work_schedule', 'FM_Work_scheduleAfter'))
# Disambiguates a phased code-word hook from a phased data-word hook.
CODE_SITE = 0x100


def has_declared_code_phase(data, phase):
    """Read code-phase tags from a relocatable object before final linking."""
    image = mod_elf.load_elf(data)
    metadata = image.get_section_by_name('.x70mod.hook_phases')
    if metadata is None:
        return False
    pointer_size = image.elfclass // 8
    width = 2 * pointer_size
    if pointer_size not in (4, 8) or metadata['sh_size'] % width:
        raise ValueError('invalid hook phase metadata size')
    raw = metadata.data()
    return any(struct.unpack_from('<I', raw, offset + pointer_size)[0]
               == CODE_SITE | (PHASES.index(phase) + 1)
               for offset in range(0, len(raw), width))


def has_overlay_code_site(summaries, symbols, ranges):
    """Find code hooks whose implicit phase is overlays before image linking."""
    from decomp.tools import mod_port

    for _, path, summary in summaries:
        if not summary['sizes'].get('.x70mod.hooks', 0):
            continue
        image = mod_elf.load_elf(path.read_bytes())
        metadata = image.get_section_by_name('.x70mod.hook_phases')
        data_hooks = set()
        if metadata is not None:
            raw = metadata.data()
            for relocations in image.iter_sections():
                if (not isinstance(relocations, RelocationSection)
                        or image.get_section(relocations['sh_info']).name != metadata.name):
                    continue
                table = image.get_section(relocations['sh_link'])
                for relocation in relocations.iter_relocations():
                    offset = relocation['r_offset']
                    if offset % 8 or offset + 8 > len(raw):
                        raise ValueError('invalid hook phase metadata relocation')
                    target = table.get_symbol(relocation['r_info_sym'])
                    hook_offset = target['st_value'] + struct.unpack_from('<I', raw, offset)[0]
                    encoded = struct.unpack_from('<I', raw, offset + 4)[0]
                    if not encoded & CODE_SITE:
                        data_hooks.add(hook_offset // 20)
        _, hooks = mod_port.object_inputs(path)
        for index, hook in enumerate(hooks):
            kind = hook['kind']
            if kind not in (1, 2, 3, 4, 5, 8, mod_entry.ENTRY_KIND) or index in data_hooks:
                continue
            if kind == 4:
                address = symbols.get(hook['name'])
            elif hook.get('site'):
                name, addend = hook['site']
                base = symbols.get(name)
                address = None if base is None else base + (0 if kind == 8 else addend)
            else:
                address = hook['address']
            if address is not None and phase_at(ranges, address) == 'overlays':
                return True
    return False


def _kernel_bss_ranges(firmware, units):
    """Recover kernel-owned zero fills from the registered raw unit bytes."""
    if firmware.get('generation', {}).get('processor') != 'EXR Processor II':
        return []
    from tools import firmware_registry
    from tools.bringup.locators.boot_patch import _kernel_clears
    from tools.firmware_bytes import INVERT

    ranges = []
    with firmware_registry.source_path(firmware).open('rb') as source:
        for unit in units:
            if unit['role'] != 'kernel' or unit.get('bss_size'):
                continue
            info = unit['source']
            if info['compression'] != 'raw':
                raise ValueError(f"{firmware['id']}: kernel source is not raw")
            source.seek(info['dat_offset'])
            data = source.read(info['size']).translate(INVERT)
            if len(data) != info['decoded_size'] or hashlib.sha256(data).hexdigest() != info['sha256']:
                raise ValueError(f"{firmware['id']}: kernel unit does not match registered load map")
            kernel = dict(name=f"kernel{unit['id']}", address=unit['address'], size=len(data), data=data)
            ranges.extend((item['address'], item['size'], 'startup') for item in _kernel_clears(kernel))
    return ranges


def phase_ranges(firmware, *, infer_kernel_bss=True, device_selector=None):
    """Resolve application unit ranges from this registered update's load map.

    The resident application immediately before the overlay arena is the main
    unit; earlier resident and kernel units are present at startup. Overlay
    banks are loaded separately. A flat update without an overlay arena loads
    every unit at boot, so the unit holding the executable entry point is the
    resident application and the rest are present at startup. The map's source
    identity is checked before using any addresses, including on targets
    without an SD boot patch. A multi-payload update requires its explicit
    device selector.
    """
    path = stock_facts.firmware_file(firmware, 'update-load-map.json')
    document = json.loads(path.read_text())
    if (document['format_version'] != 2 or document['firmware_id'] != firmware['id']
            or document['firmware_sha256'] != firmware['source']['sha256']):
        raise ValueError(f"{firmware['id']}: update load map identifies different firmware")
    facts = document['facts']
    mapping = facts['load_map']['value']
    if 'payloads' in mapping:
        if type(device_selector) is not int or device_selector <= 0:
            raise ValueError(f"{firmware['id']}: multi-payload update requires an explicit device selector")
        payloads = [row for row in mapping['payloads'] if row['device_selector'] == device_selector]
        if len(payloads) != 1:
            raise ValueError(f"{firmware['id']}: device selector {device_selector} has no unique load map")
        facts = payloads[0]['facts']
        mapping = facts['load_map']['value']
    elif device_selector is not None:
        raise ValueError(f"{firmware['id']}: device selector {device_selector} has no selected load map")
    units = mapping['units']
    arenas = [unit for unit in units if unit['role'] == 'overlay-arena']
    if len(arenas) > 1:
        raise ValueError(f"{firmware['id']}: update load map needs one overlay arena")
    if arenas:
        main_id = arenas[0]['id'] - 1
        if not any(unit['id'] == main_id and unit['role'] == 'resident' for unit in units):
            raise ValueError(f"{firmware['id']}: update load map lacks the main unit")
    else:
        if mapping.get('overlay_banks'):
            raise ValueError(f"{firmware['id']}: overlay banks need an overlay arena")
        main_id = _entry_unit_id(firmware, units)
    ranges = []
    for unit in units:
        if unit['role'] not in ('resident', 'resident-module', 'kernel', 'data'):
            continue
        source = unit['source']
        size = source.get('initialized_prefix', {}).get('size', source['decoded_size'])
        if size:
            phase = 'main' if unit['id'] == main_id else 'startup'
            ranges.append((unit['address'], size, phase))
            if unit.get('bss_size'):
                ranges.append((unit['bss'], unit['bss_size'], phase))
    if infer_kernel_bss:
        ranges.extend(_kernel_bss_ranges(firmware, units))
    ranges.extend((bank['address'], bank['size'], 'overlays') for bank in mapping['overlay_banks'])
    for region in facts['ram_plans']['value']['full'].get('regions', []):
        if region['name'] in ('loader+sync', 'reset stage', 'section table', 'cold section table'):
            ranges.append((region['address'], region['source']['decoded_size'], 'startup'))
    ranges.extend(_boot_setup_ranges(facts))
    from tools import firmware_registry
    ranges += [(start + alias, size, phase) for alias in firmware_registry.aliases(firmware) if alias
               for start, size, phase in ranges]
    return ranges


def _boot_setup_ranges(facts):
    """The checked XP5 boot setup copied to SRAM, which runs before the reset stage.

    The boot header's setup interval starts at the linked SRAM base and spans
    the header's low length field. Setup linked to run partly from flash keeps
    no single copied interval, so it gets no range here.
    """
    header = (facts.get('boot_header') or {}).get('value')
    if not header or header.get('architecture') != 'aarch64':
        return []
    link = header['continuation']['link']
    if link['space'] != 'copied-setup':
        return []
    return [(link['setup_base'], header['setup_length_field']['low_length'], 'startup')]


def _entry_unit_id(firmware, units):
    """The unit whose mapped extent holds the executable entry point, if any."""
    entry = firmware.get('unpack', {}).get('executable_mapping', {}).get('entry_point')
    if entry is None:
        return None
    address = int(entry, 0)
    for unit in units:
        if unit['role'] in ('data', 'payload-without-RAM-destination'):
            continue
        start = unit['address']
        source = unit['source']
        size = source.get('initialized_prefix', {}).get('size', source['decoded_size'])
        if start <= address < start + max(size, unit.get('declared_size', 0)):
            return unit['id']
    return None


def phase_at(ranges, address):
    matches = [phase for start, size, phase in ranges if start <= address < start + size]
    return max(matches, key=PHASES.index) if matches else None


def _branch_target(address, word):
    displacement = (word & 0xffffff) << 2
    if displacement & 0x2000000:
        displacement -= 0x4000000
    return (address + 8 + displacement) & 0xffffffff


class RelocationGraph:
    """Symbol-sized regions in the final ELF, including initialized data.

    Each edge records whether its relocation is a direct call or branch
    (the caller runs the target) or a reference (an address taken, stored or
    passed for a later call)."""
    # R_ARM_PC24, R_ARM_THM_CALL, R_ARM_CALL, R_ARM_JUMP24, R_ARM_THM_JUMP24, R_ARM_THM_JUMP19
    ARM_CALLS = (1, 10, 28, 29, 30, 51)
    # R_AARCH64_JUMP26, R_AARCH64_CALL26
    AARCH64_CALLS = (282, 283)
    def __init__(self, data):
        self.elf = mod_elf.load_elf(data)
        self.regions = {}
        self.starts = {}
        self.prefix_ends = {}
        self.edges = {}
        self.dispatched = set()
        for sym in self.elf.iter_symbols():
            index = sym['st_shndx']
            typ = sym['st_info']['type']
            if not isinstance(index, int) or typ not in ('STT_FUNC', 'STT_OBJECT'):
                continue
            if not sym.name or not sym['st_size']:
                continue
            start = sym['st_value'] & ~1 if typ == 'STT_FUNC' else sym['st_value']
            self.regions.setdefault(index, []).append((start, start + sym['st_size'], sym.name))
        for index, regions in self.regions.items():
            regions.sort()
            # Literal pools can follow a function's ELF size. Relocations in
            # that gap belong to the preceding function's section fragment.
            section_end = self.elf.get_section(index)['sh_addr'] + self.elf.get_section(index)['sh_size']
            for i, (start, end, name) in enumerate(regions):
                next_start = regions[i + 1][0] if i + 1 < len(regions) else section_end
                if self.elf.get_section(index)['sh_flags'] & 4:
                    regions[i] = (start, max(end, next_start), name)
            self.starts[index] = [item[0] for item in regions]
            maximum = 0
            ends = []
            for _, end, _ in regions:
                maximum = max(maximum, end)
                ends.append(maximum)
            self.prefix_ends[index] = ends
        boundaries = {symbol.name: symbol['st_value'] for symbol in self.elf.iter_symbols()
                      if symbol.name.startswith(('__start_', '__stop_'))}
        # Work records (FM_WORK_DEFINE) are roots at their own declared phase
        # (works()): scheduling work runs nothing, so a reference to a record
        # is not a path into its run.
        self.work = (boundaries.get('__start_fm_work', 0), boundaries.get('__stop_fm_work', 0))
        for section in self.elf.iter_sections():
            if not isinstance(section, RelocationSection):
                continue
            source_section = section['sh_info']
            if not self.elf.get_section(source_section)['sh_flags'] & 2:
                continue
            table = self.elf.get_section(section['sh_link'])
            for relocation in section.iter_relocations():
                address = relocation['r_offset']
                source = self._region(source_section, address)
                if source is None:
                    continue
                symbol = table.get_symbol(relocation['r_info_sym'])
                target_section = symbol['st_shndx']
                target_address = symbol['st_value']
                name = symbol.name
                if name.startswith('__stop_'):
                    continue
                if name.startswith('__start_') and '__stop_' + name[8:] in boundaries:
                    # The boot runner dispatches each range at its own phase;
                    # subscribers are separate phase-check roots. Treating all
                    # three ranges as immediate calls gives the runner the
                    # latest subscriber's phase instead of its actual phase.
                    if (source[3] in ('x70mod_init_thunk', 'x70mod_init_late_thunk', 'x70mod_run_inits')
                            and name.startswith('__start_fm_ev_FM_Boot')):
                        continue
                    end = boundaries['__stop_' + name[8:]]
                    for index, regions in self.regions.items():
                        for start, _, _ in regions:
                            if target_address <= start < end:
                                target = self._region(index, start)
                                if target:
                                    # The runner calls every entry it dispatches.
                                    self.dispatched.add(target)
                                    self.edges.setdefault(source, []).append(('ours', target, True))
                    continue
                if symbol['st_info']['type'] == 'STT_SECTION':
                    raw = self.elf.read(address, 4)
                    if raw is None:
                        continue
                    word = struct.unpack('<I', raw)[0]
                    # ARM branch relocations have their final displacement in
                    # the instruction; absolute data references hold an address.
                    if relocation['r_info_type'] in (1, 28, 29):
                        target_address = _branch_target(address, word)
                    elif relocation['r_info_type'] == 3:  # R_ARM_REL32
                        target_address = (address + word) & 0xffffffff
                    elif relocation['r_info_type'] == 42:  # R_ARM_PREL31
                        displacement = word & 0x7fffffff
                        if displacement & 0x40000000:
                            displacement -= 0x80000000
                        target_address = (address + displacement) & 0xffffffff
                    else:
                        # A linked Thumb code pointer holds its ARM entry.
                        target_address = mod_thumb.entry_target(self.elf.read, word) or word
                    region = self._region(target_section, target_address & ~1)
                    if region:
                        name = region[3]
                target = (self._region(target_section, target_address & ~1)
                          if isinstance(target_section, int) else
                          self.region_at(target_address) if target_section == 'SHN_ABS' else None)
                call = relocation['r_info_type'] in (
                    self.AARCH64_CALLS if self.elf.elfclass == 64 else self.ARM_CALLS)
                if target:
                    edge = ('ours', target, call)
                elif target_section == 'SHN_ABS' and name:
                    edge = ('stock', name, target_address, call)
                else:
                    continue
                self.edges.setdefault(source, []).append(edge)

    def _region(self, section, address):
        regions = self.regions.get(section, ())
        starts = self.starts.get(section, ())
        i = bisect_right(starts, address) - 1
        while i >= 0 and self.prefix_ends[section][i] > address:
            region = regions[i]
            if address < region[1]:
                return (section, *region)
            i -= 1
        return None

    def region_at(self, address):
        for index in self.regions:
            found = self._region(index, address & ~1)
            if found:
                return found
        return None

    def violations(self, handler, address, phase, units, *, boot=False):
        """Paths from a handler to stock code loaded after its phase.

        Overlays are demand-loaded: stock's abort handler blocks an access to
        an overlay that has not loaded until the flashloader publishes it. A
        main-phase hook or callback may therefore reach overlay code; it waits
        on its own task exactly as stock's overlay callers do. A boot event
        subscriber runs on the loader's own task, so only the code it calls
        directly must not reach an overlay; a callback it stores runs later,
        on the task that calls it."""
        root = self.region_at(address)
        if root is None:
            raise ValueError(f'{handler}: no linked handler at 0x{address:x}')
        queue = deque([(root, [handler], True)])
        seen = {(root, True)}
        reported = set()
        while queue:
            node, path, direct = queue.popleft()
            for edge in self.edges.get(node, ()):
                reached = direct and (edge[-1] or node in self.dispatched)
                if edge[0] == 'stock':
                    _, name, target, _ = edge
                    needed = phase_at(units, target)
                    if needed is None or PHASES.index(needed) <= PHASES.index(phase):
                        continue
                    if needed == 'overlays' and phase == 'main' and not (boot and reached):
                        continue
                    message = f'{handler} ({phase}): ' + ' -> '.join([*path, name]) + f' ({needed})'
                    if message not in reported:
                        reported.add(message)
                        yield message
                else:
                    target = edge[1]
                    if self.work[0] <= target[1] < self.work[1] or target[3] in SCHEDULING:
                        continue
                    if (target, reached) not in seen:
                        seen.add((target, reached))
                        queue.append((target, [*path, target[3]], reached))


def check(graph, handlers, ranges, *, strict=False):
    """Collect violations of (name, address, phase, boot) handlers, where boot
    marks a boot event subscriber; optionally reject a build for strict checks."""
    errors = [error for name, address, phase, boot in handlers
              for error in graph.violations(name, address, phase, ranges, boot=boot)]
    if errors and strict:
        raise ValueError('load phase violations:\n' + '\n'.join(errors))
    return errors


def hook_phases(data, records, ranges, *, allow_unknown=False):
    """Attach each hook's declared or stock-site phase to the hook record."""
    image = mod_elf.load_elf(data)
    hooks = image.get_section_by_name('.x70mod.hooks')
    metadata = image.get_section_by_name('.x70mod.hook_phases')
    declared = {}
    if metadata is not None:
        raw = metadata.data()
        pointer_size = image.elfclass // 8
        if pointer_size not in (4, 8):
            raise ValueError('unsupported hook pointer size')
        width = 2 * pointer_size
        fmt = '<II' if pointer_size == 4 else '<QI4x'
        if len(raw) % width:
            raise ValueError('invalid hook phase metadata size')
        for offset in range(0, len(raw), width):
            pointer, encoded = struct.unpack_from(fmt, raw, offset)
            index, remainder = divmod(pointer - hooks['sh_addr'], 5 * pointer_size)
            phase = encoded & ~CODE_SITE
            if remainder or not 0 <= index < len(records) or index in declared or not 1 <= phase <= 3:
                raise ValueError('invalid hook phase metadata')
            declared[index] = (PHASES[phase - 1], bool(encoded & CODE_SITE))
    for index, record in enumerate(records):
        if record['kind'] == 10:
            if index in declared:
                raise ValueError(f"{record['name']}: phase declared on teardown")
            continue
        entry = declared.get(index)
        if entry is not None and not entry[1]:
            if record['kind'] not in (3, 9):
                raise ValueError(f"{record['name']}: data phase declared on non-data hook")
            record['site_kind'] = 'data-word'
            record['phase'] = entry[0]
            continue
        if entry is not None and record['kind'] not in (1, 2, 3, 4, 5, 8, mod_entry.ENTRY_KIND):
            raise ValueError(f"{record['name']}: code phase declared on non-code hook")
        record['site_kind'] = 'code'
        address = record['stock_address'] if record['kind'] == 4 else record['address']
        site_phase = phase_at(ranges, address)
        if site_phase is None and not allow_unknown:
            raise ValueError(f"{record['name']}: no load phase for stock site 0x{address:x}")
        if entry is not None:
            phase = entry[0]
            if site_phase is not None and PHASES.index(phase) < PHASES.index(site_phase):
                raise ValueError(f"{record['name']}: declared {phase} phase precedes stock site {site_phase}")
            record['phase'] = phase
        elif site_phase is not None:
            record['phase'] = site_phase


def assign_subscriber_owners(items, summaries, pointer_size):
    """Attribute retained subscriber records to inputs in linker order."""
    width = 4 * pointer_size
    by_event = {}
    for item in items:
        by_event.setdefault(item['event'], []).append(item)
    for event, subscribers in by_event.items():
        owners = []
        for owner, _, summary in summaries:
            size = summary['sizes'].get('fm_ev_' + event, 0)
            if size % width:
                raise ValueError(f'{owner}: invalid {event} subscriber section')
            owners.extend([owner] * (size // width))
        if len(owners) != len(subscribers):
            raise ValueError(f'{event}: subscriber ownership does not match linked range')
        for subscriber, owner in zip(subscribers, owners):
            subscriber['mod'] = owner


def subscribers(data, events, pointer_size):
    """Read subscriber handlers and private startup slots from retained ranges."""
    image = mod_elf.load_elf(data)
    bounds = {s.name: s['st_value'] for s in image.iter_symbols()
              if s.name.startswith(('__start_fm_ev_', '__stop_fm_ev_'))}
    width = 4 * pointer_size
    fmt = '<4I' if pointer_size == 4 else '<3QI4x'
    for event in events:
        start = bounds['__start_fm_ev_' + event]
        stop = bounds['__stop_fm_ev_' + event]
        if (stop - start) % width:
            raise ValueError(f'{event}: invalid subscriber range')
        for address in range(start, stop, width):
            raw = image.read(address, width)
            if raw is None:
                raise ValueError(f'{event}: subscriber outside linked image')
            handler, _, label, startup = struct.unpack(fmt, raw)
            boot_slots = ('FM_BootSettings', 'FM_BootScreenOn', 'FM_BootBackground')
            expected = boot_slots.index(event) + 1 if event in boot_slots else 0
            if startup != expected:
                raise ValueError(f'{event}: invalid subscriber startup slot {startup}')
            name = mod_elf.read_subscriber_label(image, label, event)
            handler = mod_thumb.entry_target(image.read, handler) or handler
            yield dict(event=event, name=name, address=handler, phase=PHASES[startup - 1] if startup else None,
                       subscriber=address)


def works(data, pointer_size):
    """Read work records (FM_WORK_DEFINE): each run and its declared phase."""
    image = mod_elf.load_elf(data)
    bounds = {s.name: s['st_value'] for s in image.iter_symbols() if s.name in ('__start_fm_work', '__stop_fm_work')}
    if not bounds:
        return
    width = 4 * pointer_size if pointer_size == 4 else 32
    fmt = '<4I' if pointer_size == 4 else '<3QI4x'
    start, stop = bounds['__start_fm_work'], bounds['__stop_fm_work']
    if (stop - start) % width:
        raise ValueError('invalid work range')
    for address in range(start, stop, width):
        raw = image.read(address, width)
        if raw is None:
            raise ValueError('work record outside linked image')
        run, _, label, phase = struct.unpack(fmt, raw)
        if not 1 <= phase <= len(PHASES):
            raise ValueError(f'work at 0x{address:x}: invalid phase {phase}')
        text = bytearray()
        for offset in range(512):
            byte = image.read(label + offset, 1)
            if byte is None:
                raise ValueError(f'work at 0x{address:x}: invalid name')
            if byte == b'\0':
                break
            text.extend(byte)
        else:
            raise ValueError(f'work at 0x{address:x}: name too long')
        run = mod_thumb.entry_target(image.read, run) or run
        yield dict(name=text.decode('ascii'), address=run, phase=PHASES[phase - 1], record=address)


def long_computation_symbols(libraries, summaries):
    """Functions the linked libraries declare in lib.json's "long_computations".

    Each name must be a global function of that library, so a renamed function
    cannot drop out of the check."""
    defined = {}
    for owner, _, summary in summaries:
        defined.setdefault(owner, set()).update(summary['defined'])
    names = set()
    for library in libraries:
        declared = library['meta'].get('long_computations', ())
        missing = sorted(set(declared) - defined.get(library['name'], set()))
        if missing:
            raise ValueError(f"{library['name']}: long_computations names no global function: {', '.join(missing)}")
        names.update(declared)
    return names


def long_work(graph, items, names):
    """Work that runs a declared long computation, one path for each.

    EXR II work runs on the stock timer task, above the UI task. While it
    computes, a stock interrupt posts to the UI task's 48-message queue twice a
    millisecond, and stock drops what no longer fits: an X-E2S lost the beep's
    completion that way and never came back to shooting. Calls through a
    pointer are not visible here, so a function that computes through one is
    declared itself (lib/film-tables' resident_work)."""
    addresses = {symbol['st_value'] & ~1 for symbol in graph.elf.iter_symbols()
                 if symbol.name in names and symbol['st_info']['type'] == 'STT_FUNC'
                 and symbol['st_shndx'] != 'SHN_UNDEF'}
    for item in items:
        root = graph.region_at(item['address'])
        if root is None:
            raise ValueError(f"work {item['name']}: no linked function at 0x{item['address']:x}")
        queue, seen = deque([(root, [root[3]])]), {root}
        while queue:
            node, path = queue.popleft()
            if node[1] in addresses:
                yield f"work {item['name']}: " + ' -> '.join(path)
                break
            for edge in graph.edges.get(node, ()):
                if edge[0] != 'ours' or not (edge[-1] or node in graph.dispatched):
                    continue
                target = edge[1]
                if graph.work[0] <= target[1] < graph.work[1] or target[3] in SCHEDULING or target in seen:
                    continue
                seen.add(target)
                queue.append((target, [*path, target[3]]))


def refuse_long_work(graph, items, names):
    found = list(long_work(graph, items, names))
    if found:
        raise ValueError('long computation on the timer task, which holds up the UI task '
                         '(run it on a task below the UI task, decomp/mods/lib/work/README.md):\n' + '\n'.join(found))


def _streamed_allowances(firmware):
    """The accepted diagnostics are scoped to one exact stock image."""
    from pathlib import Path

    path = Path(__file__).parents[1] / 'mods/ratchets/streamed-residency.json'
    document = json.loads(path.read_text())
    if document.get('format_version') != 1:
        raise ValueError('unsupported streamed residency baseline')
    entry = document.get('firmwares', {}).get(firmware['id'])
    if entry is None:
        return set(), set()
    if entry.get('firmware_sha256') != firmware['source']['sha256']:
        raise ValueError('streamed residency baseline identifies different firmware')
    violations = entry.get('phase_violations')
    unphased = entry.get('unphased_data')
    if (not isinstance(violations, list) or
            any(not isinstance(value, str) for value in violations) or
            not isinstance(unphased, list)):
        raise ValueError('invalid streamed residency baseline')
    return set(violations), {(row['name'], int(row['address'], 0)) for row in unphased}


def _streamed_handlers(data, manifest, graph, ranges):
    """Recover every installed hook, startup delivery and work execution root."""
    from decomp.tools import mod

    image = graph.elf
    if image.elfclass != 32:
        raise ValueError('streamed EXR II image needs an ARM32 ELF')
    hooks = image.get_section_by_name('.x70mod.hooks')
    strings = image.get_section_by_name('.x70mod.strings')
    records = []
    if hooks is not None:
        if strings is None:
            raise ValueError('streamed image has hooks without their names')
        records = mod.parse_records((hooks['sh_addr'], hooks.data()),
                                    (strings['sh_addr'], strings.data()))
    overrides = {row['name']: row for row in manifest.get('overrides', [])}
    for record in records:
        if record['kind'] == 4:
            record['stock_address'] = int(overrides[record['name']]['stock'], 0)
    hook_phases(data, records, ranges)
    owners = {row['name']: row['mod'] for row in manifest.get('symbols', [])}
    word_owners = {row['name']: row['mod'] for row in manifest.get('words', [])
                   if 'name' in row and 'mod' in row}
    handlers = []
    for record in records:
        if not record.get('phase'):
            continue
        owner = word_owners.get(record['name']) or owners.get(record['name'])
        if record['kind'] in (1, 2, 4, 5, 8, 11, 12, mod_entry.ENTRY_KIND):
            if owner is None:
                raise ValueError(f"{record['name']}: unresolved streamed hook owner")
            handlers.append((f"{owner} {record['name']}", record['value'],
                             record['phase'], False))
        elif record.get('site_kind') == 'data-word':
            target = graph.region_at(record['value'])
            if target is not None:
                if owner is None:
                    raise ValueError(f"{record['name']}: unresolved streamed data owner")
                handlers.append((f"{owner} {target[3]}", record['value'],
                                 record['phase'], False))

    # The ELF ranges determine coverage. A truncated manifest cannot hide a
    # subscriber from the execution-root check.
    events = sorted(symbol.name.removeprefix('__start_fm_ev_')
                    for symbol in image.iter_symbols()
                    if symbol.name.startswith('__start_fm_ev_'))
    recorded = {int(row['subscriber'], 0): row
                for row in manifest.get('subscribers', [])}
    decoded = list(subscribers(data, events, 4))
    if len(recorded) != len(decoded):
        raise ValueError('streamed subscriber metadata differs from linked ranges')
    for row in decoded:
        metadata = recorded.get(row['subscriber'])
        if (metadata is None or any(row[key] != metadata[key]
                                   for key in ('event', 'name', 'phase')) or
                row['address'] != int(metadata['address'], 0)):
            raise ValueError('streamed subscriber metadata differs from linked records')
        if row['phase']:
            handlers.append((f"{metadata['mod']} {row['event']} {row['name']}",
                             row['address'], row['phase'], True))
    handlers.extend((f"work {row['name']}", row['address'], row['phase'], True)
                    for row in works(data, 4))
    return handlers


def _streamed_unresolved(graph, handlers, ranges, manifest, unphased):
    """Refuse an external dependency whose loadability has no checked fact."""
    end_symbols = {
        '__x70mod_region_end': {
            int(row['address'], 0) + row['size'] for row in manifest.get('regions', [])
        },
        '__x70mod_spill_end': {
            int(row['address'], 0) + row['size'] for row in manifest.get('regions', [])[1:]
        },
        # Where the mods' own spill storage begins; zero storage has no linked bytes.
        '__x70mod_spill_start': {
            int(row['address'], 0) for row in manifest.get('regions', [])[1:]
        },
        # The declared region's end, which mod.linker_script defines in image links.
        '__x70mod_region_limit': {
            int(region['address'], 0) + int(region['size'], 0)
            for region in [manifest.get('region')] if region
        },
    }
    undefined = {symbol.name for symbol in graph.elf.iter_symbols()
                 if symbol.name and symbol['st_shndx'] == 'SHN_UNDEF'
                 and symbol['st_info']['bind'] == 'STB_GLOBAL'}
    if undefined:
        raise ValueError('unresolved streamed symbols: ' + ', '.join(sorted(undefined)))
    pending = []
    for name, address, _, _ in handlers:
        root = graph.region_at(address)
        if root is None:
            raise ValueError(f'{name}: no linked streamed execution root')
        pending.append(root)
    seen, errors = set(), set()
    while pending:
        node = pending.pop()
        if node in seen:
            continue
        seen.add(node)
        for edge in graph.edges.get(node, ()):
            if edge[0] == 'ours':
                pending.append(edge[1])
                continue
            _, name, address, call = edge
            if phase_at(ranges, address) is not None:
                continue
            if not call and (name, address) in unphased:
                continue
            if not call and address in end_symbols.get(name, ()):
                continue
            errors.add(f'{node[3]} -> {name} at 0x{address:x}')
    return sorted(errors)


def _streamed_image_matches(directory, manifest, image, firmware):
    """Bind residency analysis to the executable bytes the installer will load."""
    from pathlib import Path
    from tools import firmware_registry

    directory = Path(directory).resolve()
    rows = [*manifest.get('regions', []), *manifest.get('sections', {}).values()]
    payloads = []
    for row in rows:
        if row.get('file'):
            address = row['address']
            base = int(address, 0) if isinstance(address, str) else address
            payloads.append((base, base + row['size'], row['file']))
    aliases = firmware_registry.aliases(firmware)
    loaded = {}
    for section in image.iter_sections():
        if not section['sh_flags'] & 2 or not section['sh_size']:
            continue
        if section.name in ('.x70mod.hooks', '.x70mod.strings'):
            continue
        location = None
        for base, end, filename in payloads:
            for alias in aliases:
                address = section['sh_addr'] - alias
                if base <= address and address + section['sh_size'] <= end:
                    location = filename, address - base
                    break
            if location is not None:
                break
        if location is None:
            raise ValueError(f'{section.name}: linked section has no streamed payload')
        filename, offset = location
        if filename not in loaded:
            path = (directory / filename).resolve()
            if not path.is_relative_to(directory):
                raise ValueError('streamed payload file escapes its image directory')
            loaded[filename] = path.read_bytes()
        payload = loaded[filename][offset:offset + section['sh_size']]
        expected = bytes(section['sh_size']) if section['sh_type'] == 'SHT_NOBITS' else section.data()
        if payload != expected:
            raise ValueError(f'{section.name}: linked ELF differs from streamed payload')


def enforce_streamed(directory, manifest, firmware):
    """Check the linked execution roots before constructing a streamed patch.

    Full preloaded images and runtime leases retain their existing diagnostic
    policy. This entry point belongs to the streamed installer.
    """
    from pathlib import Path

    if (manifest.get('mode') != 'image' or manifest.get('target') != firmware['id'] or
            manifest.get('firmware_sha256') != firmware['source']['sha256']):
        raise ValueError('streamed residency input identifies different firmware or mode')
    data = (Path(directory) / 'mods.elf').read_bytes()
    graph = RelocationGraph(data)
    _streamed_image_matches(directory, manifest, graph.elf, firmware)
    ranges = phase_ranges(firmware)
    hook_ranges = phase_ranges(firmware, infer_kernel_bss=False)
    handlers = _streamed_handlers(data, manifest, graph, hook_ranges)
    allowed, unphased = _streamed_allowances(firmware)
    unresolved = _streamed_unresolved(graph, handlers, ranges, manifest, unphased)
    diagnostics = check(graph, handlers, ranges)
    unexpected = sorted(set(diagnostics) - allowed)
    if unresolved or unexpected:
        parts = []
        if unresolved:
            parts.append('unresolved streamed dependencies:\n' + '\n'.join(unresolved))
        if unexpected:
            parts.append('streamed load phase violations:\n' + '\n'.join(unexpected))
        raise ValueError('\n'.join(parts))
    return diagnostics
