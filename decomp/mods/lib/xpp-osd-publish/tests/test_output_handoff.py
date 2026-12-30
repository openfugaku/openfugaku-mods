"""Output-keyed XPP display acknowledgement bookkeeping."""
import ctypes
from pathlib import Path
import shutil
import subprocess


ROOT = Path(__file__).resolve().parents[5]
PUBLISH = ROOT / "decomp/mods/lib/xpp-osd-publish"
UNKNOWN = 0xFFFFFFFF


def _record(library, name):
    return ctypes.c_uint.in_dll(library, name).value


def test_output_handoff_invalidates_stale_ack_and_requires_new_output_boundaries(tmp_path):
    compiler = shutil.which("cc") or shutil.which("clang")
    assert compiler, "a C compiler is required for the output handoff unit test"
    shared = tmp_path / "output_handoff.so"
    subprocess.run([
        compiler, "-std=c99", "-shared", "-fPIC", "-Wall", "-Wextra", "-Werror",
        "-I", str(PUBLISH / "include"), str(PUBLISH / "output_handoff.c"),
        "-o", str(shared),
    ], check=True, timeout=30)
    library = ctypes.CDLL(str(shared))
    observe = library.xpp_osd_publish_output_handoff_observe
    observe.argtypes = (ctypes.c_uint, ctypes.c_uint)
    observe.restype = ctypes.c_uint
    copied = library.xpp_osd_publish_output_handoff_on_copy
    copied.argtypes = (ctypes.c_uint, ctypes.c_uint, ctypes.c_uint, ctypes.c_uint)
    commit = library.xpp_osd_publish_on_frame_commit
    commit.argtypes = (ctypes.c_uint, ctypes.c_uint)
    shown = library.xpp_osd_publish_on_frame_shown
    shown.argtypes = (ctypes.c_uint, ctypes.c_uint)

    mode = 3
    sequence = 41
    lcd_generation = observe(mode, 1)
    copied(mode, sequence, 1, lcd_generation)
    assert _record(library, "xpp_osd_publish_copied_output_record") == 1
    commit(mode, 1)
    assert _record(library, "xpp_osd_publish_committed_sequence_record") == sequence
    assert _record(library, "xpp_osd_publish_committed_output_record") == 1
    shown(mode, 1)
    assert _record(library, "xpp_osd_publish_acknowledged_record") == sequence
    assert _record(library, "xpp_osd_publish_acknowledged_output_record") == 1

    evf_generation = observe(mode, 0)
    assert _record(library, "xpp_osd_publish_current_output_record") == 0
    assert _record(library, "xpp_osd_publish_acknowledged_record") == 0
    assert _record(library, "xpp_osd_publish_acknowledged_output_record") == UNKNOWN
    assert _record(library, "xpp_osd_publish_pass_sequence_record") == 0
    assert _record(library, "xpp_osd_publish_committed_sequence_record") == 0

    # The staged Focal sequence is unchanged; it needs a fresh copy and both
    # output boundaries before this output can acknowledge it.
    copied(mode, sequence, 0, evf_generation)
    commit(mode, 0)
    assert _record(library, "xpp_osd_publish_committed_sequence_record") == sequence
    assert _record(library, "xpp_osd_publish_committed_output_record") == 0
    shown(mode, 0)
    assert _record(library, "xpp_osd_publish_acknowledged_record") == sequence
    assert _record(library, "xpp_osd_publish_acknowledged_output_record") == 0

    # A switch after copy invalidates that pending pass before commit can claim
    # it appeared on the newly selected output.
    generation = observe(mode, 1)
    copied(mode, sequence + 1, 1, generation)
    commit(mode, 0)
    assert _record(library, "xpp_osd_publish_acknowledged_record") == 0
    assert _record(library, "xpp_osd_publish_committed_sequence_record") == 0
    counts = (ctypes.c_uint * 3).in_dll(library, "xpp_osd_publish_ack_counts_record")
    assert list(counts) == [2, 1, 2]

    # Unsupported modes pass through without changing the output records.
    before = _record(library, "xpp_osd_publish_current_output_record")
    assert observe(4, 0) == UNKNOWN
    commit(4, 0)
    shown(4, 0)
    assert _record(library, "xpp_osd_publish_current_output_record") == before
