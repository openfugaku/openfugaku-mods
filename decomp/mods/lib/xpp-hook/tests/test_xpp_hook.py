"""fm_hook.h: the entry thunk's calling contract, its displaced-instruction check and the builder's
branch-stub refusal.

The behaviour cases link the real macro with the X-Processor Pro builder's linker script and record
planner, then run a small stand-in stock function on FujiMod's bare Cortex-A7 machine (MMU off,
no firmware). Firmware hook sites are covered by the aspect-ratio X-T20 tests."""
import json
from pathlib import Path
import re
import shlex
import struct
import subprocess

import pytest

from tools import firmware_registry as registry
from tools.sd_boot import xpp_mods
from decomp.tools import mod_sd_card_a7, mod_xpp
FIRMWARE = 'xt20-211'
INCLUDE = registry.ROOT / 'decomp/mods/include'
REGION, STOCK, CALLER_RETURN, STACK = 0x2b70000, 0x2a00000, 0x3f00000, 0x3e00000
# Stand-in stock function: r0 + r1 + r2 + r3 + first stack argument.
STOCK_CODE = (0xe92d4010,   # push {r4, lr}
              0xe59d4008,   # ldr r4, [sp, #8]
              0xe0800001,   # add r0, r0, r1
              0xe0800002,   # add r0, r0, r2
              0xe0800003,   # add r0, r0, r3
              0xe0800004,   # add r0, r0, r4
              0xe8bd8010)   # pop {r4, pc}
HANDLER = r'''
#include "fm_hook.h"
typedef unsigned int sum5(unsigned int, unsigned int, unsigned int, unsigned int, unsigned int);
unsigned int seen_return;
FM_HOOK_ENTRY_ARGS(stock_sum, sum_hook);
int sum_hook(unsigned int *args)
{
    seen_return = args[-1];
    switch (args[0]) {
    case 1: args[0] = 1000 + args[4]; return 1;
    case 2: args[1] = 50; return 0;
    case 3: args[0] = 2 * FM_ENTRY_ARGS_STOCK(sum_hook, sum5)(10, args[1], args[2], args[3], args[4]); return 1;
    case 4: args[0] = ((sum5 *)(unsigned int)stock_sum)(2, args[1], args[2], args[3], args[4]) + 1; return 1;
    default: return 0;
    }
}
'''


# The same function with a second displaced word, 42 MB below the region (beyond a branch).
LONG_STOCK = 0x100000
LONG_STOCK_CODE = (0xe92d4010,   # push {r4, lr}
                   0xe28d4008,   # add r4, sp, #8: the first stack argument's address
                   0xe5944000,   # ldr r4, [r4]
                   0xe0800001,   # add r0, r0, r1
                   0xe0800002,   # add r0, r0, r2
                   0xe0800003,   # add r0, r0, r3
                   0xe0800004,   # add r0, r0, r4
                   0xe8bd8010)   # pop {r4, pc}
# A direct call (bl) from the region to a function 42 MB away would need a linker veneer, which the
# builder refuses; the handler calls it through a pointer.
LONG_HANDLER = HANDLER.replace('FM_HOOK_ENTRY_ARGS', 'FM_ARM32_LONG_ENTRY_ARGS').replace(
    '((sum5 *)(unsigned int)stock_sum)(2,', '({ sum5 *volatile far_ = (sum5 *)(unsigned int)stock_sum; far_; })(2,')


def _toolchain():
    try:
        build_cpu, build_toolchain, mod = mod_sd_card_a7.toolchain_modules()
        cpu = mod_xpp.mod_cpu(build_cpu, registry.load(FIRMWARE))
        tools = build_toolchain.resolve(cpu.toolchain, registry.ROOT, None)
        build_toolchain.verify_host_tools(cpu.toolchain, registry.ROOT, tools.root)
    except (OSError, KeyError, ValueError) as error:
        pytest.skip(str(error))
    return cpu, tools, mod


def _compile(tmp_path, source, *extra, source_name='hook.c'):
    cpu, tools, _ = _toolchain()
    path = tmp_path / source_name
    path.write_text(source)
    return subprocess.run([str(tools.cc), *mod_sd_card_a7.compile_flags(cpu),
                           '-I', str(registry.ROOT / 'decomp/mods/include'), '-I', str(INCLUDE),
                           *extra, str(path)], cwd=tmp_path, capture_output=True, text=True)


