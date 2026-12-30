"""FM_STACK_RECURSION lets the stack budget check count a guarded recursion's frames."""
from pathlib import Path
import subprocess

import pytest

from decomp.tools import mod, mod_stack_budget
from decomp.tools.ninja_action import STACK_USAGE, stack_report

CC = Path(mod.build.CC)
INCLUDE = Path(__file__).resolve().parents[1] / "include"
SOURCE = r'''
#include "fm_stack_budget.h"
typedef struct { void (*run)(void); void *counters; const char *name; unsigned int phase; } FM_Work;
extern void sink(char *);
#define DEPTH 6
static int walk(int depth) { char b[40]; b[0] = (char)depth; sink(b); return depth < DEPTH ? walk(depth + 1) * 3 + b[0] : 0; }
DECLARE
static void run(void) { (void)walk(0); }
static const FM_Work work __attribute__((section("fm_work"), used)) = { run, 0, "run", 1 };
'''

pytestmark = pytest.mark.skipif(not CC.is_file(), reason="needs the ARM32 mod compiler")


def analyze(tmp_path, declare):
    source = tmp_path / "walk.c"
    source.write_text(SOURCE.replace("DECLARE", declare))
    obj = tmp_path / "walk.o"
    subprocess.run([CC, "-O1", "-marm", "-march=armv7-a", "-ffunction-sections", STACK_USAGE,
                    f"-I{INCLUDE}", "-c", source, "-o", obj], check=True)
    frames = mod_stack_budget.read_stack_usage(stack_report(obj).read_text())
    [row] = mod_stack_budget.check([("lib-test", obj, stack_report(obj))])["roots"]
    return row, frames


def test_a_declared_recursion_counts_its_frame_depth_times(tmp_path):
    row, frames = analyze(tmp_path, "FM_STACK_RECURSION(walk, DEPTH + 1);")
    assert "unbounded" not in row
    assert row["bytes"] == frames["run"][0] + 7 * frames["walk"][0]


def test_an_undeclared_recursion_has_no_bound(tmp_path):
    row, _ = analyze(tmp_path, "")
    assert row["unbounded"] == "recursion through walk"
