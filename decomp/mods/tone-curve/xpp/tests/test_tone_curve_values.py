"""Host test of tone-curve/xpp/values.c (no firmware calls): stock keys <-> values and the row texts.

The X-T20 2.11 stock range is -2..+4 (setp_conv_tables[0x1ed]/[0x1ee], column 3 in tenths); the
popup's step range is the whole stock range (xt20-211.h XPP_TONE_CURVE_MIN/MAX)."""
import ctypes
import os
import re
import subprocess
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
TARGET_HEADER = HERE.parents[2] / "targets" / "xt20-211.h"


def target_switches():
    """The target header's popup range, so the host build is the card's build."""
    text = TARGET_HEADER.read_text()
    found = dict(re.findall(r"^#define (XPP_TONE_CURVE_(?:MIN|MAX)) \(?(-?\d+)\)?", text, re.M))
    assert set(found) == {"XPP_TONE_CURVE_MIN", "XPP_TONE_CURVE_MAX"}, found
    return [f"-D{name}={value}" for name, value in sorted(found.items())]


def build():
    out = Path(tempfile.mkdtemp()) / "values.so"
    cc = os.environ.get("CC") or "cc"
    subprocess.run([cc, "-shared", "-fPIC", "-O2", *target_switches(),
                    "-I", str(HERE.parent), str(HERE.parent / "values.c"), "-o", str(out)], check=True)
    return ctypes.CDLL(str(out))


def text(fn, *args):
    buf = ctypes.create_string_buffer(16)
    fn(buf, *args)
    return buf.value.decode()


def test_values():
    lib = build()
    # stock keys 0..6 = +4 .. -2 (setp_conv_tables[0x1ed]/[0x1ee], column 3 in tenths)
    assert [lib.tone_curve_value_of_key(k) for k in range(7)] == [4, 3, 2, 1, 0, -1, -2]
    assert lib.tone_curve_value_of_key(7) == 0 and lib.tone_curve_value_of_key(0xffffffff) == 0
    assert [lib.tone_curve_key_of_value(v) for v in range(-3, 6)] == [6, 6, 5, 4, 3, 2, 1, 0, 0]
    # the popup's range is the stock range: the ends stop, no step leaves -2..+4
    assert [lib.tone_curve_step(v, 1) for v in range(-2, 5)] == [-1, 0, 1, 2, 3, 4, 4]
    assert [lib.tone_curve_step(v, -1) for v in range(-2, 5)] == [-2, -2, -1, 0, 1, 2, 3]
    assert text(lib.tone_curve_summary_text, 1, -1) == "H+1 S-1"
    assert text(lib.tone_curve_summary_text, 0, 4) == "H0 S+4"
    assert text(lib.tone_curve_summary_text, -2, 0) == "H-2 S0"
    assert text(lib.tone_curve_popup_text, 0, 4, 0) == "HIGHLIGHT <+4>"
    assert text(lib.tone_curve_popup_text, 1, -2, 1) == "SHADOW -2"
    for v in range(-2, 5):          # every label fits lib/menu's 15 characters
        for item in (0, 1):
            assert len(text(lib.tone_curve_popup_text, item, v, 0)) <= 15
    # half units (with tone-steps): a step is 0.5, the same -2..+4 range
    assert lib.tone_curve_step_units(0, 1, 2) == 1 and lib.tone_curve_step_units(3, 1, 2) == 4
    assert lib.tone_curve_step_units(4, 1, 2) == 5 and lib.tone_curve_step_units(-4, -1, 2) == -4
    assert lib.tone_curve_step_units(8, 1, 2) == 8 and lib.tone_curve_step_units(8, -1, 2) == 7
    assert lib.tone_curve_step_units(7, 1, 2) == 8          # +3.5 steps up to +4
    assert text(lib.tone_curve_summary_text_units, 3, -1, 2) == "H+1.5 S-0.5"
    assert text(lib.tone_curve_summary_text_units, 2, 0, 2) == "H+1 S0"
    assert text(lib.tone_curve_summary_text_units, 7, -3, 2) == "H+3.5 S-1.5"
    for v in range(-4, 9):          # every label still fits 15 characters
        for item in (0, 1):
            assert len(text(lib.tone_curve_popup_text_units, item, v, 0, 2)) <= 15, (item, v)
    assert text(lib.tone_curve_popup_text_units, 0, 3, 0, 2) == "HIGHLIGHT<+1.5>"


if __name__ == "__main__":
    test_values()
    print("ok")
