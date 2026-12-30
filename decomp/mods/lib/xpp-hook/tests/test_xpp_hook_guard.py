"""Native contract tests for the byte-guarded XPP entry hooks.

These synthetic ARM calls run on FujiMod's bare Cortex-A7 machine. The
inactive guard executes only the displaced native PUSH and its byte check;
the direct-stock call is the comparison reference. No firmware image runs.
"""
import json
from pathlib import Path
import shlex
import struct
import sys

import pytest

TESTS = str(Path(__file__).resolve().parent)
from decomp.mods.lib.xpp_hook.tests import test_xpp_hook as base

FIRMWARE = base.FIRMWARE
REGION, STOCK, CALLER_RETURN, STACK = base.REGION, base.STOCK, base.CALLER_RETURN, base.STACK
EXPECTED = 0xe92d4830             # push {r4, r5, fp, lr}
STOCK_CODE = (EXPECTED,
              0xe59d4010,         # ldr r4, [sp, #16]: first stack argument
              0xe0800001,         # add r0, r0, r1
              0xe0800002,         # add r0, r0, r2
              0xe0800003,         # add r0, r0, r3
              0xe0800004,         # add r0, r0, r4
              0xe8bd8830)         # pop {r4, r5, fp, pc}
LONG_STOCK = base.LONG_STOCK
LONG_STOCK_CODE = (EXPECTED,
                   0xe28d4010,     # add r4, sp, #16: address of first stack argument
                   0xe5944000,     # ldr r4, [r4]
                   0xe0800001,
                   0xe0800002,
                   0xe0800003,
                   0xe0800004,
                   0xe8bd8830)
HANDLER = r'''
#include "fm_hook.h"
typedef unsigned int sum5(unsigned int, unsigned int, unsigned int,
                          unsigned int, unsigned int);
volatile unsigned char guard_mode;
volatile unsigned int handler_entries;
volatile unsigned int owned_value;
volatile unsigned int seen_return;
volatile unsigned int seen_stack_argument;
FM_HOOK_ENTRY_ARGS_WHEN_BYTE(stock_sum, sum_hook, guard_mode, 3);
int sum_hook(unsigned int *args)
{
    ++handler_entries;
    owned_value += 1;
    seen_return = args[-1];
    seen_stack_argument = args[4];
    switch (args[0]) {
    case 1: args[0] = 1000 + args[4]; return 1;
    case 2: args[1] = 50; return 0;
    case 3: args[0] = 2 * FM_ENTRY_ARGS_STOCK(sum_hook, sum5)(10, args[1], args[2], args[3], args[4]); return 1;
    case 4: args[0] = ((sum5 *)(unsigned int)stock_sum)(2, args[1], args[2], args[3], args[4]) + 1; return 1;
    default: return 0;
    }
}
'''


