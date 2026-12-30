"""The stack check reads a link map for the sections the link kept; an entry it misreads as discarded is skipped."""
from pathlib import Path
import subprocess

import pytest

from decomp.tools import mod, mod_ninja_steps, mod_stack_budget
from decomp.tools.ninja_action import STACK_USAGE, stack_report

CC, LD = Path(mod.build.CC), Path(mod.build.LD)
INCLUDE = Path(__file__).resolve().parents[1] / "include"
# The task entry is the first function of the first object, so the link places it first in .text.
SOURCE = r'''
#include "fm_stack_budget.h"
extern void sink(char *);
FM_STACK_TASK(network_job_entry, 4096);
static void network_job_entry(void *argument) { char b[TABLE]; (void)argument; sink(b); }
void (*const started)(void *) = network_job_entry;
void unused(void) { char b[32]; sink(b); }
'''
SINK = "void sink(char *bytes) { bytes[0] = 0; }\n"

pytestmark = pytest.mark.skipif(not CC.is_file() or not LD.is_file(), reason="needs the ARM32 mod toolchain")


def compiled(tmp_path, name, text, *flags):
    source = tmp_path / f"{name}.c"
    source.write_text(text)
    obj = tmp_path / f"{name}.o"
    subprocess.run([CC, "-O1", "-marm", "-march=armv7-a", "-ffunction-sections", "-fdata-sections", STACK_USAGE,
                    f"-I{INCLUDE}", *flags, "-c", source, "-o", obj], check=True)
    return obj


def linked(tmp_path, table):
    obj, sink = compiled(tmp_path, "task", SOURCE, f"-DTABLE={table}"), compiled(tmp_path, "sink", SINK)
    link_map = tmp_path / "task.map"
    subprocess.run([LD, "--gc-sections", "-Ttext=0x10000", "-e", "started", "--undefined=started",
                    f"-Map={link_map}", "-o", tmp_path / "task.elf", obj, sink], check=True)
    return obj, sink, link_map


def test_the_first_input_after_a_script_pattern_counts_as_kept(tmp_path):
    # GNU ld prints the script's pattern, such as *(.text .text.*), on the line before the first input it placed.
    # Reading that pattern as an object name dropped the input, and with it a task entry placed first.
    obj, sink, link_map = linked(tmp_path, 64)
    text = link_map.read_text()
    # The entry is the first input of .text, and its name is long enough that ld puts the address on the next line.
    assert text.index(" .text.network_job_entry\n") < text.index(" .text.sink")
    kept = mod_ninja_steps.retained_sections(link_map)
    assert {(str(obj), ".text.network_job_entry"), (str(sink), ".text.sink")} <= kept
    assert (str(obj), ".text.unused") not in kept


def test_a_task_entry_placed_first_in_its_section_is_still_checked(tmp_path):
    obj, sink, link_map = linked(tmp_path, 3328)
    report = mod_stack_budget.check([("test", str(path), stack_report(path)) for path in (obj, sink)],
                                    retained=mod_ninja_steps.retained_sections(link_map))
    assert [row["function"] for row in report["failures"]] == ["network_job_entry"]
