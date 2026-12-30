"""FM_STACK_TASK has the stack budget check hold a task's entry to the stack it is started on."""
from pathlib import Path
import subprocess

import pytest

from decomp.tools import mod, mod_stack_budget
from decomp.tools.ninja_action import STACK_USAGE, stack_report

CC = Path(mod.build.CC)
INCLUDE = Path(__file__).resolve().parents[1] / "include"
SOURCE = r'''
#include "fm_stack_budget.h"
extern void sink(char *);
#define STACK_BYTES 4096
__attribute__((noinline)) static unsigned int measure(void) { char table[TABLE]; sink(table); return (unsigned int)table[0]; }
static void entry(void *argument) { char b[64]; (void)argument; b[0] = (char)measure(); sink(b); }
FM_STACK_TASK(NAME, STACK_BYTES);
void (*const started)(void *) = entry;
'''

pytestmark = pytest.mark.skipif(not CC.is_file(), reason="needs the ARM32 mod compiler")


def check(tmp_path, table, name="entry"):
    source = tmp_path / "task.c"
    source.write_text(SOURCE.replace("NAME", name))   # the macro takes the name as written
    obj = tmp_path / "task.o"
    subprocess.run([CC, "-O1", "-marm", "-march=armv7-a", "-ffunction-sections", STACK_USAGE, f"-I{INCLUDE}",
                    f"-DTABLE={table}", "-c", source, "-o", obj], check=True)
    frames = mod_stack_budget.read_stack_usage(stack_report(obj).read_text())
    return mod_stack_budget.check([("test", obj, stack_report(obj))]), frames


def test_a_task_within_its_stack_is_reported_with_its_path(tmp_path):
    report, frames = check(tmp_path, 512)
    [row] = report["roots"]
    assert (row["kind"], row["function"], row["path"]) == ("task", "entry", ["entry", "measure"])
    assert row["bytes"] == frames["entry"][0] + frames["measure"][0]
    assert row["budget"] == 4096 - mod_stack_budget.TASK_STOCK_RESERVE
    assert not report["failures"]


def test_a_frame_that_leaves_no_room_for_stock_fails(tmp_path):
    # A 3 KiB table in one callee, as a struct laid out on the stack to measure it: FOCUS STACKING's task, 2026-12-23.
    report, _ = check(tmp_path, 3328)
    [row] = report["failures"]
    assert row["function"] == "entry" and row["bytes"] > row["budget"]
    with pytest.raises(mod_stack_budget.StackBudgetError, match="task root entry"):
        mod_stack_budget.write_report(tmp_path / "report.json", report)


def test_a_declaration_for_a_function_the_source_lacks_is_refused(tmp_path):
    with pytest.raises(mod_stack_budget.StackBudgetError, match="names missing"):
        check(tmp_path, 512, name="missing")


def retained_check(tmp_path, kept):
    """A static entry declared ahead of its definition, in a link that kept `kept` of the object's sections."""
    source = tmp_path / "static.c"
    source.write_text(r'''
#include "fm_stack_budget.h"
extern void sink(char *);
FM_STACK_TASK(body, 4096);
static void body(void *argument) { char b[64]; (void)argument; sink(b); }
void (*const started)(void *) = body;
void other(void) { char b[32]; sink(b); }
''')
    obj = tmp_path / "static.o"
    subprocess.run([CC, "-O1", "-marm", "-march=armv7-a", "-ffunction-sections", STACK_USAGE, f"-I{INCLUDE}",
                    "-c", source, "-o", obj], check=True)
    retained = {(str(obj), section) for section in kept}
    return mod_stack_budget.check([("test", str(obj), stack_report(obj))], retained=retained)


def test_a_static_entry_declared_before_its_definition_is_a_root(tmp_path):
    # lib/net-platform's nuttx_task_body, 2026-12-25.
    report = retained_check(tmp_path, {".text.body", ".text.other"})
    assert [(row["kind"], row["function"]) for row in report["roots"]] == [("task", "body")]


def test_an_entry_the_link_discarded_is_not_a_root(tmp_path):
    """A link that keeps nothing that starts the task has no such task: lib/net-platform's link fixture."""
    report = retained_check(tmp_path, {".text.other"})
    assert report["roots"] == [] and report["failures"] == []


def test_a_missing_entry_is_refused_even_when_the_link_discards_sections(tmp_path):
    source = tmp_path / "task.c"
    source.write_text(SOURCE.replace("NAME", "missing"))
    obj = tmp_path / "task.o"
    subprocess.run([CC, "-O1", "-marm", "-march=armv7-a", "-ffunction-sections", STACK_USAGE, f"-I{INCLUDE}",
                    "-DTABLE=64", "-c", source, "-o", obj], check=True)
    with pytest.raises(mod_stack_budget.StackBudgetError, match="names missing"):
        mod_stack_budget.check([("test", str(obj), stack_report(obj))], retained=set())
