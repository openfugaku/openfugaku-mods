"""Ninja rules that produce checked build inputs.

`request_lfs` materializes one Git LFS object at its tracked path.
`request_unpacked` produces one firmware's registry map. Readers ask the graph
for what they read instead of requiring a setup command, and an unchanged
checkout runs no edge.
"""

from __future__ import annotations

from contextlib import contextmanager
from contextvars import ContextVar
from hashlib import sha256
import json
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

from decomp.tools import build_scratch, ninja_graph
from decomp.tools.ninja_graph import Graph, NinjaWorkspace
from tools import firmware_registry
from tools.workspace import lfs
from tools.workspace import file_clone

WORKSPACE = '.tools/ninja/build-inputs'
STAMP = '.ninja-unpacked'
_SESSION: ContextVar[Path | None] = ContextVar('checked_input_session', default=None)


def _session() -> Path | None:
    if (session := _SESSION.get()) is not None:
        return session
    if name := os.environ.get(lfs.BUILD_INPUTS_ENV):
        return Path(name)
    return None


@contextmanager
def build_session():
    """Share successful checked-input requests for the lifetime of this build."""
    if _session() is not None:
        yield
        return
    with lfs.build_queries(), tempfile.TemporaryDirectory(
            prefix='fujimod-checked-inputs-', dir=build_scratch.temporary_directory()) as directory:
        token = _SESSION.set(Path(directory))
        try:
            for key, path in tuple(_SATISFIED.items()):
                if _output_exists(key, path):
                    _publish(key, path)
            yield
        finally:
            _SESSION.reset(token)


def child_environment(environment=None):
    session = _session()
    if session is None:
        return environment
    return dict(os.environ if environment is None else environment, **{lfs.BUILD_INPUTS_ENV: str(session)})


def _root(root: Path | None = None) -> Path:
    return Path(root or firmware_registry.ROOT)


def _workspace(root: Path, kind: str, output: Path) -> NinjaWorkspace:
    # One writer per output family, rather than one writer per checkout.
    # All units of a firmware share its mapped root: rebuilding the main map
    # can delete lazy unit directories, so those units must never run apart.
    token = sha256(str(output.resolve()).encode()).hexdigest()
    return NinjaWorkspace(root / WORKSPACE / kind / token)


def _rules(root: Path) -> Graph:
    graph = Graph(root)
    python = ninja_graph.escape(shlex.quote(str(ninja_graph.PYTHON)))
    root_arg = ninja_graph.escape(shlex.quote(str(root)))
    graph.rule('materialize_lfs',
               f'{python} -m tools.checked_inputs_actions lfs --root {root_arg} '
               '--pointer $in --output $out')
    graph.rule('unpack_firmware',
               f'{python} -m tools.checked_inputs_actions unpack '
               f'--root {root_arg} '
               '--firmware $firmware --unit=$unit --manifest $manifest --stamp $stamp')
    return graph


def _checked_pointer(name: str, root: Path) -> tuple[str, int] | None:
    """The pointer the index holds for ``name``, whether or not it is checked out."""
    return lfs.indexed_pointer(name, root) or lfs.pointer(root / name)


def _settle_materialized(name: str, oid: str, root: Path) -> None:
    """Record an already-materialized LFS file's stat in the index.

    A checkout whose index still holds the pointer's size and time reports a
    materialized file as modified although its bytes match the pointer, as
    after a fill whose index write was lost. Invalidating the stale stat makes Git
    check the bytes through its clean filter. Bytes that differ from the pointer
    are left alone, and every indexed blob is preserved."""
    path = root / name
    if not path.is_file():
        return
    if subprocess.run(['git', 'diff-files', '--quiet', '--', name],
                      cwd=root, capture_output=True).returncode == 0:
        return
    if firmware_registry.file_sha256(path) != oid:
        return
    lfs.configure_clean_filter(root)
    lfs.refresh_stat([name], root)


def _lfs_edge(graph: Graph, name: str, root: Path) -> Path | None:
    """Register the LFS rule's output for one tracked file; None when untracked.

    The edge is always registered; the stamp beside it names the checked-in
    pointer, so Ninja decides whether the file is current. A file that still
    holds its pointer cannot be an up-to-date output, so it is removed before
    Ninja stats the edge. Call under the workspace lease: an earlier pointer
    observation must never remove another request's completed output.
    """
    named = _checked_pointer(name, root)
    if named is None:
        return None
    oid, size = named
    target = root / name
    if target.is_file() and lfs.pointer(target) is None and target.stat().st_size == size:
        _settle_materialized(name, oid, root)
    else:
        target.unlink(missing_ok=True)
    stamp = lfs_inputs(name, root=root)[0]
    ninja_graph.write_if_changed(stamp, json.dumps(dict(path=name, oid=oid, size=size), sort_keys=True) + '\n')
    graph.edge([target], 'materialize_lfs', [stamp],
               implicit=lfs_inputs(name, root=root)[1:])
    return target


