"""Host test of tone-curve/xpp/values.c (no firmware calls): stock keys <-> values and the row texts."""
import ctypes, subprocess, tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent


def build():
    out = Path(tempfile.mkdtemp()) / "values.so"
    subprocess.run(["cc", "-shared", "-fPIC", "-O2", "-I", str(HERE.parent), str(HERE.parent / "values.c"), "-o", str(out)],
                   check=True)
    return ctypes.CDLL(str(out))


def text(fn, *args):
    buf = ctypes.create_string_buffer(16)
    fn(buf, *args)
    return buf.value.decode()


def test_values():
    lib = build()
    # stock keys 0..6 = +4 .. -2 (setp_conv_tables[0x1ef]/[0x1f0], column 3 in tenths)
    assert [lib.tone_curve_value_of_key(k) for k in range(7)] == [4, 3, 2, 1, 0, -1, -2]
    assert lib.tone_curve_value_of_key(7) == 0 and lib.tone_curve_value_of_key(0xffffffff) == 0
    assert [lib.tone_curve_key_of_value(v) for v in range(-3, 6)] == [6, 6, 5, 4, 3, 2, 1, 0, 0]
    # half-step keys (XPP_TONE_CURVE_HALF_KEYS, X-S10 3.11): row indexes 0..12 = +4 .. -2 by 0.5, in half units
    assert [lib.tone_curve_half_of_key(k) for k in range(13)] == list(range(8, -5, -1))
    assert lib.tone_curve_half_of_key(13) == 0 and lib.tone_curve_half_of_key(0xffffffff) == 0
    assert [lib.tone_curve_key_of_half(h) for h in (-6, -4, -1, 0, 3, 8, 10)] == [12, 12, 9, 8, 5, 0, 0]
    # the screen's range (XPP_TONE_CURVE_MIN/MAX, default -2..+2): UP stops at +2; a stock +3/+4 (Q menu)
    # stays on UP and steps down on DOWN; DOWN stops at -2
    assert lib.tone_curve_step(0, 1) == 1 and lib.tone_curve_step(1, 1) == 2 and lib.tone_curve_step(2, 1) == 2
    assert lib.tone_curve_step(-2, -1) == -2 and lib.tone_curve_step(-1, -1) == -2
    assert lib.tone_curve_step(4, 1) == 4 and lib.tone_curve_step(3, 1) == 3
    assert lib.tone_curve_step(4, -1) == 3 and lib.tone_curve_step(3, -1) == 2
    assert text(lib.tone_curve_summary_text, 1, -1) == "H+1 S-1"
    assert text(lib.tone_curve_summary_text, 0, 4) == "H0 S+4"
    assert text(lib.tone_curve_popup_text, 0, 4, 0) == "HIGHLIGHT <+4>"
    assert text(lib.tone_curve_popup_text, 1, -2, 1) == "SHADOW -2"
    for v in range(-2, 5):          # every label fits lib/menu's 15 characters
        for item in (0, 1):
            assert len(text(lib.tone_curve_popup_text, item, v, 0)) <= 15
    # the full screen: +2 at the scale top, -2 at its bottom, 0 in the middle, one tick per step, clamped
    assert lib.tone_curve_tick_y(2) == 110 and lib.tone_curve_tick_y(-2) == 418 and lib.tone_curve_tick_y(0) == 264
    assert [lib.tone_curve_tick_y(v) for v in range(-2, 3)] == sorted((lib.tone_curve_tick_y(v) for v in range(-2, 3)), reverse=True)
    assert lib.tone_curve_tick_y(4) == 110 and lib.tone_curve_tick_y(9) == 110 and lib.tone_curve_tick_y(-9) == 418
    assert lib.tone_curve_column_centre(0) == 160 and lib.tone_curve_column_centre(1) == 480
    assert lib.tone_curve_scale_x(720, 480) == 540 and lib.tone_curve_scale_y(480, 354) == 354
    assert [text(lib.tone_curve_value_text, v) for v in (-2, 0, 4)] == ["-2", "0", "+4"]
    # half units (with tone-steps): a step is 0.5, the same -2..+2 screen range, stock -2..+4 kept
    assert lib.tone_curve_step_units(0, 1, 2) == 1 and lib.tone_curve_step_units(3, 1, 2) == 4
    assert lib.tone_curve_step_units(4, 1, 2) == 4 and lib.tone_curve_step_units(-4, -1, 2) == -4
    assert lib.tone_curve_step_units(8, 1, 2) == 8 and lib.tone_curve_step_units(8, -1, 2) == 7
    assert lib.tone_curve_step_units(7, 1, 2) == 7          # a recipe's +3.5 stays on UP
    def units(fn, *args):
        buf = ctypes.create_string_buffer(16)
        fn(buf, *args)
        return buf.value.decode()
    assert units(lib.tone_curve_summary_text_units, 3, -1, 2) == "H+1.5 S-0.5"
    assert units(lib.tone_curve_summary_text_units, 2, 0, 2) == "H+1 S0"
    assert units(lib.tone_curve_summary_text_units, 7, -3, 2) == "H+3.5 S-1.5"
    assert [units(lib.tone_curve_value_text_units, v, 2) for v in (-3, -1, 0, 1, 8)] == ["-1.5", "-0.5", "0", "+0.5", "+4"]
    for v in range(-4, 9):          # every label still fits 15 characters
        for item in (0, 1):
            assert len(units(lib.tone_curve_popup_text_units, item, v, 0, 2)) <= 15, (item, v)
    assert units(lib.tone_curve_popup_text_units, 0, 3, 0, 2) == "HIGHLIGHT<+1.5>"
    # a half step's marker sits half way between two ticks
    assert lib.tone_curve_tick_y_units(2, 2) == lib.tone_curve_tick_y(1) and lib.tone_curve_tick_y_units(4, 2) == 110
    assert lib.tone_curve_tick_y_units(1, 2) == (lib.tone_curve_tick_y(0) + lib.tone_curve_tick_y(1)) // 2


if __name__ == "__main__":
    test_values()
    print("ok")