def _compile_object(tmp_path, source, name='hook.o', source_name='hook.c'):
    result = _compile(tmp_path, source, '-c', '-o', str(tmp_path / name),
                      '-DFM_STOCK_WORD_stock_sum=0xe92d4800', source_name=source_name)
    assert result.returncode == 0, result.stderr
    return mod_sd_card_a7.hook_object_info(tmp_path / name)


def _writer_calls(*objects):
    target = {'persistent_writers': {
        'stock_sum': {'address': 0x2000, 'ranges': ['settings_bank']},
    }}
    return xpp_mods.writer_calls(target, mod_sd_card_a7.writer_imports(objects), set())


HOOK_ONLY = r'''#include "fm_hook.h"
FM_HOOK_ENTRY_ARGS(stock_sum, sum_hook, 0xe92d4800);
int sum_hook(unsigned int *args) { (void)args; return 0; }
'''


OBSERVER_ONLY = r'''#include "fm_hook.h"
unsigned int seen_return;
void sum_observer(unsigned int r0, unsigned int r1, unsigned int r2, unsigned int r3)
{
    seen_return = r0 | (r1 << 8) | (r2 << 16) | (r3 << 24);
}
FM_HOOK_ENTRY_ARGS_OBSERVER(stock_sum, sum_observer, 0xe92d4010);
'''


def test_observer_only_target_is_not_a_writer_call(tmp_path):
    info = _compile_object(tmp_path, OBSERVER_ONLY)

    assert 'stock_sum' in info['undefined']
    assert 'stock_sum' not in info['active_imports']
    assert _writer_calls(info) == []


def test_mutable_entry_hook_is_a_writer_call_even_without_a_stock_wrapper(tmp_path):
    source = HOOK_ONLY.replace(
        'int sum_hook(unsigned int *args) { (void)args; return 0; }',
        'int sum_hook(unsigned int *args) { args[0] += 1; return 0; }')
    info = _compile_object(tmp_path, source)

    assert 'stock_sum' in info['active_imports']
    assert _writer_calls(info)


def test_xpp_stock_wrapper_keeps_the_stock_writer_reference(tmp_path):
    source = HOOK_ONLY.replace(
        'int sum_hook(unsigned int *args) { (void)args; return 0; }',
        'typedef unsigned int stock_fn(void);\n'
        'int sum_hook(unsigned int *args)\n'
        '{ (void)args; return FM_ENTRY_ARGS_STOCK(sum_hook, stock_fn)(); }')
    info = _compile_object(tmp_path, source)

    assert 'stock_sum' in info['active_imports']
    assert _writer_calls(info) == [dict(name='stock_sum', address='0x2000',
                                         ranges=['settings_bank'], undeclared=['settings_bank'])]


def test_stock_writer_address_taken_by_mod_code_remains_a_reference(tmp_path):
    source = OBSERVER_ONLY + 'void * volatile stock_address = (void *)stock_sum;\n'
    info = _compile_object(tmp_path, source)

    assert 'stock_sum' in info['active_imports']
    assert _writer_calls(info)


def test_cross_object_stock_stub_use_keeps_the_writer_reference(tmp_path):
    hook = _compile_object(tmp_path, HOOK_ONLY)
    consumer = _compile_object(
        tmp_path,
        'extern void sum_hook_stock(void);\n'
        'void call_stock_stub(void) { sum_hook_stock(); }',
        name='consumer.o', source_name='consumer.c')

    assert 'sum_hook_stock' in consumer['undefined']
    assert _writer_calls(hook, consumer)


def test_observer_replacement_field_reference_remains_a_writer_call(tmp_path):
    source = r'''#include "fm_hook.h"
FM_HOOK_ENTRY_ARGS_OBSERVER(other_function, stock_sum, 0xe92d4010);
'''
    info = _compile_object(tmp_path, source)

    assert 'stock_sum' in info['active_imports']
    assert _writer_calls(info)


@pytest.fixture(scope='module')
def linked_observer(tmp_path_factory):
    """Region bytes for the observation-only thunk and stand-in stock function."""
    return _link(tmp_path_factory.mktemp('xpp-observer'), OBSERVER_ONLY, STOCK_CODE, STOCK)