@pytest.fixture(scope='module', params=('short', 'long', 'automatic-long'))
def linked_guard(request, tmp_path_factory):
    from decomp.tools import mod, mod_ninja_compile, mod_ninja_link
    from decomp.tools.ninja_graph import write_if_changed

    kind = request.param
    work = tmp_path_factory.mktemp('xpp-hook-guard-' + kind)
    if kind == 'short':
        stock_address, stock_code = STOCK, STOCK_CODE
        source = HANDLER
        macro = 'FM_HOOK_ENTRY_ARGS_WHEN_BYTE'
        definitions = (f'-DFM_STOCK_WORD_stock_sum={EXPECTED:#010x}',)
    else:
        stock_address, stock_code = LONG_STOCK, LONG_STOCK_CODE
        source = HANDLER
        if kind == 'long':
            source = source.replace('FM_HOOK_ENTRY_ARGS_WHEN_BYTE', 'FM_ARM32_LONG_ENTRY_ARGS_WHEN_BYTE')
        source = source.replace(
            '((sum5 *)(unsigned int)stock_sum)(2,',
            '({ sum5 *volatile far_ = (sum5 *)(unsigned int)stock_sum; far_; })(2,')
        macro = 'FM_ARM32_LONG_ENTRY_ARGS_WHEN_BYTE' if kind == 'long' else 'FM_HOOK_ENTRY_ARGS_WHEN_BYTE'
        definitions = (f'-DFM_STOCK_WORD_stock_sum={EXPECTED:#010x}',
                       f'-DFM_STOCK_WORD_NEXT_stock_sum={LONG_STOCK_CODE[1]:#010x}')
        if kind == 'automatic-long':
            definitions += ('-DXPP_LONG_BRANCHES=1',)
    assert macro in source
    source_path = work / 'hook.c'
    source_path.write_text(source)
    _cpu, tools, _ = base._toolchain()
    flags = (*shlex.split(_cpu.flags), *shlex.split(base.mod_sd_card_a7.COMPILE),
             '-I', str(base.registry.ROOT / 'decomp/mods/include'),
             '-I', str(base.INCLUDE), *definitions)
    obj = mod_ninja_compile.build_object(
        mod_ninja_compile.ObjectEdge(tools.cc, source_path, flags), root=work / 'object')
    script = work / 'mods.ld'
    write_if_changed(script, mod_xpp_linker_script(REGION))
    linked = mod_ninja_link.build(
        mod_ninja_link.LinkEdge(tools.ld, script, (obj,), symbols={'stock_sum': stock_address},
                                  flags=('--gc-sections', '--emit-relocs', '--no-undefined',
                                         '--orphan-handling=error')),
        root=work / 'link')
    data = linked.elf.read_bytes()
    assert base.mod_sd_card_a7.linker_stubs(data) == []
    elf = mod.read_elf(data)
    sections, symbols = elf['sections'], elf['symbols']
    region = bytearray(symbols['__x70mod_region_end']['value'] - REGION)
    for name in ('.text', '.rodata', '.data', '.bss'):
        if name in sections:
            section = sections[name]
            start = section['address'] - REGION
            region[start:start + section['size']] = bytes(section['size']) if section['nobits'] else section['data']
    hooks = sections['.x70mod.hooks']
    strings = sections.get('.x70mod.strings', dict(address=0, data=b''))
    records = mod.parse_records((hooks['address'], hooks['data']),
                                (strings['address'], strings['data']))
    stock = struct.pack(f'<{len(stock_code)}I', *stock_code)
    words = mod.plan_words(records, [],
                           lambda at: struct.unpack_from('<I', stock, at - stock_address)[0], hex)
    text = sections['.text']
    expected_words = 1 if kind == 'short' else 2
    assert len(words) == expected_words, words
    if kind != 'short':
        first, second = words
        assert abs(second['new'] - stock_address) > 32 << 20
        assert (first['address'], first['old'], first['new'], first['kind']) == \
            (stock_address, stock_code[0], 0xe51ff004, 'long-branch')
        assert (second['address'], second['old'], second['kind']) == \
            (stock_address + 4, stock_code[1], 'word')
        assert text['address'] <= second['new'] < text['address'] + text['size']
    return dict(region=bytes(region), stock=stock, stock_address=stock_address,
                words=words, symbols=symbols,
                text=(text['address'], text['address'] + text['size']))


def mod_xpp_linker_script(region):
    from decomp.tools import mod_xpp
    return mod_xpp.linker_script(region, 0x10000)


def _run(linked, *, guard_value=None, r0=0, cpsr=0xd3):
    from decomp.mods.lib.xpp_hook.tests.guarded_call import Machine

    machine = Machine()
    stock_address = linked['stock_address']
    machine.write(stock_address, linked['stock'])
    machine.write(REGION, linked['region'])
    if guard_value is not None:
        for word in linked['words']:
            machine.write(word['address'], struct.pack('<I', word['new']))
    stack_fill = bytes((0xa7,)) * 0x1000
    machine.write(STACK - len(stack_fill), stack_fill)
    machine.write(STACK, struct.pack('<I', 5))
    symbols = linked['symbols']
    if guard_value is not None:
        machine.write(symbols['guard_mode']['value'], bytes((guard_value,)))
        machine.write(symbols['owned_value']['value'], struct.pack('<I', 0x7351cafe))

    for n in range(13):
        machine.reg_write(f'r{n}', 0x1000 + n)
    for n, value in enumerate((r0, 2, 3, 4)):
        machine.reg_write(f'r{n}', value)
    machine.reg_write('cpsr', cpsr)
    machine.reg_write('sp', STACK)
    machine.reg_write('lr', CALLER_RETURN)
    machine.reg_write('pc', stock_address)

    stock_span = (stock_address, stock_address + len(linked['stock']))
    data_span = (linked['text'][1], REGION + len(linked['region']))
    guard = machine.call([stock_span, linked['text']], [data_span, (STACK - 0x1000, STACK)],
                         CALLER_RETURN, store_limit=4096)
    assert guard['returned'] and not guard['failure'], guard
    registers_out = {f'r{n}': machine.reg_read(f'r{n}') for n in range(13)}
    registers_out.update({name: machine.reg_read(name) for name in ('lr', 'sp', 'pc', 'cpsr')})
    memory = dict(
        handler_entries=struct.unpack('<I', machine.read(symbols['handler_entries']['value'], 4))[0],
        owned_value=struct.unpack('<I', machine.read(symbols['owned_value']['value'], 4))[0],
        seen_return=struct.unpack('<I', machine.read(symbols['seen_return']['value'], 4))[0],
        seen_stack_argument=struct.unpack('<I', machine.read(symbols['seen_stack_argument']['value'], 4))[0],
        frame=machine.read(STACK - 16, 16),
        below_frame=machine.read(STACK - 0x1000, 0x1000 - 16),
    )
    return dict(registers=registers_out, memory=memory, guard=guard)


