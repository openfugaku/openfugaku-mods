"""Native Ninja builds for freestanding offline and stock-routine diagnostics.

The graph checks the selected compiler and original firmware before compiling,
links with the diagnostic's exact GNU ld options, verifies the ELF and every
pinned edit, and publishes immutable artifacts. No step talks to a camera.
"""
from __future__ import annotations

from dataclasses import asdict, dataclass
import hashlib
import io
import json
import os
from pathlib import Path
import shlex
import shutil
import tempfile
import subprocess
import sys
import zipfile

from elftools.elf.elffile import ELFFile

from decomp.tools import build_cpu, build_toolchain, mod, mod_ninja_replay, mod_recovery_diagnostic, mod_xp4
from decomp.tools.mod_ninja_compile import ObjectEdge, register_object
from decomp.tools.mod_pinned_firmware import pinned_firmware
from decomp.tools.mod_ninja_link import LinkEdge, register_link, write_link_symbols
from decomp.tools.ninja_artifacts import read_result, publish_generation
from decomp.tools.ninja_graph import Graph, NinjaWorkspace, PYTHON, rooted_value, write_if_changed
from tools import firmware_registry as registry
from tools.ctest.ninja import HostTool, register_tool

TOOLS = Path(__file__).resolve().parent


@dataclass(frozen=True)
class Request:
    specs: tuple[str, ...]
    target: str
    mode: str = 'diagnostic'
    toolchain_bin: str | None = None


def _read(path):
    return rooted_value(json.loads(Path(path).read_text()))


def _write(path, value):
    write_if_changed(path, json.dumps(value, sort_keys=True, indent=2) + '\n')


def _digest(data):
    return hashlib.sha256(data).hexdigest()


def _selection(request):
    if request.mode not in ('diagnostic', 'recovery-diagnostic'):
        raise ValueError('Expected a diagnostic build mode')
    firmware = registry.load(request.target)
    if request.mode == 'diagnostic' and firmware.get('generation', {}).get('processor') != 'X-Processor 4':
        raise ValueError('Diagnostic backend requires X-Processor 4')
    if len(request.specs) != 1:
        raise ValueError('Diagnostic backend requires one freestanding module')
    item = mod.load_mod(request.specs[0])
    meta = item['meta']
    if (item['libs'] or item['flags'] or not item['sources']
            or any(p.suffix != '.c' for p in item['sources']) or meta.get('assets') or meta.get('options')):
        raise ValueError('Diagnostic backend supports only freestanding C without flags or libraries')
    if request.mode == 'diagnostic':
        if pinned_firmware(meta) != firmware['id']:
            raise ValueError('Diagnostic module does not support selected firmware')
        if not meta.get('diagnostic_entry', '').isidentifier():
            raise ValueError('Diagnostic module requires a valid entry name')
        if request.toolchain_bin is None:
            raise ValueError('Diagnostic compiler needs an explicit toolchain bin directory')
    else:
        contract = meta.get('recovery_diagnostic')
        if (not contract or pinned_firmware(meta) != firmware['id']
                or contract['firmware_sha256'] != firmware['source']['sha256']
                or firmware['cpu']['arch'] != 'arm32' or request.toolchain_bin is not None):
            raise ValueError('Expected a pinned single-target ARM32 diagnostic mod')
    return item, firmware, build_cpu.for_firmware(firmware)


def _compiler(request, cpu):
    if request.mode == 'diagnostic':
        directory = Path(request.toolchain_bin).resolve()
        suffix = '.exe' if os.name == 'nt' else ''
        return directory / ('arm-none-eabi-gcc' + suffix), directory / ('arm-none-eabi-ld' + suffix)
    tools = build_toolchain.resolve(cpu.toolchain, registry.ROOT, build_toolchain.native_root(registry.ROOT))
    return tools.cc, tools.ld