def _link(work, source, stock_code, stock_at, *defines):
    """Region bytes, .text span, symbols and planned hook words of `source`, hooking a stand-in
    stock function of `stock_code` at `stock_at`."""
    cpu, tools, mod = _toolchain()
    result = _compile(work, source, '-c', '-o', str(work / 'hook.o'), *defines)
    assert result.returncode == 0, result.stderr
    (work / 'mods.ld').write_text(mod_xpp.linker_script(REGION, 0x10000))
    subprocess.run([str(tools.ld), '-T', 'mods.ld', '--gc-sections', '--no-undefined', '--orphan-handling=error',
                    f'--defsym=stock_sum={stock_at:#x}', '-o', 'hook.elf', 'hook.o'],
                   cwd=work, check=True, capture_output=True)
    data = (work / 'hook.elf').read_bytes()
    assert mod_sd_card_a7.linker_stubs(data) == []
    elf = mod.read_elf(data)
    sections = elf['sections']
    region = bytearray(elf['symbols']['__x70mod_region_end']['value'] - REGION)
    for name in ('.text', '.rodata', '.data', '.bss'):
        if name in sections:
            section = sections[name]
            start = section['address'] - REGION
            region[start:start + section['size']] = bytes(section['size']) if section['nobits'] else section['data']
    hooks = sections['.x70mod.hooks']
    strings = sections.get('.x70mod.strings', dict(address=0, data=b''))
    records = mod.parse_records((hooks['address'], hooks['data']), (strings['address'], strings['data']))
    stock = struct.pack(f'<{len(stock_code)}I', *stock_code)
    words = mod.plan_words(records, [], lambda at: struct.unpack_from('<I', stock, at - stock_at)[0], hex)
    text = sections['.text']
    return dict(region=bytes(region), stock=stock, stock_at=stock_at, words=words, symbols=elf['symbols'],
                text=(text['address'], text['address'] + text['size']))


@pytest.fixture(scope='module')
def linked(tmp_path_factory):
    return _link(tmp_path_factory.mktemp('xpp-hook'), HANDLER, STOCK_CODE, STOCK, '-DFM_STOCK_WORD_stock_sum=0xe92d4010')


@pytest.fixture(scope='module')
def linked_long(tmp_path_factory):
    """The same stand-in function 42 MB below the region, hooked through a long branch."""
    return _link(tmp_path_factory.mktemp('xpp-long-hook'), LONG_HANDLER, LONG_STOCK_CODE, LONG_STOCK,
                 '-DFM_STOCK_WORD_stock_sum=0xe92d4010', '-DFM_STOCK_WORD_NEXT_stock_sum=0xe28d4008')


def _call(linked, r0, stack_argument=5):
    from decomp.mods.lib.xpp_hook.tests.guarded_call import Machine
    stock_at = linked['stock_at']
    machine = Machine()
    machine.write(stock_at, linked['stock'])
    machine.write(REGION, linked['region'])
    for word in linked['words']:
        machine.write(word['address'], struct.pack('<I', word['new']))
    machine.write(STACK, struct.pack('<I', stack_argument))
    for n in range(13):
        machine.reg_write(f'r{n}', 0x1000 + n)
    for n, value in enumerate((r0, 2, 3, 4)):
        machine.reg_write(f'r{n}', value)
    machine.reg_write('cpsr', 0xd3)
    machine.reg_write('sp', STACK)
    machine.reg_write('lr', CALLER_RETURN)
    machine.reg_write('pc', stock_at)
    stock_span = (stock_at, stock_at + len(linked['stock']))
    data_span = (linked['text'][1], REGION + len(linked['region']))
    guard = machine.call([stock_span, linked['text']], [data_span, (STACK - 0x1000, STACK)],
                         CALLER_RETURN, store_limit=4096)
    assert guard['returned'] and not guard['failure'], guard
    names = ('r0', 'r1', 'r2', 'r3', *(f'r{n}' for n in range(4, 12)), 'sp')
    seen = struct.unpack('<I', machine.read(linked['symbols']['seen_return']['value'], 4))[0]
    return {name: machine.reg_read(name) for name in names}, seen