def lfs_inputs(name: str, *, root: Path = None) -> list[Path]:
    """The pointer stamp and action modules one LFS edge reads."""
    root = _root(root)
    stamp = root / WORKSPACE / 'pointers' / f'{sha256(name.encode()).hexdigest()[:16]}.json'
    return [stamp,
            Path(__file__).with_name('checked_inputs_actions.py').resolve(),
            Path(firmware_registry.__file__).resolve(),
            Path(lfs.__file__).resolve(),
            Path(file_clone.__file__).resolve()]


def _safe_relative(path: Path, root: Path) -> str:
    try:
        return str(path.resolve().relative_to(root.resolve()))
    except ValueError as error:
        raise ValueError(f'{path} is not inside {root}') from error


def _code_inputs(entry: dict) -> list[Path]:
    """The unpacker's Python modules and native decoder, when present."""
    paths = {Path(firmware_registry.__file__).resolve(),
             Path(firmware_registry.prepared_inputs.__file__).resolve(),
             Path(__file__).with_name('checked_inputs_actions.py').resolve()}
    method = entry['unpack']['method']
    if entry['unpack'].get('segment_table'):
        paths.add((firmware_registry.ROOT / 'tools/firmware_segments.py'))
    if method in ('len-sections', 'sunp-container'):
        paths.add(firmware_registry.ROOT / 'tools/firmware_containers.py')
    elif method == 'sony-fdat':
        paths.add(firmware_registry.ROOT / 'tools/sony_firmware/__init__.py')
    elif method == 'ricoh-gr-lz':
        paths.add(firmware_registry.ROOT / 'tools/unpack_ricoh.py')
    try:
        import fujimod
        from fujimod import _native
        paths.add(Path(fujimod.__file__).resolve())
        paths.add(Path(_native.__file__).resolve())
    except (ImportError, TypeError):
        pass
    return sorted(path for path in paths if path.is_file())


def _unit_outputs(entry: dict, unit: str) -> list[Path]:
    out = firmware_registry.unit_path(entry, 'mapped', unit)
    return [out / 'manifest.json', out / 'strings.tsv', out / f'{unit}.bin',
            out / f"{entry['id']}-{unit}.elf"]


def _main_outputs(entry: dict) -> list[Path]:
    out = firmware_registry.path(entry, 'mapped')
    paths = [out / 'manifest.json', out / 'strings.tsv', out / f"{entry['id']}.elf"]
    unpack = entry['unpack']
    if unpack.get('independent_streams') or unpack.get('segment_table'):
        return paths
    if unpack['method'] in ('len-sections', 'sunp-container', 'sony-fdat', 'ricoh-gr-lz'):
        return paths
    for stream in unpack.get('streams', []):
        paths.append(out / f"{stream['name']}.bin")
        if stream.get('lazy_unit'):
            paths.extend(_unit_outputs(entry, stream['name']))
    for region in unpack.get('raw_regions', []):
        paths.append(out / f"{region['name']}.bin")
    if unpack.get('overlays'):
        paths.append(out / 'overlay-descriptors.bin')
        for unit in unpack['overlays'].get('units', []):
            paths.extend(_unit_outputs(entry, unit['name']))
    for unit in unpack.get('raw_units', []):
        paths.extend(_unit_outputs(entry, unit['name']))
    return paths


def _edge_unit(entry: dict, unit: str) -> str | None:
    """The unit one unpack edge writes, or None when the whole firmware is one edge."""
    unpack = entry['unpack']
    if unpack.get('independent_streams') and unit != 'main':
        return unit
    if unpack['method'] == 'x70-flash-map':
        raw = {spec['name'] for spec in unpack.get('raw_units', [])}
        if unit != 'main' and unit in raw:
            return unit
    return None


def unpack_inputs(entry: dict, unit: str = 'main', *, root: Path = None) -> tuple[Path, list[Path]]:
    """The source and implicit inputs one unpack edge reads."""
    root = _root(root)
    storage_path = firmware_registry.stored_copy(entry, root=root)
    source = firmware_registry.relative_registry_path(entry['source']['path'], root=root)
    implicit = _code_inputs(entry)
    implicit.append(Path(entry['_dir']) / 'firmware.json')
    if storage_path is not None:
        implicit.append(storage_path)
    return source, implicit


# What this process has already asked the graph for and received. A checkout's
# inputs stay as they are while one process runs, so each LFS file and each
# firmware unit is requested once and the answer kept: a test run asked for the
# same unpacked firmware hundreds of times, a quarter of a second or more each.
_SATISFIED: dict[tuple, Path] = {}


def forget() -> None:
    """Ask the graph again from now on, for a caller that changes an input itself."""
    _SATISFIED.clear()
    if (session := _session()) is not None:
        for path in session.glob('*.json'):
            path.unlink(missing_ok=True)


def _receipt(key: tuple) -> Path | None:
    session = _session()
    if session is None:
        return None
    return session / (sha256(json.dumps(key).encode()).hexdigest() + '.json')


def _publish(key: tuple, path: Path) -> None:
    if (receipt := _receipt(key)) is not None:
        ninja_graph.write_if_changed(receipt, json.dumps(str(path.absolute())))


