"""Focused A32 ABI checks of the authored transport thunks, using a Ninja probe."""
from pathlib import Path
import pytest
from toolchains import arm_gnu
import struct
from decomp.tools import mod, mod_ninja_compile, mod_ninja_link
from decomp.mods.lib.tests.arm_routine import ArmRoutine, BASE, STACK, RETURN

ROOT = Path(__file__).resolve().parents[6]
XPP = ROOT / 'decomp/mods/lib/lens-link/xpp'
stock = ['lens_compat_capture_site', 'lens_compat_body_zero_site',
         'lens_compat_body_ones_site', 'lens_compat_poll_site',
         'lens_compat_reply_site', 'lens_compat_completion_site',
         'lens_link_status_submit_site', 'lens_link_status_submit_result_site',
         'lens_link_event9_cleanup_site', 'lens_link_reset_service_site',
         'lens_link_event10_cleanup_site', 'lens_link_startup_submit_site',
         'lens_link_startup_submit_result_site', 'lens_link_startup_complete_site',
         'lens_compat_link_state', 'lens_compat_lens_state',
         'lens_link_poll_gate_pass', 'lens_link_preparation_callback_continue',
         'lens_link_status_poll_skip', 'lens_link_service_state',
         'lens_focus_unavailable', 'lens_compat_legacy_update_site',
         'exposure_metering_aperture_minimum_site', 'exposure_metering_aperture_maximum_site']
callees = ['FM_LensLinkXpp_capture', 'FM_LensLinkXpp_startup',
           'FM_LensLink_shouldPoll', 'FM_LensLinkXpp_submit',
           'FM_LensLinkXpp_startupCallback', 'FM_LensLinkXpp_startupSubmitResult',
           'FM_LensLinkXpp_submitResult', 'FM_LensLinkXpp_reply',
           'FM_LensLinkXpp_complete', 'FM_LensLinkXpp_reset', 'FM_ExposureXpp_apertureBound']
assigned = {name: BASE + 0x8000 + i * 0x100 for i, name in enumerate(stock)}
assigned.update({name: BASE + 0xb000 + i * 4 for i, name in enumerate(callees)})
script = f'''SECTIONS {{
 . = {BASE:#x};
 .text : {{ KEEP(*(.text .text.*)) }}
 .rodata : {{ *(.rodata .rodata.*) }}
 . = {BASE + 0x8000:#x};
 .data : {{ BYTE(0); . += 0x4000; }}
 /DISCARD/ : {{ *(.x70mod.hooks .x70mod.strings .ARM.exidx* .ARM.extab*) }}
}}'''
@pytest.fixture(scope='module')
def artifact(tmp_path_factory):
    work = tmp_path_factory.mktemp('lens-link-thunks')
    work.mkdir(parents=True, exist_ok=True)
    source = work / 'hooks_probe.c'
    exposure = ROOT / "decomp/mods/lib/exposure/xpp/arch/arm32/aperture_hooks.S"
    source.write_text(
        f'#include "{XPP / "arch/arm32/hooks.S"}"\n'
        f'#include "{exposure}"\n')
    linker_script = work / 'hooks.ld'
    linker_script.write_text(script)
    toolchain = arm_gnu.bin_directory(ROOT)
    if toolchain is None:
        pytest.skip('Pinned Arm GNU 13.2.Rel1 is not installed')
    obj = mod_ninja_compile.build_object(mod_ninja_compile.ObjectEdge(
        compiler=toolchain / 'arm-none-eabi-gcc', source=source,
        flags=('-x', 'assembler-with-cpp', '-mcpu=cortex-a7', '-marm',
               '-I' + str(ROOT / 'decomp/mods/include')),
        inputs=(XPP / 'arch/arm32/hooks.S', exposure, ROOT / 'decomp/mods/include/x70mod.h')), root=work)
    linked = mod_ninja_link.build(mod_ninja_link.LinkEdge(
        linker=toolchain / 'arm-none-eabi-ld', script=linker_script,
        objects=(obj,), symbols=assigned), root=work)
    elf = mod.read_elf(linked.elf.read_bytes())
    code, _ = mod.region_image(elf, BASE, 0x10000)
    symbols = {name: s['value'] for name, s in elf['symbols'].items()}

    return code, symbols

class Case(ArmRoutine):
    def assertIsNone(self, value, message=None): assert value is None, message
    def assertTrue(self, value): assert value


def check(artifact, entry, continuation, *, results=None, expected=None, args=None, inputs=None, flags=None):
    code, symbols = artifact
    c = Case()
    c.code, c.symbols = code, symbols
    c.setUp()
    initial = {f'r{i}': 0x12340000 + i * 0x100 for i in range(13)}
    initial.update(r11=0x700100)
    initial.update(inputs or {})
    try:
        for name in callees + ['lens_focus_unavailable']:
            def stub(ctx, name=name):
                for register in ('r1', 'r2', 'r3', 'r12'):
                    ctx.set_reg(register, 0x87654320 + int(register[1:]))
                ctx.set_reg('cpsr', (ctx.reg('cpsr') & 0x0fffffff) | 0x50000000)
                value = (results or {}).get(name, 0)
                if isinstance(value, tuple):
                    ctx.set_reg('r1', value[1])
                    return value[0]
                return value
            c.h.stub(symbols[name], stub)
        stop = symbols[continuation[0]] + continuation[1] if continuation else None
        if stop is not None:
            c.h.stop_at(stop)
        r = c.h.call(symbols[entry], args or (), registers=initial,
                     cpsr=0xa80000d3, max_instructions=400, inject_interrupts=False)
        assert r['failure'] is None, (entry, r)
        if stop is not None:
            assert not r['returned'] and r['registers']['pc'] == stop, (entry, r)
        else:
            assert r['returned'], (entry, r)
        expected = dict(expected or {})
        for i in range(13):
            name = f'r{i}'
            assert r['registers'][name] == expected.get(name, initial[name]), (entry, name, r['registers'])
        assert r['registers']['sp'] == expected.get('sp', STACK), (entry, r['registers'])
        if 'lr' in expected:
            assert r['registers']['lr'] == expected['lr'], (entry, r['registers'])
        if flags is not None:
            assert r['registers']['cpsr'] & 0xf8000000 == flags, (entry, r['registers'])
        return c.h.read(initial['r11'] - 0x34, 4)
    finally:
        c.tearDown()