def _flags(request, cpu):
    if request.mode == 'diagnostic':
        return (*shlex.split(cpu.flags + ' ' + cpu.defaults), '-ffreestanding', '-fno-builtin',
            '-fno-common', '-fno-pic', '-fno-pie', '-fno-unwind-tables', '-fno-asynchronous-unwind-tables',
            '-fdata-sections', '-ffunction-sections', '-Wall', '-Wextra', '-Werror', '-nostdlib')
    return (*shlex.split(cpu.flags), '-Os', '-fomit-frame-pointer', '-ffreestanding', '-fno-builtin',
        '-fno-common', '-fno-pic', '-fno-pie', '-fno-unwind-tables', '-fno-asynchronous-unwind-tables',
        '-ffunction-sections', '-fdata-sections', '-Wall', '-Wextra', '-Werror', '-std=c99',
        '-I', str(mod.HEADER.parent))


def _edge(run, name, action, output, request_file, *args, inputs=(), outputs=()):
    graph = Graph(registry.ROOT)
    graph.rule('diagnostic_action', '$action', audit=True, runner=True)
    graph.edge([output], 'diagnostic_action', [request_file, *inputs], implicit_outputs=outputs,
        implicit=[PYTHON, Path(__file__), TOOLS / 'mod_xp4.py', TOOLS / 'mod_recovery_diagnostic.py',
                  TOOLS / 'mod.py', TOOLS / 'mod_pinned_firmware.py', TOOLS / 'build_cpu.py', TOOLS / 'build_toolchain.py',
                  Path(registry.__file__)],
        variables={'action': shlex.join(map(str, [PYTHON, '-m', __name__, action, output, request_file, *args]))})
    run.register(name, graph)


