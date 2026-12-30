"""af_math_zone_group against a second implementation."""
import random
import shutil
import subprocess
from pathlib import Path

import pytest

HERE = Path(__file__).resolve().parent


def expected(points, tolerance, need):
    """The first run of `need` neighbours, from the largest, within the tolerance; every point as close joins it."""
    need = max(1, need)
    order = sorted(points, reverse=True)
    for first in range(len(order) - need + 1):
        if order[first] - order[first + need - 1] <= tolerance:
            group = [p for p in order[first:] if order[first] - p <= tolerance]
            total = sum(group) * 10
            tenths = abs(total) // len(group)
            mean = tenths // 10 + (tenths % 10 > 4)
            return f"1 {mean if total >= 0 else -mean}"
    return "0 0"


def test_zone_group(tmp_path):
    compiler = shutil.which("cc")
    if not compiler:
        pytest.skip("needs a host C compiler")
    program = tmp_path / "zone_group"
    subprocess.run([compiler, "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror", f"-I{HERE.parent / 'include'}", "-o",
                    program, HERE / "zone_group_driver.c", HERE.parent / "zone_group.c"], check=True)
    rng = random.Random(1)
    cases = [([5], 0, 0), ([5], 0, 2), ([10, 0], 9, 2), ([10, 0], 10, 2), ([-32768, 32767], 70, 1), ([7] * 50, 0, 50)]
    for _ in range(20000):
        center, spread = rng.randint(-900, 900), rng.choice([4, 20, 80, 300])
        points = [int(rng.gauss(center, spread)) for _ in range(rng.randint(1, 50))]
        cases.append((points, rng.randint(0, 120), rng.randint(0, 20)))
    text = "".join(f"{len(p)} {t} {n} {' '.join(map(str, p))}\n" for p, t, n in cases)
    got = subprocess.run([program], input=text, capture_output=True, text=True, check=True).stdout.splitlines()
    assert got == [expected(*case) for case in cases]
