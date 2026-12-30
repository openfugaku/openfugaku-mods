"""Host test of tone-steps/xpp/values.c (no firmware calls): half-step words, neighbours and the blend."""
import ctypes, subprocess, tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent


def build():
    out = Path(tempfile.mkdtemp()) / "values.so"
    subprocess.run(["cc", "-shared", "-fPIC", "-O2", "-I", str(HERE.parent), str(HERE.parent / "values.c"), "-o", str(out)],
                   check=True)
    return ctypes.CDLL(str(out))


def test_values():
    lib = build()
    # half units: -2..+4 stock range
    assert [lib.tone_steps_valid(h) for h in (-5, -4, 8, 9)] == [0, 1, 1, 0]
    # toward zero: +0.5 -> 0, -0.5 -> 0, +1.5 -> +1, -1.5 -> -1, +3.5 -> +3
    assert [lib.tone_steps_under_value(h) for h in (1, -1, 3, -3, 7)] == [0, 0, 1, -1, 3]
    assert [lib.tone_steps_value_of_key(k) for k in range(7)] == [4, 3, 2, 1, 0, -1, -2]
    assert lib.tone_steps_value_of_key(7) == 0 and lib.tone_steps_value_of_key(0x7ffffffe) == 0
    # whole values have no word; every half step one, riding on the key toward zero, blending with the other
    for h in range(-4, 9):
        w = lib.tone_steps_word(h)
        if h % 2 == 0:
            assert w == 0, h
            continue
        under, other = 4 - int(h / 2), lib.tone_steps_word_other(w)
        assert w and lib.tone_steps_word_half(w) == h and lib.tone_steps_word_under(w) == under, h
        assert other == under - (1 if h > 0 else -1) and 0 <= other <= 6, h   # the other neighbor, inside 0..6
        assert lib.tone_steps_current_of(w, under) == h                      # stock still holds the value under it
        assert lib.tone_steps_current_of(w, under - 1 if under else 1) == 2 * (4 - (under - 1 if under else 1))
    assert lib.tone_steps_word(-5) == 0 and lib.tone_steps_word(9) == 0
    assert lib.tone_steps_current_of(0, 3) == 2 and lib.tone_steps_current_of(0, 6) == -4
    # +0.5: keys 4 (0) and 3 (+1); -0.5: 4 and 5; +1.5: 3 and 2; -1.5: 5 and 6; +3.5: 1 and 0
    for h, pair in ((1, (4, 3)), (-1, (4, 5)), (3, (3, 2)), (-3, (5, 6)), (7, (1, 0))):
        w = lib.tone_steps_word(h)
        assert (lib.tone_steps_word_under(w), lib.tone_steps_word_other(w)) == pair, h
    # blend: mean rounded half up, Q9 u16 range
    A = (ctypes.c_ushort * 4)(0x200, 0x201, 0xffff, 0)
    B = (ctypes.c_ushort * 4)(0x300, 0x200, 0xffff, 1)
    lib.tone_steps_blend(A, B, 4)
    assert list(A) == [0x280, 0x201, 0xffff, 1]


if __name__ == "__main__":
    test_values()
    print("ok")
