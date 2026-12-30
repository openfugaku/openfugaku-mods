"""Event and work call counters are shared storage: core 1 increments them too.

A still emits FM_CaptureFormatsQuery on core 1. EXR II's data caches are not coherent, so a cached counter leaves core 1
holding a dirty line whose write-back can overwrite what CPU0 stored beside it.
"""
from pathlib import Path
import io
import re
import subprocess

from elftools.elf.elffile import ELFFile

from decomp.tools import build

MODS = Path(__file__).resolve().parents[3]
INCLUDES = [f'-I{MODS / path}' for path in ('include', 'lib/event/include', 'lib/work/include')]
SHARED = '.x70mod.shared.'  # X70_SHARED's prefix (fm_mod_declarations.h); the mod linker places it uncached

SOURCE = '''
#include "fm_work.h"
struct Sample { int value; };
FM_EVENT(Sample, FM_EVENT_PROVIDER_STARTUP, 0, 0, 0);
FM_NOTICE_EVENT(Notice, FM_EVENT_PROVIDER_STARTUP, 0, 0, 0);
static void on_sample(const struct Sample *sample) { (void)sample; }
static void on_notice(void) {}
static void on_startup(void) {}
FM_ON(Sample, on_sample);
FM_ON_NAMED(Notice, on_notice, "label");
FM_ON(FM_BootSettings, on_startup);
FM_WORK_DEFINE(deferred, on_notice, FM_PHASE_MAIN);
'''
COUNTERS = {'fm_on_counters_Sample_on_sample', 'fm_on_counters_Notice_on_notice',
            'fm_on_counters_FM_BootSettings_on_startup', 'fm_work_counters_deferred'}


def test_every_counter_the_macros_make_is_shared_storage(tmp_path):
    source, obj = tmp_path / 'counters.c', tmp_path / 'counters.o'
    source.write_text(SOURCE)
    subprocess.run([build.CC, '-std=gnu1x', '-ffreestanding', '-O2', '-mcpu=cortex-r4f', *INCLUDES,
                    '-c', str(source), '-o', str(obj)], check=True)
    elf = ELFFile(io.BytesIO(obj.read_bytes()))
    places = {symbol.name: elf.get_section(symbol['st_shndx']).name
              for symbol in elf.get_section_by_name('.symtab').iter_symbols() if '_counters_' in symbol.name}
    assert places.keys() == COUNTERS
    assert {name: place for name, place in places.items() if not place.startswith(SHARED)} == {}


def test_only_the_macros_make_counters():
    # A counter defined by hand would choose its own storage.
    definition = re.compile(r'^\s*(?:static\s+|X70_SHARED\s+)*(?:struct\s+)?FM_EventCounters\s+(?!\*)', re.M)
    made = {}
    for path in MODS.rglob('*.[ch]'):
        if 'tests' not in path.parts and (found := definition.findall(path.read_text(errors='replace'))):
            made[path.relative_to(MODS).as_posix()] = len(found)
    assert made == {'lib/event/include/fm_event.h': 1, 'lib/work/include/fm_work.h': 1}