def build(request: Request, *, root: Path | None = None, jobs: int | None = None) -> Path:
    """Build and return an immutable diagnostic artifact directory."""
    item, firmware, cpu = _selection(request)
    if request.mode == 'recovery-diagnostic':
        from decomp.tools.ninja_toolchain import ensure_compiler
        ensure_compiler(cpu.toolchain, registry.ROOT)
    cc, ld = _compiler(request, cpu)
    flags = _flags(request, cpu)
    context = dict(request=asdict(request), compiler=str(cc), linker=str(ld), flags=flags,
                   environment={**mod_ninja_replay.compiler_environment(), 'PATH': os.environ.get('PATH', '')})
    key = _digest(json.dumps(context, sort_keys=True).encode())[:24]
    scratch = (Path(root) if root is not None else mod.build.build_root()).resolve()
    workspace = NinjaWorkspace(scratch / 'ninja' / 'diagnostics' / _digest(os.fsencode(registry.ROOT))[:24])
    work = workspace.directory / 'requests' / key
    recovery = request.mode == 'recovery-diagnostic'
    names = (['manifest.json', 'diagnostic.elf', 'compile/diagnostic.ld',
              *(f'compile/{index}.o' for index in range(len(item['sources']))),
              'card/ffsys.bin', 'card/ffboot.bin',
              *(f'card/{name}' for name in item['meta'].get('card_files', {})),
              f'{item["name"]}-{request.target}.zip'] if recovery else ['diagnostic.json', 'diagnostic.elf'])
    inputs = [item['directory'] / 'mod.json', firmware['_dir'] / 'firmware.json', *item['sources']]
    if recovery:
        from fujimod import _native
        inputs.extend((registry.source_path(firmware), Path(_native.__file__),
                       *(registry.ROOT / 'fujimod/crates/recovery/src').rglob('*.rs')))
        for name in ('installed.json', 'recipe.json'):
            tools = build_toolchain.resolve(cpu.toolchain, registry.ROOT, build_toolchain.native_root(registry.ROOT))
            if (path := tools.root / name).is_file():
                inputs.append(path)
                if name == 'installed.json':
                    inputs.extend(tools.root / relative for relative in _read(path))
        inputs.extend(item['directory'] / name for name in [item['meta']['delivery_instructions'],
                                                           *item['meta'].get('card_files', {}).values()])
    tools = [cc, cc.resolve(), ld, ld.resolve()]
    for component in ('cc1', 'as'):
        path = Path(subprocess.check_output([cc, '-print-prog-name=' + component], text=True).strip())
        if not path.is_absolute() or not path.is_file():
            raise ValueError('Diagnostic compiler component is unavailable: ' + component)
        tools.extend((path, path.resolve()))
    if not recovery:
        tools.append(cc.parent / ('arm-none-eabi-as' + ('.exe' if os.name == 'nt' else '')))
    inputs.extend(dict.fromkeys(tools))
    request_file, checked, script, symbols = (work / name for name in ('request.json', 'checked.json', 'diagnostic.ld', 'symbols.rsp'))
    context['names'] = names
    with workspace.locked() as run:
        baseline = [work / name for name in ('baseline/ffsys.bin', 'baseline/ffboot.bin')] if recovery else []
        _edge(run, 'diagnostic-plan-' + key, 'plan', checked, request_file, script, symbols,
              inputs=inputs, outputs=[script, symbols, *baseline])
        objects = tuple(register_object(run, ObjectEdge(cc, source.resolve(), flags, (checked,)),
                                       directory=workspace.directory / 'objects') for source in item['sources'])
        # The request describes paths; the declared plan hashes source bytes.
        context['objects'] = list(map(str, objects))
        _write(request_file, context)
        elf, map_file = work / 'link/diagnostic.elf', work / 'link/diagnostic.map'
        link_flags = (('-X',) if not recovery else ()) + ('--no-undefined', '--build-id=none')
        register_link(run, LinkEdge(ld, script, objects, symbols_file=symbols, inputs=(checked,),
                                     flags=link_flags),
                      elf=elf, map_file=map_file)
        stage = work / 'stage'
        _edge(run, 'diagnostic-stage-' + key, 'stage', stage / names[0], request_file, checked, elf,
              inputs=[checked, elf, script, *objects, *baseline, *inputs],
              outputs=[stage / name for name in names[1:]])
        result, current, generations = work / 'result.json', work / 'current', work / 'generations'
        if recovery:
            _edge(run, 'diagnostic-publish-' + key, 'publish', result, request_file, stage,
                  inputs=[stage / name for name in names], outputs=[current / name for name in names])
        else:
            publisher = register_tool(run, registry.ROOT, HostTool('ninja-publish', TOOLS / 'ninja_publish.c',
                                       ('-std=c11', '-O2', '-Wall', '-Wextra', '-Werror')))
            current.mkdir(parents=True, exist_ok=True)
            generations.mkdir(parents=True, exist_ok=True)
            graph = Graph()
            graph.rule('diagnostic_publish', '$action', audit=True, runner=True)
            graph.edge([result], 'diagnostic_publish', [stage / name for name in names],
                       implicit=[publisher], implicit_outputs=[current / name for name in names],
                       variables={'action': shlex.join(map(str, [publisher, result, generations, current, stage, *names]))})
            run.register('diagnostic-publish-' + key, graph)
        try:
            run.build(result, jobs=jobs, capture_output=True)
        except subprocess.CalledProcessError as error:
            raise ValueError('Diagnostic compile/tool failed:\n' + (error.stdout or '') + (error.stderr or '')) from error
        return read_result(result)


def _load_request(request_file):
    data = _read(request_file)
    request = Request(**data['request'])
    item, firmware, cpu = _selection(request)
    if tuple(data['flags']) != _flags(request, cpu):
        raise ValueError('Diagnostic compiler flags differ from the selected profile')
    return data, request, item, firmware, cpu