def _remember(key: tuple, path: Path) -> None:
    _SATISFIED[key] = path
    _publish(key, path)


def _output_exists(key: tuple, path: Path) -> bool:
    return (path / 'manifest.json' if key[0] == 'unpacked' else path).is_file()


def _satisfied(key: tuple) -> Path | None:
    """Reuse a successful request while its output is present."""
    path = _SATISFIED.get(key)
    if path is not None and _output_exists(key, path):
        return path
    _SATISFIED.pop(key, None)
    if (receipt := _receipt(key)) is not None:
        try:
            path = Path(json.loads(receipt.read_text()))
        except FileNotFoundError:
            return None
        if _output_exists(key, path):
            _SATISFIED[key] = path
            return path
    return None


class LfsInputUnavailable(lfs.InputUnavailable, firmware_registry.RegistryError):
    """`lfs.InputUnavailable` from the checked graph, whose callers catch the registry's error."""


def request_lfs(name: str, *, root: Path | None = None) -> Path:
    """Produce one tracked LFS file and return its path; once a process for each file."""
    root = _root(root)
    key = ('lfs', str(root), name)
    if (kept := _satisfied(key)) is not None:
        return kept
    # An action's scratch root holds the declared bytes and no Git checkout:
    # there is no pointer to rebuild from, and taking the workspace lease would
    # write beside the root from a build step.
    target = root / name
    if not (root / '.git').exists() and target.is_file() and lfs.pointer(target) is None:
        return target
    with _workspace(root, "lfs", root / name).locked() as run:
        if (kept := _satisfied(key)) is not None:
            return kept
        graph = _rules(root)
        target = _lfs_edge(graph, name, root)
        if target is None:
            return root / name
        run.register('request', graph)
        try:
            run.build(target, capture_output=True)
        except subprocess.CalledProcessError as error:
            detail = ((error.stdout or '') + (error.stderr or '')).strip()
            raise LfsInputUnavailable(f'could not materialize {name}: {detail}') from error
        _remember(key, target)
    return target


def request_unpacked(entry: dict, unit: str = 'main', *, root: Path | None = None) -> Path:
    """Produce one firmware unit's unpacked map and return its directory; once a
    process for each unit."""
    root = _root(root)
    key = ('unpacked', str(root), entry['id'], unit)
    if (kept := _satisfied(key)) is not None:
        return kept
    requested = (firmware_registry.unit_path(entry, 'mapped', unit) if unit != 'main'
                 else firmware_registry.path(entry, 'mapped'))
    if not requested.resolve().is_relative_to((root / '.tools').resolve()):
        return requested
    edge_unit = _edge_unit(entry, unit)
    edge_output = (firmware_registry.unit_path(entry, 'mapped', edge_unit) if edge_unit
                   else firmware_registry.path(entry, 'mapped'))
    manifest = edge_output / 'manifest.json'
    storage_path = firmware_registry.stored_copy(entry, root=root)
    source, implicit = unpack_inputs(entry, unit, root=root)
    source_name = _safe_relative(source, root)
    outputs = (_main_outputs(entry) if edge_unit is None else _unit_outputs(entry, edge_unit))
    stamp = edge_output / STAMP
    outputs = [manifest, *(path for path in dict.fromkeys([*outputs, stamp]) if path != manifest)]
    # An unpack from before the registry entry gained a unit lacks that unit's files.
    if all(path.is_file() for path in outputs):
        return requested
    storage_name = _safe_relative(storage_path, root) if storage_path is not None else None
    named_storage = _checked_pointer(storage_name, root) if storage_name is not None else None
    if named_storage is not None:
        request_lfs(storage_name, root=root)
    # Materialization owns its own per-path lease. Do it before source_path
    # can hydrate a raw source, and before taking the firmware lease. Each
    # source has exactly one Ninja producer; source_path still verifies and
    # decompresses a stored source under its publication lock.
    request_lfs(source_name, root=root)
    firmware_registry.source_path(entry)
    if os.name == 'nt':
        from tools import checked_inputs_actions
        checked_inputs_actions.unpack_firmware(
            entry['id'], edge_unit, str(manifest), str(stamp), root=str(root))
        return requested
    with _workspace(root, "unpack", firmware_registry.path(entry, 'mapped')).locked() as run:
        if (kept := _satisfied(key)) is not None:
            return kept
        graph = _rules(root)
        graph.edge(outputs, 'unpack_firmware',
                   [source], implicit=implicit,
                   variables=dict(firmware=shlex.quote(entry['id']), unit=shlex.quote(edge_unit or ''),
                                  manifest=shlex.quote(str(manifest)),
                                  stamp=shlex.quote(str(stamp))))
        run.register('request', graph)
        try:
            run.build(manifest, capture_output=True)
        except subprocess.CalledProcessError as error:
            detail = ((error.stdout or '') + (error.stderr or '')).strip()
            raise firmware_registry.RegistryError(
                f'could not unpack {entry["id"]}/{unit}: {detail}') from error
        _remember(key, requested)
    return requested
