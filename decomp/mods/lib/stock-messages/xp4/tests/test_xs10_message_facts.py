"""The X-S10 3.11 facts lib/stock-messages/xp4 stands on, against the firmware image: the one call hooked, what it calls,
and that the kernel's get with a timeout is the same get with a sleep. """
import json
from pathlib import Path
import struct

import pytest

MODS = Path(__file__).resolve().parents[4]
TARGET = json.loads((MODS / 'targets/xs10-311.json').read_text())
SYMBOLS = {name: int(value, 16) for name, value in TARGET['symbols'].items() if value.startswith('0x')}
SEND, GET_BODY, SETPARAM_SEND = SYMBOLS['service_queue_send'], 0x00052fc8, 0x02197ef8
UI_TASK, RECORDER = 1, 7


@pytest.fixture(scope='module')
def words():
    from decomp.tools import mod_port
    try:
        stocks = mod_port.load_target('xs10-311')[1]
    except (FileNotFoundError, KeyError, ValueError) as error:      # firmware not materialized
        pytest.skip(str(error))

    def read(address, count=1):
        for stock in stocks:
            if stock['base'] <= address < stock['base'] + len(stock['data']):
                return struct.unpack_from(f'<{count}I', stock['data'], address - stock['base'])
        raise AssertionError(f'{address:#x} is in no stock unit')
    return read


def calls(words, start, count):
    """{address: destination} of the bl instructions among `count` words."""
    found = {}
    for index, word in enumerate(words(start, count)):
        if word >> 24 == 0xeb:
            offset = (word & 0xffffff) - ((word & 0x800000) << 1)
            found[start + 4 * index] = start + 4 * index + 8 + 4 * offset
    return found


def test_the_hooked_call_is_the_sends_only_get_from_a_task(words):
    send = calls(words, SEND, 100)
    assert [site for site, to in send.items() if to == SYMBOLS['message_block_get']] == [SYMBOLS['message_block_get_call']]
    # mvneq r4, #0x3d after cmn r4, #0x32: an empty pool, -50, is the send's -0x3e.
    assert words(SYMBOLS['message_block_get_call'] + 0x10, 2) == (0xe3740032, 0x03e0403d)


def test_both_gets_are_one_routine_and_only_one_sleeps(words):
    at_once, timed = SYMBOLS['message_block_get'], SYMBOLS['message_block_get_timed']
    once = [site for site, to in calls(words, at_once, 38).items() if to == GET_BODY]
    sleeps = [site for site, to in calls(words, timed, 44).items() if to == GET_BODY]
    assert len(once) == len(sleeps) == 1
    assert 0xe3a02000 in words(once[0] - 12, 3)             # mov r2, #0: no sleep
    assert words(sleeps[0] - 12, 3)[0] == 0xe1a02006        # mov r2, r6: the caller's milliseconds


def test_the_pair_is_the_ui_and_the_recorder(words):
    assert [int(value, 16) for value in TARGET['stock_message_waits']] == [UI_TASK, RECORDER]
    # The UI's rec_setparam request: mov r0, #7, stored as the message's destination and still r0 at the send.
    request = calls(words, SETPARAM_SEND, 35)
    assert SYMBOLS['dispatch_current_task'] in request.values()
    assert SEND in request.values()
    code = words(SETPARAM_SEND, 35)
    at = code.index(0xe3a00007)
    following = next(SETPARAM_SEND + 4 * (at + n) for n, word in enumerate(code[at:]) if word >> 24 == 0xeb)
    assert request[following] == SEND


def test_the_pools_are_a_table_by_mailbox_number(words):
    # movw and movt r3, the table; sub r2, r8 (the mailbox), #1; ldr r5, [r3, r2, lsl #2]; cmp r5, #0
    table = SYMBOLS['message_block_pools']
    movw, movt = words(GET_BODY + 0x20, 2)
    assert (movw >> 20, movt >> 20) == (0xe30, 0xe34) and {movw >> 12 & 15, movt >> 12 & 15} == {3}
    assert [half >> 4 & 0xf000 | half & 0xfff for half in (movw, movt)] == [table & 0xffff, table >> 16]
    assert words(GET_BODY + 0x28, 3) == (0xe2482001, 0xe7935102, 0xe3550000)