def _plan(output, request_file, script, symbols):
    data, request, item, firmware, cpu = _load_request(request_file)
    cc, ld = Path(data['compiler']), Path(data['linker'])
    if request.mode == 'diagnostic':
        if (subprocess.check_output([cc, '-dumpfullversion']).strip() != b'7.3.1'
                or subprocess.check_output([cc, '-dumpmachine']).strip() != b'arm-none-eabi'):
            raise ValueError('Diagnostic compiler must be Arm Embedded GCC 7.3.1 arm-none-eabi')
        # Keep the original offline compiler/binutils identity inventory.
        suffix = '.exe' if os.name == 'nt' else ''
        tools = [cc, cc.parent / ('arm-none-eabi-as' + suffix), ld,
                 Path(subprocess.check_output([cc, '-print-prog-name=cc1'], text=True).strip())]
        entry = item['meta']['diagnostic_entry']
        text = (f'ENTRY({entry})\nPHDRS {{ code PT_LOAD FLAGS(5); data PT_LOAD FLAGS(6); }}\n'
            f'SECTIONS {{ . = 0x{mod_xp4.ADDRESS:x}; '
            '.text : { *(.text .text.*) } :code .rodata : { *(.rodata .rodata.*) } :code '
            '. = ALIGN(0x1000); .data : { *(.data .data.*) } :data '
            '.bss : { *(.bss .bss.* COMMON) } :data '
            '.x70mod : { *(.x70mod*) } :data /DISCARD/ : { *(.comment) *(.ARM.attributes) } }\n')
        sources = {str(p.resolve()): _digest(p.read_bytes()) for p in item['sources']}
        checked = dict(sources=sources, tools={str(p): _digest(p.read_bytes()) for p in tools})
        imports = {}
    else:
        from fujimod import recovery
        tools = build_toolchain.resolve(cpu.toolchain, registry.ROOT, build_toolchain.native_root(registry.ROOT))
        if (cc, ld) != (tools.cc, tools.ld):
            raise ValueError('Diagnostic tools differ from the selected profile')
        build_toolchain.verify_host_tools(cpu.toolchain, registry.ROOT, tools.root)
        source = registry.source_path(firmware).read_bytes()
        if len(source) != firmware['source']['size'] or _digest(source) != firmware['source']['sha256']:
            raise ValueError('Official update identity differs')
        files = recovery.build(request.target, source, startup=True)
        ram = files['ffboot.bin']
        contract = item['meta']['recovery_diagnostic']
        if _digest(ram) != contract['baseline_sha256']:
            raise ValueError('Recovery builder changed; requalify this diagnostic against its output')
        at, capacity = mod_recovery_diagnostic.checked_span(ram, contract['replacement'])
        for proof in contract['proofs']:
            mod_recovery_diagnostic.checked_span(ram, proof)
        imports = {}
        for name, proof in contract.get('stock_symbols', {}).items():
            imported, size = mod_recovery_diagnostic.checked_span(ram, proof)
            if not name.isidentifier() or max(imported, at) < min(imported + size, at + capacity):
                raise ValueError('Invalid diagnostic stock import')
            imports[name] = imported
        text = (f'ENTRY({contract["entry"]})\nSECTIONS {{\n'
            f' .text 0x{at:x} : {{ KEEP(*(.text.{contract["entry"]})) *(.text .text.*) }}\n'
            ' .rodata : { *(.rodata .rodata.*) }\n'
            ' .data : { *(.data .data.*) } .bss : { *(.bss .bss.* COMMON) }\n'
            ' .x70mod.hooks 0x7f000000 : { KEEP(*(.x70mod.hooks)) }\n'
            ' .x70mod.strings : { KEEP(*(.x70mod.strings)) }\n'
            ' /DISCARD/ : { *(.comment) *(.ARM.attributes) *(.ARM.exidx*) *(.ARM.extab*) }\n}\n'
            f'ASSERT(SIZEOF(.text) <= {capacity}, "stock routine reservation overflow");\n'
            'ASSERT(SIZEOF(.rodata) + SIZEOF(.data) + SIZEOF(.bss) == 0, "diagnostic needs runtime data");\n')
        for name in ('ffsys.bin', 'ffboot.bin'):
            write_if_changed(output.parent / 'baseline' / name, files[name])
        checked = dict(source_sha256=_digest(source), baseline_sha256=_digest(ram), address=at, capacity=capacity,
            sources={str(p.relative_to(registry.ROOT)): _digest(p.read_bytes()) for p in item['sources']},
            compiler=dict(path=str(cc), sha256=_digest(cc.read_bytes())),
            linker=dict(path=str(ld), sha256=_digest(ld.read_bytes())),
            instructions_sha256=_digest((item['directory'] / item['meta']['delivery_instructions']).read_bytes()))
    write_if_changed(script, text)
    write_link_symbols(symbols, imports)
    _write(output, checked)