@pytest.mark.parametrize('mode,flags', [
    (0, 0x000000d3), (1, 0x400000d3), (2, 0x800000d3),
    (4, 0xc00000d3), (5, 0x200000d3), (6, 0x600000d3),
    (7, 0xa00000d3), (8, 0xe00000d3), (9, 0x100000d3),
    (10, 0x500000d3), (11, 0x900000d3), (12, 0xd00000d3),
    (255, 0xf80000d3),  # unknown byte plus all NZCV/Q flags set
])
def test_inactive_guard_matches_direct_stock_without_handler_or_extra_stack_stores(
        linked_guard, mode, flags):
    direct = _run(linked_guard, r0=0, cpsr=flags)
    guarded = _run(linked_guard, guard_value=mode, r0=0, cpsr=flags)
    assert guarded['registers'] == direct['registers'], (mode, guarded['registers'], direct['registers'])
    assert guarded['memory']['handler_entries'] == 0
    assert guarded['memory']['owned_value'] == 0x7351cafe
    assert guarded['memory']['seen_return'] == 0
    assert guarded['memory']['seen_stack_argument'] == 0
    assert guarded['memory']['frame'] == direct['memory']['frame']
    assert guarded['memory']['below_frame'] == bytes((0xa7,)) * (0x1000 - 16)
    # Only the original native 16-byte prologue may store on the stack.
    stores = guarded['guard'].get('stores')
    assert stores is not None, guarded['guard']
    stack_stores = [entry for entry in stores
                    if entry[2] < STACK and entry[2] + entry[3] > STACK - 0x1000]
    assert stack_stores, guarded['guard']
    assert all(entry[2] >= STACK - 16 and entry[2] + entry[3] <= STACK
               for entry in stack_stores), stack_stores


@pytest.mark.parametrize('r0,result,entries,seen_return', [
    (0, 14, 1, CALLER_RETURN),                 # pass through to the stock body
    (1, 1005, 1, CALLER_RETURN),               # answer using the stack argument
    (2, 64, 1, CALLER_RETURN),                 # alter r1, then continue stock
    (3, 48, 1, CALLER_RETURN),                 # wrap the unhooked stock thunk
    (4, 65, 2, CALLER_RETURN),                 # re-enter the guarded entry normally
])
def test_active_rec_retains_the_generic_entry_contract(linked_guard, r0, result, entries,
                                                       seen_return):
    call = _run(linked_guard, guard_value=3, r0=r0)
    assert call['registers']['r0'] == result
    assert call['registers']['sp'] == STACK
    assert call['registers']['pc'] == CALLER_RETURN
    assert all(call['registers'][f'r{n}'] == 0x1000 + n for n in range(4, 12))
    assert call['memory']['handler_entries'] == entries
    assert call['memory']['owned_value'] == 0x7351cafe + entries
    if r0 == 4:
        assert linked_guard['text'][0] <= call['memory']['seen_return'] < linked_guard['text'][1]
    else:
        assert call['memory']['seen_return'] == seen_return
    assert call['memory']['seen_stack_argument'] == 5


@pytest.mark.parametrize('word', [
    0xe92d4810,       # no r5
    0xe92d4820,       # no r4
    0xe92d0830,       # no lr
    0xe92d4031,       # r0 precedes r4/r5 in the saved frame
])
def test_guard_rejects_push_without_r4_r5_and_lr(tmp_path, word):
    source = (f'#include "fm_hook.h"\nvolatile unsigned char guard_mode;\n'
              'FM_HOOK_ENTRY_ARGS_WHEN_BYTE(stock_sum, h, guard_mode, 3);\n'
              'int h(unsigned int *a) { return 0; }\n')
    result = base._compile(tmp_path, source, '-fsyntax-only',
                            f'-DFM_STOCK_WORD_stock_sum={word:#010x}')
    assert result.returncode != 0
    assert 'PUSH must save r4/r5 first and LR' in result.stderr


@pytest.mark.parametrize('value', [-1, 256])
def test_guard_rejects_value_outside_unsigned_byte(tmp_path, value):
    source = (f'#include "fm_hook.h"\nvolatile unsigned char guard_mode;\n'
              f'FM_HOOK_ENTRY_ARGS_WHEN_BYTE(stock_sum, h, guard_mode, {value});\n'
              'int h(unsigned int *a) { return 0; }\n')
    result = base._compile(tmp_path, source, '-fsyntax-only',
                            f'-DFM_STOCK_WORD_stock_sum={EXPECTED:#010x}')
    assert result.returncode != 0
    assert 'guard value must fit a byte' in result.stderr