def test_thunk_abi(artifact):

    code, symbols = artifact
    n = 0
    def run(*args, **kw):
        nonlocal n
        result = check(artifact, *args, **kw)
        n += 1
        return result

    run('FM_LensLinkXpp_captureEntry', ('lens_compat_capture_site', 8),
        expected={'sp': STACK - 36, 'r11': STACK - 4}, flags=0xa8000000)
    for name, site, value in [('bodyZero', 'lens_compat_body_zero_site', 0),
                               ('bodyOnes', 'lens_compat_body_ones_site', 0xffffffff)]:
        stored = run(f'FM_LensLinkXpp_{name}Entry', (site, 8),
                     results={'FM_LensLinkXpp_startup': 0x701000},
                     expected={'r3': value}, flags=0xa8000000)
        assert struct.unpack('<I', stored)[0] == 0x701000
    for enabled in (0, 1):
        run('FM_LensLinkXpp_pollEntry',
            ('lens_link_poll_gate_pass', 0) if enabled else ('lens_compat_poll_site', 8),
            results={'FM_LensLink_shouldPoll': enabled},
            expected={'r3': symbols['lens_compat_link_state']}, flags=0xa8000000)
    for sent in (0, 1):
        expected = {'r0': 17, 'r3': symbols['lens_compat_link_state'],
                    'lr': symbols['lens_link_status_submit_site'] + 4} if sent else {}
        run('FM_LensLinkXpp_submitEntry',
            ('lens_link_status_submit_site', 12) if sent else ('lens_link_status_poll_skip', 0),
            results={'FM_LensLinkXpp_submit': (17, sent)}, expected=expected, flags=0xa8000000)
    for prefix, site in [('submit', 'lens_link_status_submit_result_site'),
                         ('startupSubmit', 'lens_link_startup_submit_result_site')]:
        for result in (0, 1):
            run(f'FM_LensLinkXpp_{prefix}ResultEntry', (site, 24 if result == 0 else 8),
                inputs={'r0': result}, flags=0x68000000 if result == 0 else 0x28000000)
    run('FM_LensLinkXpp_startupSubmitEntry', ('lens_link_startup_submit_site', 8),
        results={'FM_LensLinkXpp_startupCallback': 0x701000},
        expected={'r1': 0x701000, 'sp': STACK - 16, 'r11': STACK - 4}, flags=0xa8000000)
    run('FM_LensLinkXpp_event10CleanupEntry', ('lens_link_event10_cleanup_site', 8),
        expected={'r4': symbols['lens_compat_link_state']}, flags=0xa8000000)
    run('FM_LensLinkXpp_serviceResetEntry', ('lens_link_reset_service_site', 8),
        expected={'r3': symbols['lens_link_service_state']}, flags=0xa8000000)
    run('FM_LensLinkXpp_event9CleanupEntry', ('lens_link_event9_cleanup_site', 8),
        expected={'r4': symbols['lens_compat_link_state']}, flags=0xa8000000)
    for complete in (0, 1):
        run('FM_LensLinkXpp_completionEntry',
            ('lens_link_preparation_callback_continue', 0) if complete else ('lens_compat_completion_site', 8),
            results={'lens_focus_unavailable': 0, 'FM_LensLinkXpp_complete': complete},
            inputs={'r5': 0},
            expected=({'r0': 1, 'r1': 0x87654321, 'r2': 0, 'r3': symbols['lens_compat_lens_state'],
                       'lr': symbols['lens_compat_completion_site'] + 4} if complete else
                      {'r0': 0, 'r1': 0x87654321, 'r2': 0x87654322, 'r3': 0x87654323,
                       'lr': symbols['lens_compat_completion_site'] + 4}),
            flags=0x68000000)
    assert n == 17


def test_exposure_thunk_abi(artifact):
    for entry, site in (('FM_ExposureXpp_minimumEntry', 'exposure_metering_aperture_minimum_site'),
                        ('FM_ExposureXpp_maximumEntry', 'exposure_metering_aperture_maximum_site')):
        for value in (0, 7, 30):
            check(artifact, entry, None,
                  results={'FM_ExposureXpp_apertureBound': value},
                  expected={'r0': value, 'lr': RETURN}, flags=0xa8000000)
        check(artifact, entry, (site, 8),
              results={'FM_ExposureXpp_apertureBound': 0xffffffff},
              expected={'sp': STACK - 24, 'r11': STACK - 4}, flags=0xa8000000)
    for value in (0, 7):
        check(artifact, 'FM_ExposureXpp_legacyEntry', None,
              results={'FM_ExposureXpp_apertureBound': value},
              expected={'r0': 0, 'lr': RETURN}, flags=0xa8000000)
    check(artifact, 'FM_ExposureXpp_legacyEntry', ('lens_compat_legacy_update_site', 8),
          results={'FM_ExposureXpp_apertureBound': 0xffffffff},
          expected={'sp': STACK - 16, 'r11': STACK - 4}, flags=0xa8000000)