def _stage(output, request_file, checked_file, elf_path):
    data, request, item, firmware, cpu = _load_request(request_file)
    checked = _read(checked_file)
    elf_data = elf_path.read_bytes()
    stage = output.parent
    stage.mkdir(parents=True, exist_ok=True)
    # One mutable graph stage owns exactly the current artifact inventory.
    # Removed auxiliary inputs must not survive into a later publication.
    for path in sorted(stage.rglob('*'), reverse=True):
        if path.is_file() or path.is_symlink():
            if str(path.relative_to(stage)) not in data['names']:
                path.unlink()
        elif path.is_dir() and not any(path.iterdir()):
            path.rmdir()
    if request.mode == 'diagnostic':
        entry, segments, executable = mod_xp4._inspect(elf_data, item['meta']['diagnostic_entry'])
        if checked['sources'] != {str(p.resolve()): _digest(p.read_bytes()) for p in item['sources']}:
            raise ValueError('Diagnostic source changed during compilation')
        result = dict(mode='diagnostic', ready_for_hardware=False, firmware=request.target,
            firmware_sha256=firmware['source']['sha256'], cpu_profile=cpu.identifier,
            entry=entry, entry_symbol=item['meta']['diagnostic_entry'], executable=executable,
            elf_sha256=_digest(elf_data), sources=checked['sources'], tools=checked['tools'], flags=data['flags'],
            link_window=dict(address=mod_xp4.ADDRESS, size=mod_xp4.LIMIT-mod_xp4.ADDRESS,
                basis='Isolated emulator allocation only; no camera placement or capacity claim'),
            segments=[dict(address=a, size=len(b), sha256=_digest(b)) for a, b in segments])
        write_if_changed(stage / 'diagnostic.elf', elf_data)
        _write(output, result)
        return
    _stage_recovery(output, data, request, item, cpu, checked, elf_data)


