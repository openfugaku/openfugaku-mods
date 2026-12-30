"""Portable, reusable X70 emulator checkpoints for Focalized UI tools and tests."""
from collections.abc import Mapping
import functools
import hashlib
import inspect
import json
import os
from pathlib import Path
import shutil
import tempfile
from typing import NamedTuple

from tools.focalized_ui.cache_eviction import (
    evict_cache_entries,
    locked_cache_entry,
    mark_cache_entry_used,
)


ROOT = Path(__file__).resolve().parents[2]
REC_READY = "rec-ready"
FOCALIZED_REC_READY = "rec-ready-focalized-ui-runtime"
LANGUAGE_SETUP_PAGE1 = "language-setup-page1"
LANGUAGE_SETUP_READY = "language-setup-ready"
LANGUAGE_SHOOTING_READY = "language-shooting-ready"
MENU_THEME_X100VI = "menu-theme-x100vi"
STOCK_SETUP_READY = "stock-setup-ready"
FOCALIZED_SETUP_READY = "focalized-ui-setup-ready"
STOCK_SHOOTING_READY = "stock-shooting-menu-ready"
FOCALIZED_SHOOTING_READY = "focalized-ui-shooting-menu-ready"
MOD_SETUP_READY = "mod-setup-ready"
MOD_SHOOTING_READY = "mod-shooting-menu-ready"
_STOCK_DERIVED_STATES = {STOCK_SETUP_READY, STOCK_SHOOTING_READY}
_FOCALIZED_DERIVED_STATES = {
    FOCALIZED_REC_READY, LANGUAGE_SETUP_PAGE1, LANGUAGE_SETUP_READY,
    LANGUAGE_SHOOTING_READY, MENU_THEME_X100VI,
    FOCALIZED_SETUP_READY, FOCALIZED_SHOOTING_READY,
}
_MOD_DERIVED_STATES = {MOD_SETUP_READY, MOD_SHOOTING_READY}
_BUILD_DERIVED_STATES = _FOCALIZED_DERIVED_STATES | _MOD_DERIVED_STATES
_DERIVED_STATES = _STOCK_DERIVED_STATES | _BUILD_DERIVED_STATES
_STATE_CACHE_VERSION = 2
_REC_BOOT_INSTRUCTIONS = 120_000_000
_CACHE_DIR = ROOT / "decomp/mods/focalized-ui/out/tests/emulator-states"


class BoardAtState(NamedTuple):
    board: object
    prepared: object


def _observe_frames(board, prepared):
    if isinstance(prepared, Mapping) and 'Focalized_frameTelemetry' in prepared:
        from tools.focalized_ui.frame_monitor import observe_frames
        observe_frames(board, prepared, fail_on_miss=True)


def _jsonable(value):
    if isinstance(value, Path):
        return str(value.resolve())
    if isinstance(value, Mapping):
        return {str(key): _jsonable(item) for key, item in value.items()}
    if isinstance(value, (list, tuple)):
        return [_jsonable(item) for item in value]
    if isinstance(value, (str, int, float, bool)) or value is None:
        return value
    return repr(value)


def _sha256(data):
    return hashlib.sha256(data).hexdigest()


@functools.cache
def native_extension_sha256():
    """The loaded native extension's bytes: checkpoints restore only into the
    build that saved them, and its version string does not change per build."""
    from fujimod import _native
    return _sha256(Path(_native.__file__).read_bytes())


def _preparation_identity(prepare):
    if prepare is None:
        return None
    function = getattr(prepare, "__func__", prepare)
    source = inspect.getsourcefile(function)
    return {
        "callable": f"{function.__module__}.{function.__qualname__}",
        "source_sha256": _sha256(Path(source).read_bytes()) if source else None,
    }


def _identity(state, options, build, prepare, *, base_state, base_prepare,
              cache_identity):
    profile = options.get("firmware_profile")
    profile_manifest = getattr(profile, "manifest", {})
    firmware = {
        "id": getattr(profile, "firmware_id", None),
        "profile_sha256": getattr(profile, "profile_sha256", None),
        "source_sha256": profile_manifest.get("source_sha256"),
    }
    manifest_path = Path(build) / "manifest.json" if build is not None else None
    manifest_sha256 = (
        _sha256(manifest_path.read_bytes()) if manifest_path is not None else None
    )
    return {
        "cache_version": _STATE_CACHE_VERSION,
        "state": state,
        "firmware": firmware,
        "options": _jsonable({
            name: value for name, value in options.items()
            if name != "firmware_profile"
        }),
        "build_manifest_sha256": manifest_sha256,
        "native_extension_sha256": native_extension_sha256(),
        "state_helper_sha256": _sha256(Path(__file__).read_bytes()),
        "frame_budget_sha256": _sha256((ROOT / 'tools/focalized_ui/frame-budget.json').read_bytes()),
        "prepare": _preparation_identity(prepare),
        "base_state": base_state,
        "base_prepare": _preparation_identity(base_prepare),
        "cache_identity": _jsonable(cache_identity),
    }


