"""Support for the mod framework's tests (decomp/mods/README.md, "Tests").

Tests live in decomp/mods/<mod>/tests/test_*.py (framework tests in
decomp/mods/lib/tests/) and are run by `decomp/tools/mod.py test [MOD ...]`.
Request build artifacts from the shared graph and keep reports in the mod's
ignored output directory decomp/mods/<mod>/out/tests/ (decomp/mods/.gitignore).

This module provides import paths, test output directories, shared build
requests, and Sequence: ordered cases that share one fixture, each reported
as a subTest.
"""
import hashlib
import json
import os
import subprocess
from pathlib import Path
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[4]
MODS = ROOT/'decomp/mods'
from decomp.tools import mod  # noqa: E402

def sha256(data):
    return hashlib.sha256(data).hexdigest()


def out_dir(name):
    """The ignored output directory of a mod (or of lib): decomp/mods/<name>/out."""
    return MODS/name/'out'


def toolchain_available():
    return all(Path(p).is_file() and os.access(p, os.X_OK)
               for p in (mod.build.CC, mod.build.LD, mod.build.OBJCOPY))


def require_toolchain():
    """Skip when the native compiler or binutils are missing."""
    if not toolchain_available():
        raise unittest.SkipTest(f'Native toolchain {mod.build.NATIVE_ROOT} unavailable')


def build_request(specs, mode, **options):
    """The shared Ninja request that `request_build` and `declared` name."""
    from decomp.tools import mod_ninja

    return mod_ninja.Request(tuple(map(os.fspath, specs)), mode=mode, **options)


def declared(specs, mode, **options):
    """Mark a test module, class or function with the build it will request.

    pytest builds a declared request during collection, before a test's time
    limit starts, together with every other declared request. The test still
    calls `request_build` with the same arguments and reads Ninja's output
    directory."""
    import pytest

    if not toolchain_available():
        return pytest.mark.skip(reason=f'Native toolchain {mod.build.NATIVE_ROOT} unavailable')
    return pytest.mark.ninja_build(build_request(specs, mode, **options))


def request_build(specs, mode, **options):
    """Request a shared Ninja build and return its read-only generation."""
    from decomp.tools import mod_ninja

    require_toolchain()
    try:
        return mod_ninja.build(build_request(specs, mode, **options))
    except subprocess.CalledProcessError as error:
        diagnostics = "\n".join(str(part).strip() for part in (error.stdout, error.stderr) if part)
        raise mod_ninja.mod.ModError(diagnostics or str(error)) from error


def shared(name):
    """A finished shared build by name (decomp/mods/lib/tests/shared_builds.py); never builds."""
    from decomp.mods.lib.tests import shared_builds

    require_toolchain()
    return shared_builds.path(name)


def runtime(spec):
    """The finished shared runtime build that contains `spec` (a mod name or a fixture directory)."""
    from decomp.mods.lib.tests import shared_builds

    require_toolchain()
    return shared_builds.path(shared_builds.runtime_build(spec))


# INIT's budget: a runtime's inits run far longer than one guest call's default.
INIT_INSTRUCTIONS = 400_000_000


def load_manifest(build_dir):
    return json.loads((Path(build_dir)/'manifest.json').read_text())


def install_runtime(board, build, *, at_link_address=False, init=False) -> dict[str, int]:
    """Place and install a runtime build where the USB installer would, or at
    its link address as SD boot runs it (a pack's resident CRC matches only
    an image there). With `init`, then run its inits as the installer does
    (install_prepared_runtime)."""
    from elftools.elf.elffile import ELFFile
    build = Path(build)
    manifest = load_manifest(build)
    with (build/'mods.elf').open('rb') as stream:
        elf_symbols = {symbol.name: symbol['st_value']
                       for symbol in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}

    old_base = int(manifest['regions'][0]['address'], 16)
    old_size = manifest['regions'][0]['size']
    with tempfile.TemporaryDirectory(prefix='x70-runtime-placement-') as temporary:
        placed = install_prepared_runtime(board, build, Path(temporary),
                                          at_link_address=at_link_address, init=init)
    base = int(placed['regions'][0]['address'], 16)
    symbols = {name: value+base-old_base if old_base <= (value & 0x3fffffff) < old_base+old_size else value
               for name, value in elf_symbols.items()}
    if 'Focalized_frameTelemetry' in symbols:
        from tools.focalized_ui.frame_monitor import observe_frames
        observe_frames(board, symbols, fail_on_miss=True)
    return symbols