@pytest.mark.parametrize('r0, result', [
    (0, 0 + 2 + 3 + 4 + 5),         # handler returns 0: the stock function runs unchanged
    (1, 1000 + 5),                  # handler answers; args[4] is the first stack argument
    (2, 2 + 50 + 3 + 4 + 5),        # handler changes r1, then the stock function runs
    (3, 2 * (10 + 2 + 3 + 4 + 5)),  # handler wraps FM_ENTRY_ARGS_STOCK, which bypasses the hook
    (4, 2 + 50 + 3 + 4 + 5 + 1),    # handler re-enters the hooked function through the hook
])
@pytest.mark.parametrize('hook', ['linked', 'linked_long'])
def test_thunk_contract(request, hook, r0, result):
    linked = request.getfixturevalue(hook)
    registers, seen = _call(linked, r0)
    assert registers['r0'] == result
    assert registers['sp'] == STACK
    assert all(registers[f'r{n}'] == 0x1000 + n for n in range(4, 12))
    if r0 != 4:
        assert seen == CALLER_RETURN    # args[-1] is the caller's return address
    else:
        assert linked['text'][0] <= seen < linked['text'][1]   # the inner call came from the handler


def test_observer_preserves_registers_stack_arguments_and_stock_result(linked_observer):
    registers, observed = _call(linked_observer, 1, stack_argument=5)

    assert registers['r0'] == 1 + 2 + 3 + 4 + 5
    assert observed == 0x04030201   # callback received original r0-r3 by value
    assert tuple(registers[f'r{n}'] for n in range(1, 4)) == (2, 3, 4)
    assert registers['sp'] == STACK
    assert all(registers[f'r{n}'] == 0x1000 + n for n in range(4, 12))


def test_hook_word_branches_from_the_stock_entry_to_the_thunk(linked):
    _, _, mod = _toolchain()
    word, = linked['words']
    assert (word['address'], word['old'], word['kind'], word['name']) == (STOCK, STOCK_CODE[0], 'insn', 'sum_hook_entry')
    branch = mod.decode_branch(word['new'], STOCK)
    assert not branch['link'] and branch['cond'] == 0xe
    assert linked['text'][0] <= branch['target'] < linked['text'][1]


def test_long_hook_replaces_two_words_with_a_load_of_the_thunk_address(linked_long):
    first, second = linked_long['words']
    stock_at = linked_long['stock_at']
    assert (first['address'], first['old'], first['new'], first['kind']) == \
        (stock_at, LONG_STOCK_CODE[0], 0xe51ff004, 'long-branch')      # ldr pc, [pc, #-4]
    assert (second['address'], second['old'], second['kind']) == (stock_at + 4, LONG_STOCK_CODE[1], 'word')
    assert linked_long['text'][0] <= second['new'] < linked_long['text'][1]   # the literal: the thunk
    assert abs(second['new'] - stock_at) > 32 << 20                          # beyond a b or bl


SUPPORTED = (0xe92d4ff0, 0xe92d4870, 0xe92d4830, 0xe92d4810, 0xe92d4800, 0xe92d0bf0, 0xe92d4010,
             0xe52db004, 0xe52de004, 0xe24dd010, 0xe1a0c00d,
             0xe24d0004,   # sub r0, sp, #4
             0xe2403001,   # sub r3, r0, #1
             0xe3500d45,   # cmp r0, #0x1140
             0xe3520001,   # cmp r2, #1
             0xe3013059)   # movw r3, #0x1059
UNSUPPORTED = (0xe92dc000,   # push {lr, pc}: writes the pc
               0xe92d2010,   # push {r4, sp}
               0xe92d0000,   # stmdb sp!, {}
               0x092d4ff0,   # pusheq: conditional
               0xe59f0004,   # ldr r0, [pc, #4]: pc-relative
               0xe28f0004,   # add r0, pc, #4
               0xea000000,   # b
               0xeb000000,   # bl
               0xe52df004,   # str pc, [sp, #-4]!
               0xe52dd004,   # str sp, [sp, #-4]!
               0xe24f0004,   # sub r0, pc, #4: pc-relative
               0xe240f004,   # sub pc, r0, #4: writes the pc
               0xe35f0d45,   # cmp pc, #0x1140
               0x13500d45,   # cmpne r0, #0x1140: conditional
               0xe1500001,   # cmp r0, r1: register operand
               0xe1a0c00e,   # mov ip, lr
               0x03013059,   # movweq r3, #0x1059: conditional
               0xe301f059)   # movw pc, #0x1059: writes the pc