def _stage_recovery(output, data, request, item, cpu, checked, elf_data):
    contract = item['meta']['recovery_diagnostic']
    work, stage = output.parent.parent, output.parent
    ram = (work / 'baseline/ffboot.bin').read_bytes()
    native = ELFFile(io.BytesIO(elf_data))
    if native.elfclass != 32 or not native.little_endian or native['e_machine'] != 'EM_ARM':
        raise ValueError('Expected little-endian ARM32 ELF')
    if any(s.name and s['st_shndx'] in ('SHN_UNDEF', 'SHN_COMMON')
           for s in native.get_section_by_name('.symtab').iter_symbols()):
        raise ValueError('Diagnostic has unresolved or common symbols')
    elf = mod.read_elf(elf_data)
    if set(elf['sections']) != {'.text', '.x70mod.hooks', '.x70mod.strings'}:
        raise ValueError('Diagnostic has unexpected allocated sections')
    payload = elf['sections']['.text']['data']
    at, capacity = checked['address'], checked['capacity']
    if elf['sections']['.text']['address'] != at or native['e_entry'] != at:
        raise ValueError('Diagnostic entry differs from stock routine address')
    records = mod.parse_records(
        (elf['sections']['.x70mod.hooks']['address'], elf['sections']['.x70mod.hooks']['data']),
        (elf['sections']['.x70mod.strings']['address'], elf['sections']['.x70mod.strings']['data']))
    patched, words = mod_recovery_diagnostic.apply(ram, payload, records, contract, mod)
    if checked['sources'] != {str(p.relative_to(registry.ROOT)): _digest(p.read_bytes()) for p in item['sources']}:
        raise ValueError('Diagnostic sources changed during compilation')
    instructions_path = item['directory'] / item['meta']['delivery_instructions']
    instructions = instructions_path.read_bytes()
    if _digest(instructions) != checked['instructions_sha256']:
        raise ValueError('Delivery instructions changed during the build')
    deliver = {'ffsys.bin': (work / 'baseline/ffsys.bin').read_bytes(), 'ffboot.bin': patched}
    for name, relative in item['meta'].get('card_files', {}).items():
        path = Path(name)
        source_path = (item['directory'] / relative).resolve()
        if (path.is_absolute() or '..' in path.parts or '\\' in name or ':' in name or path.as_posix() != name
                or name.lower() in {p.lower() for p in deliver} | {'readme.txt', 'sha256sums.txt'}
                or path.suffix.lower() == '.dat' or not source_path.is_relative_to(item['directory'].resolve())):
            raise ValueError('Invalid diagnostic auxiliary card filename')
        deliver[name] = source_path.read_bytes()
    for name, content in deliver.items():
        write_if_changed(stage / 'card' / name, content)
    manifest = dict(schema='stock-routine-recovery-diagnostic-v1', firmware_id=request.target,
        source_sha256=checked['source_sha256'], baseline_sha256=checked['baseline_sha256'],
        cpu_profile=cpu.identifier, module=item['name'], sources=checked['sources'], contract=contract,
        flags=data['flags'], compiler=checked['compiler'], linker=checked['linker'],
        elf_sha256=_digest(elf_data), replacement=dict(address=at, capacity=capacity,
            size=len(payload), sha256=_digest(payload)), words=words, symbols=elf['symbols'],
        files={name: dict(bytes=len(content), sha256=_digest(content)) for name, content in deliver.items()},
        limits=item['meta']['diagnostic_limits'])
    if instructions_path.read_bytes() != instructions:
        raise ValueError('Delivery instructions changed during the build')
    delivered = dict(deliver, **{'README.txt': instructions})
    delivered['SHA256SUMS.txt'] = ''.join(_digest(content) + '  ' + name + '\n'
        for name, content in delivered.items()).encode()
    archive = stage / f'{item["name"]}-{request.target}.zip'
    # Fixed metadata keeps delivery bytes identical across graph repairs.
    with zipfile.ZipFile(archive, 'w', compression=zipfile.ZIP_DEFLATED, compresslevel=9) as package:
        for name, content in delivered.items():
            info = zipfile.ZipInfo(name, (1980, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = 0o100644 << 16
            package.writestr(info, content, compress_type=zipfile.ZIP_DEFLATED, compresslevel=9)
    manifest['instructions'] = dict(path=str(instructions_path.relative_to(registry.ROOT)), sha256=_digest(instructions))
    manifest['archive'] = dict(file=archive.name, bytes=archive.stat().st_size, sha256=_digest(archive.read_bytes()))
    write_if_changed(stage / 'diagnostic.elf', elf_data)
    write_if_changed(stage / 'compile/diagnostic.ld', (work / 'diagnostic.ld').read_bytes())
    for index, obj in enumerate(data['objects']):
        write_if_changed(stage / f'compile/{index}.o', Path(obj).read_bytes())
    _write(output, manifest)


def _publish(output, request_file, stage):
    """Publish the recovery package's nested artifact tree under the graph lease."""
    data = _read(request_file)
    actual = {str(path.relative_to(stage)) for path in stage.rglob('*') if path.is_file()}
    if actual != set(data['names']):
        raise ValueError('Diagnostic artifact tree differs from declared members')
    generations = output.parent / 'generations'
    generations.mkdir(parents=True, exist_ok=True)
    temporary = Path(tempfile.mkdtemp(prefix='.diagnostic-', dir=generations))
    generation = generations / temporary.name.removeprefix('.')
    try:
        shutil.copytree(stage, temporary, dirs_exist_ok=True, symlinks=True)
        pointer = output.parent / '.publishing-result.json'
        publish_generation(temporary, generation, pointer)
        for name in data['names']:
            alias = output.parent / 'current' / name
            alias.parent.mkdir(parents=True, exist_ok=True)
            pending = alias.with_name('.' + alias.name + '.publishing')
            pending.unlink(missing_ok=True)
            pending.symlink_to(generation / name)
            pending.replace(alias)
        pointer.replace(output)
    finally:
        if temporary.exists():
            shutil.rmtree(temporary)


if __name__ == '__main__':
    try:
        {'plan': _plan, 'stage': _stage, 'publish': _publish}[sys.argv[1]](*map(Path, sys.argv[2:]))
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        sys.exit(f'Diagnostic Ninja: {error}')