def install_prepared_runtime(board, build, output, *, at_link_address=False, init=False):
    """Allocate, relocate and INSTALL a recorded artifact; no ELF or source build.

    INSTALL writes the words, including startup ones that point stock at
    tables the inits build (lib-menu-setup's SET-UP child table, for one).
    The camera installer runs INIT after INSTALL (tools/x70_mod_install.py);
    `init` does the same, so stock code reading those tables finds them
    built."""
    from emulator.testbed.guest_calls import guest_call
    from tools.runtime_install.body_facts import X70_110
    from tools.runtime_install.placement import allocation_size, fixed_region, placement_kind
    from decomp.tools.runtime_artifact import place

    build = Path(build)
    manifest = load_manifest(build)
    size = allocation_size(manifest)
    alignment = manifest['region']['alignment']
    # Place the image where the camera installer does: large images use the
    # surveyed low-DRAM gap and leave the stock heap to the mod.
    if at_link_address:
        base = int(manifest['regions'][0]['address'], 16)
    elif placement_kind(size, manifest) == 'low-dram':
        base, capacity = fixed_region(manifest)
        if size > capacity or base % alignment:
            raise RuntimeError('Runtime image does not fit the aligned low-DRAM gap')
    else:
        request = size+alignment
        raw = guest_call(board, X70_110.malloc, request)
        if not X70_110.heap[0] <= raw <= X70_110.heap[1]-request:
            raise RuntimeError(f'Runtime allocation 0x{raw:08x}+0x{request:x} is outside the stock heap')
        base = (raw+alignment-1)&~(alignment-1)
    _, payload, placed = place(build, manifest, base, size, Path(output),
                               int(manifest['runtime']['nonce'], 16))
    board.write_memory(base, payload)
    runtime = placed['runtime']
    guest_call(board, base+runtime['control_offset'], runtime['operations']['install'])
    if init and runtime.get('inits_count', 0):
        status = guest_call(board, base+runtime['control_offset'], runtime['operations']['init'],
                            timeout_instructions=INIT_INSTRUCTIONS)
        if status:
            raise RuntimeError(f'Runtime INIT returned {status:#x}')
    return placed


class Sequence:
    """Cases that run in order on one fixture.

    Each `with sequence.case(kind, **params):` block is a subTest of `test`.
    Later cases depend on the state earlier ones leave, so after a failed case
    every remaining case is skipped. `cases` lists each passed case with its
    params and anything recorded through `note()` (written only by a CLI
    --save option).
    """

    def __init__(self, test):
        self.test, self.failed, self.cases = test, None, []

    def case(self, kind, **params):
        return _Case(self, kind, params)

    def summary(self):
        counts = {}
        for case in self.cases:
            counts[case['kind']] = counts.get(case['kind'], 0)+1
        return dict(cases=len(self.cases), by_kind=counts)


class _Case:
    def __init__(self, sequence, kind, params):
        self.sequence, self.kind, self.params, self.info = sequence, kind, params, {}
        self.sub = None

    def note(self, **info):
        self.info.update(info)

    def __enter__(self):
        if self.sequence.failed:
            raise unittest.SkipTest(f'remaining cases depend on the failed case {self.sequence.failed}')
        self.sub = self.sequence.test.subTest(self.kind, **self.params)
        self.sub.__enter__()
        return self

    def __exit__(self, kind, value, traceback):
        if kind is None:
            try:
                self.sequence.cases.append(dict(dict(kind=self.kind, **self.params), **self.info, outcome='pass'))
            except BaseException:
                kind, value, traceback = sys.exc_info()
        if kind is not None:
            self.sequence.failed = self.kind
        return self.sub.__exit__(kind, value, traceback)
