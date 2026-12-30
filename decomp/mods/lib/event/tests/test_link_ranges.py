"""The event ranges retain subscribers in object order under section GC."""
from pathlib import Path
import subprocess
import sys

import pytest

from elftools.elf.elffile import ELFFile

ROOT = Path(__file__).resolve().parents[5]
from decomp.tools import mod
from decomp.tools import mod_aarch64
from decomp.tools import mod_sd_card_a7, mod_xpp


@pytest.mark.parametrize("backend", ["arm32", "aarch64", "xpp"])
@pytest.mark.parametrize("event", ["FM_Test", "FM_BootSettings", "FM_BootScreenOn", "FM_BootBackground"])
def test_event_ranges_keep_link_order(tmp_path, backend, event):
    libraries = [{"meta": {"events": ["FM_Test"]}}] if event == "FM_Test" else []
    if backend == "arm32":
        cc, ld, flags = mod.build.CC, mod.build.LD, ["-marm"]
    elif backend == "aarch64":
        cc, ld = mod_aarch64.toolchain(mod)
        flags = list(mod_aarch64.COMPILE_FLAGS)
    else:
        _, toolchain, _ = mod_sd_card_a7.toolchain_modules()
        tools = toolchain.resolve("arm-gnu-13.2-armv7a", ROOT, None)
        cc, ld, flags = tools.cc, tools.ld, ["-marm", "-mcpu=cortex-a7"]
    sources = [
        f'extern const unsigned __start_fm_ev_{event}[], __stop_fm_ev_{event}[];\n'
        f'unsigned count(void) {{ return __stop_fm_ev_{event} - __start_fm_ev_{event}; }}\n'
        f'__attribute__((section("fm_ev_{event}"), used)) const unsigned first = 11;\n',
        f'__attribute__((section("fm_ev_{event}"), used)) const unsigned second = 22;\n',
    ]
    objects = []
    for index, source in enumerate(sources):
        path = tmp_path / f'{index}.c'
        obj = path.with_suffix('.o')
        path.write_text(source)
        subprocess.run([str(cc), *flags, '-ffunction-sections', '-fdata-sections',
                        '-fno-asynchronous-unwind-tables', '-fno-unwind-tables',
                        '-c', str(path), '-o', str(obj)], check=True)
        objects.append(obj)
    script = tmp_path / 'link.ld'
    ranges = mod.event_ranges([library['meta'] for library in libraries])
    if backend == 'xpp':
        script.write_text(mod_xpp.linker_script(0x10000, 0x10000, ranges=ranges))
    else:
        rodata = (mod_aarch64.event_rodata(mod, libraries) if backend == 'aarch64'
                  else '.rodata : { ' + ranges + ' *(.rodata*) }')
        script.write_text('ENTRY(count)\nSECTIONS { . = 0x10000; .text : { *(.text*) } '
                          + rodata + ' /DISCARD/ : { *(.comment .ARM.attributes .eh_frame*) } }\n')
    output = tmp_path / 'linked.elf'
    runner = ['--defsym=xpp_settings_late_start=0x10000'] if backend == 'xpp' else []
    subprocess.run([str(ld), '--gc-sections', *runner, '-T', str(script), '-o', str(output),
                    *map(str, objects)], check=True)
    with output.open('rb') as stream:
        elf = ELFFile(stream)
        symbols = {symbol.name: symbol['st_value'] for symbol in elf.get_section_by_name('.symtab').iter_symbols()}
        rodata = elf.get_section_by_name('.rodata')
        start = symbols[f'__start_fm_ev_{event}'] - rodata['sh_addr']
        stop = symbols[f'__stop_fm_ev_{event}'] - rodata['sh_addr']
        assert rodata.data()[start:stop] == b'\x0b\0\0\0\x16\0\0\0'
        assert symbols['__start_fm_work'] == symbols['__stop_fm_work']