@pytest.mark.parametrize('word', SUPPORTED)
def test_supported_displaced_instruction_compiles(tmp_path, word):
    source = '#include "fm_hook.h"\nFM_HOOK_ENTRY_ARGS(stock_sum, h);\nint h(unsigned int *a) { return 0; }\n'
    result = _compile(tmp_path, source, '-fsyntax-only', f'-DFM_STOCK_WORD_stock_sum={word:#010x}')
    assert result.returncode == 0, result.stderr


@pytest.mark.parametrize('word', UNSUPPORTED)
def test_unsupported_displaced_instruction_fails_the_build(tmp_path, word):
    source = '#include "fm_hook.h"\nFM_HOOK_ENTRY_ARGS(stock_sum, h);\nint h(unsigned int *a) { return 0; }\n'
    result = _compile(tmp_path, source, '-fsyntax-only', f'-DFM_STOCK_WORD_stock_sum={word:#010x}')
    assert result.returncode != 0
    assert 'FM_HOOK_ENTRY_ARGS stock_sum: unsupported displaced instruction' in result.stderr


LONG_SECOND_SUPPORTED = (0xe28db004,   # add fp, sp, #4
                         0xe28db000,   # add fp, sp, #0
                         0xe2403001,   # sub r3, r0, #1
                         0xe3530d45,   # cmp r3, #0x1140
                         0xe1a04001,   # mov r4, r1
                         0xe1a0300d,   # mov r3, sp
                         0xe0833001,   # add r3, r3, r1
                         0xe52db004,   # str fp, [sp, #-4]!
                         0xe3003c00,   # movw r3, #0xc00
                         0xe340336f)   # movt r3, #0x36f: ov48b_configure_font on the X-S10
LONG_SECOND_UNSUPPORTED = (0xe28f0004,   # add r0, pc, #4
                           0xe1a0000f,   # mov r0, pc
                           0xe1a0f00e,   # mov pc, lr
                           0xe0030190,   # mul r3, r0, r1: not a data-processing word
                           0xea000000,   # b
                           0xe59d4008,   # ldr r4, [sp, #8]: a load, which may read pc-relative data
                           0xe300ff00,   # movw pc, #0xf00: writes the pc
                           0xe340f370,   # movt pc, #0x370
                           0xe0830f1f,   # add r0, r3, pc, lsl pc: shifted by a register naming pc
                           0x13a03000)   # movne r3, #0 after a first word that does not set flags


@pytest.mark.parametrize('second', LONG_SECOND_SUPPORTED)
def test_supported_second_displaced_instruction_compiles(tmp_path, second):
    source = '#include "fm_hook.h"\nFM_ARM32_LONG_ENTRY_ARGS(stock_sum, h);\nint h(unsigned int *a) { return 0; }\n'
    result = _compile(tmp_path, source, '-fsyntax-only', '-DFM_STOCK_WORD_stock_sum=0xe92d4810',
                      f'-DFM_STOCK_WORD_NEXT_stock_sum={second:#010x}')
    assert result.returncode == 0, result.stderr


def test_xt30_201_uilib_text_id_kind_pair_is_supported(tmp_path):
    """The stock uilib_text_id_kind entry: movw r3, #0x1059 then cmp r0, #0x4fe."""
    source = '#include "fm_hook.h"\nFM_ARM32_LONG_ENTRY_ARGS(stock_sum, h);\nint h(unsigned int *a) { return 0; }\n'
    result = _compile(tmp_path, source, '-fsyntax-only', '-DFM_STOCK_WORD_stock_sum=0xe3013059',
                      '-DFM_STOCK_WORD_NEXT_stock_sum=0xe35004fe')
    assert result.returncode == 0, result.stderr


