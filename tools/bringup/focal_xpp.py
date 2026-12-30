"""Inspect stock graphics exports before qualifying the XPP FocalUI backend.

    python -m tools.bringup.focal_xpp xt20-211 --out REPORT.json

This gate establishes checked dispatch tables, not working contexts, rendering,
cache coherence or display ownership. It never discovers or controls a camera.
"""
from __future__ import annotations

import argparse
from dataclasses import dataclass
import hashlib
import json
from pathlib import Path
import re
import runpy
import struct
import subprocess
import sys

import numpy as np

from tools import firmware_registry as registry


class GraphicsContractError(ValueError):
    """An export table is absent, ambiguous or malformed."""


@dataclass(frozen=True)
class Image:
    name: str
    address: int
    data: bytes
    executable: bool


def read(images, address, size):
    matches = [image for image in images
               if image.address <= address and address + size <= image.address + len(image.data)]
    if len(matches) != 1:
        raise GraphicsContractError(f'No unique mapped range at {address:#x} + {size:#x}')
    image, = matches
    return image.data[address - image.address:address - image.address + size]


def words(image):
    """An image's whole little-endian words, read in place.

    A tuple from `struct.unpack` holds one Python int per word: about 430 MB
    for a 50 MB firmware image, which every test worker keeps as its peak.
    """
    if sys.byteorder != 'little':
        raise GraphicsContractError('word views need a little-endian host')
    return memoryview(image.data)[:len(image.data) // 4 * 4].cast('I')


def _word_array(image):
    return np.frombuffer(image.data, dtype='<u4', count=len(image.data) // 4)


def movw_movt_sites(images, value):
    """(site, register) of each unconditional A32 movw/movt pair that loads `value` into one register."""
    sites = []
    for image in images:
        if not image.executable:
            continue
        found = _word_array(image)
        low, high = found[:-1], found[1:]
        hits = np.flatnonzero(
            ((low & 0xfff00000) == 0xe3000000) & ((high & 0xfff00000) == 0xe3400000)
            & ((low >> 12 & 0xf) == (high >> 12 & 0xf))
            & (((low >> 4 & 0xf000) | (low & 0xfff)) == (value & 0xffff))
            & (((high >> 4 & 0xf000) | (high & 0xfff)) == value >> 16))
        sites.extend((image.address + 4 * index, register)
                     for index, register in zip(hits.tolist(), (low[hits] >> 12 & 0xf).tolist()))
    return sites


def bl_index(images):
    """{target: [site, ...]} of every unconditional A32 BL, sites in image and address order."""
    index = {}
    for image in images:
        if not image.executable:
            continue
        found = _word_array(image)
        hits = np.flatnonzero(found >> 24 == 0xeb)
        displacement = ((found[hits] & 0xffffff).astype(np.int64) ^ 0x800000) - 0x800000
        sites = image.address + 4 * hits.astype(np.int64)
        for target, site in zip((sites + 8 + 4 * displacement).tolist(), sites.tolist()):
            index.setdefault(target, []).append(site)
    return index


def export_name(images, address):
    """Read one terminated ASCII identifier, never beyond its mapped image."""
    matches = [image for image in images
               if image.address <= address < image.address + len(image.data)]
    if len(matches) != 1:
        return None
    image, = matches
    offset = address - image.address
    raw = image.data[offset:offset + 128]
    end = raw.find(b'\0')
    if end < 0 or not re.fullmatch(rb'[A-Za-z][A-Za-z0-9_]{2,126}', raw[:end]):
        return None
    return raw[:end].decode('ascii')


def record(images, address, prefix):
    try:
        string, entry = struct.unpack('<II', read(images, address, 8))
    except GraphicsContractError:
        return None
    name = export_name(images, string)
    if name is None or not name.startswith(prefix):
        return None
    # The XPP backend executes A32. Thumb functions require a distinct contract.
    if entry & 3 or not any(image.executable and image.address <= entry
                           and entry + 4 <= image.address + len(image.data) for image in images):
        raise GraphicsContractError(f'{name}: entry {entry:#x} is not mapped A32 code')
    return dict(name=name, address=entry, string_address=string)


def locate_table(images, *, anchor, prefix, minimum=2):
    """Find the unique contiguous name/function table containing an anchor.

    Only mapped bytes and executable extents participate. No fixed firmware
    addresses, locator guesses, corpus names or previous reports are admitted.
    """
    candidates = {}
    references = set()
    for strings in images:
        offset = strings.data.find(anchor.encode() + b'\0')
        while offset >= 0:
            pointer = struct.pack('<I', strings.address + offset)
            for image in images:
                at = image.data.find(pointer)
                while at >= 0:
                    if (image.address + at) % 4 == 0 and at + 8 <= len(image.data):
                        references.add(image.address + at)
                    at = image.data.find(pointer, at + 1)
            offset = strings.data.find(anchor.encode() + b'\0', offset + 1)
    for reference in sorted(references):
        name_address, = struct.unpack('<I', read(images, reference, 4))
        if export_name(images, name_address) != anchor:
            continue
        start = reference
        if record(images, start, prefix) is None:
            continue
        for _ in range(512):
            if record(images, start - 8, prefix) is None:
                break
            start -= 8
        else:
            raise GraphicsContractError(f'{anchor}: table exceeds the 512-entry bound')
        rows = []
        for index in range(512):
            row = record(images, start + index * 8, prefix)
            if row is None:
                break
            rows.append(row)
        else:
            raise GraphicsContractError(f'{anchor}: table exceeds the 512-entry bound')
        if len(rows) < minimum:
            raise GraphicsContractError(f'{anchor}: table has fewer than {minimum} entries')
        names = [row['name'] for row in rows]
        if len(set(names)) != len(names):
            raise GraphicsContractError(f'{anchor}: duplicate exported name')
        candidates[start] = dict(address=start, entries=rows,
            sha256=hashlib.sha256(read(images, start, len(rows) * 8)).hexdigest())
    if len(candidates) != 1:
        raise GraphicsContractError(f'{anchor}: expected one table, found {len(candidates)}')
    return next(iter(candidates.values()))


def inspect(images):
    tables = {api: locate_table(images, anchor=anchor, prefix=prefix)
              for api, anchor, prefix in (
                  ('egl', 'eglGetError', 'egl'),
                  ('gles', 'glGetError', 'gl'),
                  ('openvg', 'vgGetError', 'vg'))}
    return dict(schema=1, evidence='static export tables only', tables=tables,
                backend_status='UNCHECKED',
                pending=['context and surface lifecycle', 'rendered pixels',
                         'CPU/GPU cache ownership', 'display acquisition and restoration',
                         'input and LCD/EVF switching', 'shared menu demo'])


def registered_images(firmware_id, *, device_selector=None):
    entry = registry.load(firmware_id)
    if entry['generation']['processor'] != 'X-Processor Pro':
        raise GraphicsContractError(f'{firmware_id}: requires an X-Processor Pro target')
    if device_selector is None and entry['unpack'].get('independent_streams'):
        raise GraphicsContractError(f'{firmware_id}: supply an explicit device selector')
    if device_selector is not None:
        return entry, selected_images(entry, device_selector)
    if registry.file_sha256(registry.source_path(entry)) != entry['source']['sha256']:
        raise GraphicsContractError(f'{firmware_id}: DAT identity differs')
    images = []
    for unit in registry.unit_names(entry):
        manifest = registry.mapped_manifest(entry, unit=unit)
        for row in manifest['sections']:
            body = (registry.ROOT / row['file']).read_bytes()
            if (len(body) != row['size'] or hashlib.sha256(body).hexdigest() != row['sha256']):
                raise GraphicsContractError(f'{row["name"]}: mapped image identity differs')
            images.append(Image(row['name'], row['address'], body, row.get('executable', True)))
    return entry, images


def selected_images(entry, selector):
    from emulator.viewer.xe3_132.startup import FIRMWARE, read_payload
    from tools.firmware_bytes import read_inverted
    from tools.sd_boot.xpp_mods import load_target

    if entry['id'] != FIRMWARE:
        raise GraphicsContractError(f"{entry['id']}: device selection is unavailable")
    layout = runpy.run_path(str(registry.ROOT / 'decomp/mods/lib/menu/xpp-layout/generate.py'))
    try:
        target = load_target(FIRMWARE, device_selector=selector)
        selected = layout['SelectedMenuInputs'](entry, target)
        payload = read_payload(entry, selector)
        units = payload['facts']['load_map']['value']['units']
        kernels = [unit for unit in units if unit['role'] == 'kernel']
        if len(kernels) != 1:
            raise GraphicsContractError(f'{FIRMWARE}: selector {selector} needs one stock kernel')
        kernel, = kernels
        source = kernel['source']
        if source['compression'] != 'raw' or source['size'] != source['decoded_size']:
            raise GraphicsContractError(f'{FIRMWARE}: unsupported stock kernel encoding')
        dat = entry['source']
        code = read_inverted(registry.source_path(entry), sha256=dat['sha256'], size=dat['size'],
                             offset=source['dat_offset'], length=source['size'])
        if hashlib.sha256(code).hexdigest() != source['sha256']:
            raise GraphicsContractError(f'{FIRMWARE}: selected kernel identity differs')
    except ValueError as error:
        raise GraphicsContractError(str(error)) from error
    return [Image('kernel', kernel['address'], code, True),
            *(Image(f'resident-{base:08x}', base, data, True) for base, data in selected.spans)]


def isolated_resolver(images, names, *, initialize=False):
    """Execute the unmodified stock lookup on a declared A7 routine board.

    RAM is synthetic zeroed caller storage, not a booted EGL environment.
    No callee substitutions or device effects are supplied. A missing global
    prerequisite is a recorded failure; it is never repaired by this probe.
    """
    from fujimod.emulator.board import make_board
    from fujimod.emulator.definition import Definition
    from fujimod.emulator.driver_harness import DriverHarness
    from fujimod.emulator.harness_inputs import CallerLayout, CodeImage, HarnessInputs
    from fujimod.emulator.harness_memory import MemoryLayout
    from fujimod.emulator.routine_board import RoutineBoard
    from tools.emulator.prepare.provenance import provenance
    from tools.workspace.checkout_setup import EXTENSION_SOURCE, native_input_fingerprint

    commit = subprocess.check_output(
        ['git', '-C', str(registry.ROOT / 'fujimod'), 'rev-parse', 'HEAD'], text=True).strip()
    stamp = registry.ROOT / EXTENSION_SOURCE
    recorded = stamp.read_text().strip() if stamp.is_file() else None
    if recorded is not None and recorded != native_input_fingerprint(registry.ROOT):
        raise GraphicsContractError('Native extension source differs from the checked-out build inputs')
    native = provenance()
    native.update(sha256=native['extension_sha256'], recorded_source=recorded, fujimod_commit=commit)

    exports = {row['name']: row['address'] for table in inspect(images)['tables'].values()
               for row in table['entries']}
    size = 64 * 1024 * 1024
    scratch, stack = size - 2 * 1024 * 1024, size - 1024 * 1024
    if any(image.address < 0x2000 or image.address + len(image.data) > scratch for image in images):
        raise GraphicsContractError('Stock images overlap the isolated caller reservations')
    execution = dict(processors=[dict(model='cortex-a7', released=True, mprofile=None, rprofile=None,
        registers=[['Pstate', 0xd3], ['Sp', stack]])], ram=[dict(base=0, size=size)],
        mappings=[dict(core=0, address=0, physical=0, size=size, permissions=7)],
        dma_mappings=[dict(address=0, physical=0, size=size, permissions=3)],
        peripherals=[], decoders=[], instructions_per_tick=[1, 1])
    devices = dict(kind='xpp', cpus=[dict(mpidr=0x80000000, configuration_base=0xffff0000,
        cycles_per_tick=64)], gic=dict(distributor=0xffff1000, cpu_interface=0xffff2000,
        lines=256), nodes=[])
    board = make_board(Definition(execution, devices, ()), {})
    try:
        caller = RoutineBoard(board, cpu_identity=(None,), device_graph={},
                              input_manifest={'scene': {}, 'assets': {}})
        inputs = HarnessInputs(board=caller, memory=MemoryLayout((0, size), (), ()),
            images=tuple(CodeImage(image.name, image.address, image.data) for image in images),
            reserved_images=(), caller=CallerLayout(0x1000, stack, (scratch, stack - 0x10000)),
            symbols=None, observed_memory=((0, size),))
        harness = DriverHarness(inputs, ram_fixture=(), fetch_guard=True)
        results = []
        for name in names:
            encoded = name.encode('ascii') + b'\0'
            address = harness.alloc(len(encoded))
            harness.write(address, encoded)
            result = harness.call(exports['eglGetProcAddress'], (address,), max_instructions=100000,
                record_stores=True,
                allowed_code=[(image.address, image.address + len(image.data))
                              for image in images if image.executable])
            results.append(dict(name=name, expected=exports.get(name, 0), result=result))
            if not result['returned'] or result['failure'] or result['return_value'] != exports.get(name, 0):
                break
        passed = len(results) == len(names) and all(row['result']['returned']
            and not row['result']['failure'] and row['result']['return_value'] == row['expected']
            for row in results)
        report = dict(scope='isolated uninitialized EGL resolver only', status='PASS' if passed else 'FAIL',
                      execution=execution, devices=devices, native=native, results=results)
        if initialize and passed:
            report['context_rehearsal'] = rehearse_context(harness, images, exports)
        return report
    finally:
        board.close()


def rehearse_context(harness, images, exports):
    """Attempt real EGL setup; retain the first failing stage without stubs."""
    report = dict(status='FAIL', results=[])

    def call(name, args):
        result = harness.call(exports[name], args, max_instructions=100000, record_stores=True,
            allowed_code=[(image.address, image.address + len(image.data))
                          for image in images if image.executable])
        report['results'].append(dict(name=name, args=args, result=result))
        return result['return_value'] if result['returned'] and not result['failure'] else None

    display = call('eglGetDisplay', (0,))
    if not display:
        return report
    versions = harness.alloc(8)
    if call('eglInitialize', (display, versions, versions + 4)) != 1:
        return report
    report['version'] = struct.unpack('<II', harness.read(versions, 8))
    if call('eglBindAPI', (0x30a0,)) != 1:  # EGL_OPENGL_ES_API
        return report
    # FocalUI requests 8-bit RGB, no alpha/depth/stencil, and ES1 pixmaps.
    # Include pbuffer support for the isolated surface rehearsal.
    attributes = (0x3033, 3, 0x3040, 1, 0x3024, 8, 0x3023, 8,
                  0x3022, 8, 0x3021, 0, 0x3025, 0, 0x3026, 0, 0x3038)
    attributes_address = harness.alloc(4 * len(attributes))
    harness.write(attributes_address, struct.pack('<' + 'I' * len(attributes), *attributes))
    output = harness.alloc(8)
    if call('eglChooseConfig', (display, attributes_address, output, 1, output + 4)) != 1:
        return report
    configuration, count = struct.unpack('<II', harness.read(output, 8))
    report.update(configuration=configuration, matching_configurations=count)
    if not configuration or not count:
        return report
    context_attributes = harness.alloc(12)
    harness.write(context_attributes, struct.pack('<III', 0x3098, 1, 0x3038))
    context = call('eglCreateContext', (display, configuration, 0, context_attributes))
    if not context:
        return report
    report['context'] = context
    report['status'] = 'PASS'
    return report


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('firmware')
    parser.add_argument('--device-selector', type=int,
                        help='select one payload of a multi-payload stock update')
    parser.add_argument('--out', required=True, type=Path)
    parser.add_argument('--native-resolver', action='store_true',
                        help='also execute stock lookup with explicit zeroed caller state')
    parser.add_argument('--native-context', action='store_true',
                        help='also attempt context creation on the isolated board')
    args = parser.parse_args(argv)
    entry, images = registered_images(args.firmware, device_selector=args.device_selector)
    report = inspect(images)
    if args.native_resolver or args.native_context:
        names = [row['name'] for table in report['tables'].values() for row in table['entries']]
        names += ['FocalMissingFunction', 'eglFocalMissing', 'glFocalMissing', 'vgFocalMissing']
        report['native_resolver'] = isolated_resolver(images, names, initialize=args.native_context)
    report.update(firmware_id=entry['id'], firmware_sha256=entry['source']['sha256'],
                  probe_sha256=registry.file_sha256(Path(__file__)),
                  images=[dict(name=image.name, address=image.address, size=len(image.data),
                               sha256=hashlib.sha256(image.data).hexdigest()) for image in images])
    if args.device_selector is not None:
        report['device_selector'] = args.device_selector
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(dict(report=str(args.out), backend_status=report['backend_status'],
                         exports={api: len(table['entries']) for api, table in report['tables'].items()})))
    native = report.get('native_resolver')
    return int(native is not None and (native['status'] != 'PASS'
               or args.native_context and native['context_rehearsal']['status'] != 'PASS'))


if __name__ == '__main__':
    raise SystemExit(main())