def _atomic_write(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as stream:
        temporary = Path(stream.name)
        stream.write(data)
        stream.flush()
        os.fsync(stream.fileno())
    temporary.replace(path)


def _boot_rec_ready(board, options):
    from emulator.viewer.x70_110.session import X70MenuSession

    session = X70MenuSession(board, options=options)
    try:
        board.run(
            _REC_BOOT_INSTRUCTIONS + 2 * board.quantum,
            pause_after=_REC_BOOT_INSTRUCTIONS,
        )
        if board.failure is not None:
            raise RuntimeError(f"REC checkpoint boot failed: {board.failure}")
        state = session.sample(pixels=False, diagnostics=False)
        ui = state["ui"]
        if ui["mode"] != 3 or ui["pending"] or ui["busy"]:
            raise RuntimeError(f"Recorded REC checkpoint did not reach idle REC: {ui}")
    finally:
        session._close_remote()


def board_at_state(state, *, options, build=None, prepare=None, base_state=None,
                   base_prepare=None, cache_identity=None):
    """Return a fresh board restored to a cached named state.

    Derived states use ``prepare(board, build)`` after restoring their base
    state. The preparation result is returned with the board.
    """
    from fujimod import _native
    from emulator.browser_factory import make_board

    if state != REC_READY and state not in _DERIVED_STATES:
        raise ValueError(f"Unknown Focalized UI emulator state: {state}")
    if state == REC_READY:
        if build is not None or prepare is not None or base_state is not None:
            raise ValueError("REC_READY does not accept derived-state inputs")
    elif state in _BUILD_DERIVED_STATES and build is None:
        raise ValueError(f"{state} requires a build and preparation function")
    elif state in _STOCK_DERIVED_STATES and build is not None:
        raise ValueError(f"{state} does not accept a build")
    if state != REC_READY and prepare is None:
        raise ValueError(f"{state} requires a preparation function")
    if base_prepare is not None and base_state is None:
        raise ValueError("base_prepare requires an explicit base_state")

    if state in _DERIVED_STATES:
        base_state = REC_READY if base_state is None else base_state
        if (base_state != REC_READY and
                not (state in _BUILD_DERIVED_STATES and
                     base_state in _STOCK_DERIVED_STATES and
                     base_prepare is not None)):
            raise ValueError(f"Unsupported base state for {state}: {base_state}")

    identity = _identity(
        state, options, build, prepare,
        base_state=base_state,
        base_prepare=base_prepare,
        cache_identity=cache_identity,
    )
    identity_bytes = json.dumps(
        identity, sort_keys=True, separators=(",", ":")
    ).encode()
    key = _sha256(identity_bytes)
    entry = _CACHE_DIR / state / key
    checkpoint_path = entry / "checkpoint.bin"
    metadata_path = entry / "metadata.json"
    entry.parent.mkdir(parents=True, exist_ok=True)
    with locked_cache_entry(entry):
        board = None
        try:
            metadata = json.loads(metadata_path.read_text())
            if (metadata.get("identity_sha256") == key
                    and checkpoint_path.is_file()):
                board = make_board(**options)
                if metadata["controls_connected"]:
                    from tools.raw_exposure.remote import connect_controls

                    connect_controls(board)
                saved = _native.emulator.Checkpoint.from_bytes(
                    checkpoint_path.read_bytes()
                )
                board.restore_checkpoint(saved)
                mark_cache_entry_used(entry)
                _observe_frames(board, metadata.get("prepared"))
                return BoardAtState(board, metadata.get("prepared"))
        except Exception:
            if board is not None:
                board.close()
            board = None

        if state == REC_READY:
            if board is None:
                board = make_board(**options)
            _boot_rec_ready(board, options)
            prepared = None
        else:
            if board is not None:
                board.close()
            base = board_at_state(
                base_state,
                options=options,
                prepare=base_prepare,
            )
            board = base.board
            try:
                prepared = prepare(
                    board, Path(build) if build is not None else None)
            except BaseException:
                board.close()
                raise

        temporary_entry = Path(tempfile.mkdtemp(
            prefix=f".{key}.", dir=entry.parent))
        try:
            checkpoint = board.checkpoint().to_bytes()
            _atomic_write(temporary_entry / "checkpoint.bin", checkpoint)
            metadata = {
                "identity_sha256": key,
                "controls_connected": board.native.controls_connected(),
                "prepared": _jsonable(prepared),
            }
            _atomic_write(
                temporary_entry / "metadata.json",
                (json.dumps(metadata, sort_keys=True) + "\n").encode(),
            )
            if entry.exists():
                shutil.rmtree(entry)
            temporary_entry.rename(entry)
            mark_cache_entry_used(entry)
            evict_cache_entries(
                entry,
                candidates=lambda: entry.parent.iterdir(),
                eviction_lock=entry.parent / ".eviction.lock",
            )
            _observe_frames(board, prepared)
            return BoardAtState(board, prepared)
        except BaseException:
            shutil.rmtree(temporary_entry, ignore_errors=True)
            board.close()
            raise