@pytest.mark.parametrize('second', LONG_SECOND_UNSUPPORTED)
def test_unsupported_second_displaced_instruction_fails_the_build(tmp_path, second):
    source = '#include "fm_hook.h"\nFM_ARM32_LONG_ENTRY_ARGS(stock_sum, h);\nint h(unsigned int *a) { return 0; }\n'
    result = _compile(tmp_path, source, '-fsyntax-only', '-DFM_STOCK_WORD_stock_sum=0xe92d4810',
                      f'-DFM_STOCK_WORD_NEXT_stock_sum={second:#010x}')
    assert result.returncode != 0
    assert 'FM_ARM32_LONG_ENTRY_ARGS stock_sum: unsupported second displaced instruction' in result.stderr


def test_a_conditional_second_word_is_accepted_after_a_compare(tmp_path):
    source = '#include "fm_hook.h"\nFM_ARM32_LONG_ENTRY_ARGS(stock_sum, h);\nint h(unsigned int *a) { return 0; }\n'
    result = _compile(tmp_path, source, '-fsyntax-only', '-DFM_STOCK_WORD_stock_sum=0xe3520001',   # cmp r2, #1
                      '-DFM_STOCK_WORD_NEXT_stock_sum=0x13a03000')                                # movne r3, #0
    assert result.returncode == 0, result.stderr


def test_stock_accepts_bare_function_types_and_typedefs_before_the_hook_line(tmp_path):
    source = ('#include "fm_hook.h"\n'
              'typedef unsigned int sum2(unsigned int, unsigned int);\n'
              'void h_stock(void);\n'
              'int h(unsigned int *a)\n'
              '{\n'
              '    a[0] = FM_ENTRY_ARGS_STOCK(h, unsigned int (unsigned int, unsigned int))(a[0], a[1])\n'
              '         + FM_ENTRY_ARGS_STOCK(h, sum2)(a[0], a[1]);\n'
              '    return 1;\n'
              '}\n'
              'FM_HOOK_ENTRY_ARGS(stock_sum, h);\n')
    result = _compile(tmp_path, source, '-fsyntax-only', '-DFM_STOCK_WORD_stock_sum=0xe92d4010')
    assert result.returncode == 0, result.stderr


def _firmware():
    try:
        registry.source_path(registry.load(FIRMWARE))
        xpp_mods.base_image(FIRMWARE)
    except (OSError, KeyError, ValueError) as error:
        pytest.skip(str(error))


def _mod(tmp_path, source):
    directory = tmp_path / 'mod'
    directory.mkdir()
    (directory / 'mod.json').write_text(json.dumps(dict(name='xpp-hook-refusal', targets=[FIRMWARE],
                                                        include=[str(INCLUDE)], sources=['hook.c'])))
    (directory / 'hook.c').write_text(source)
    return directory


def _build(directory):
    from decomp.tools import mod_ninja_xpp

    return mod_ninja_xpp.build(mod_ninja_xpp.Request(
        (directory,), target=FIRMWARE, mode='image', region='located-0'))


def _build_diagnostics(error):
    return (error.stdout or '') + (error.stderr or '')


def test_builder_refuses_unsupported_displaced_instruction(tmp_path):
    from decomp.tools import mod_ninja_xpp
    _toolchain()
    _firmware()
    directory = _mod(tmp_path, '#include "fm_hook.h"\n'
                               'FM_HOOK_ENTRY_ARGS(menu_row_info_shown_return, h);\n'
                               'int h(unsigned int *a) { return 0; }\n')
    with pytest.raises(mod_ninja_xpp.UnitsRefused) as error:
        _build(directory)
    assert re.search('unsupported displaced instruction', str(error.value))


def test_builder_refuses_linker_branch_stubs(tmp_path):
    """An out-of-range `b symbol + 4` gets a veneer inside .text that keeps the addend."""
    _toolchain()
    _firmware()
    directory = _mod(tmp_path, '__asm__(".global far_away\\n.set far_away, 0x00100000");\n'
                               '__attribute__((naked)) void far_jump(void) { __asm__ volatile("b far_away + 4\\n"); }\n'
                               '#include "fm_hook.h"\n'
                               'FM_HOOK_ENTRY_ARGS(rec_seg7_sampled, h);\n'
                               'int h(unsigned int *a) { if (a[0] == 0x12345678) far_jump(); return 0; }\n')
    with pytest.raises(subprocess.CalledProcessError) as error:
        _build(directory)
    assert re.search(r'inserted branch stubs.*_veneer', _build_diagnostics(error.value))
