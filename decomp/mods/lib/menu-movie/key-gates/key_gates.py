#!/usr/bin/env python3
"""Stock MOVIE SET-UP ascent handlers that admit only stock row keys, and the
listed key lib rows lend while BACK/LEFT is handled (key_gates.c).

X30 1.03: UI machine 75 is in state 0x11 while MOVIE SET-UP is open. Its BACK
and LEFT actions in that state (0x0101ba6c and 0x01015c10, read from the
machine's action table) test the menu report's setting against MOVIE SET-UP,
then the cursor row's key against the stock key list {0,1,3,5,4,6,7}. Only a
listed key requests the ascent (menu event 0x11) and also returns machine 75 to
state 0. Any other key (every mod row) still ascends but leaves state 0x11
(record_transition_state + 2 * 75), so the next BACK in SHOOTING MENU ascends to
the tab rail instead of closing and REC never returns to its ready state.

A gate compares the setting getter's result with MOVIE SET-UP and leaves if it
differs, then compares the key getter's result with each listed key and leaves
if none matches: every listed key takes the same path.
The getters are the 0x30-byte frame wrappers of ui_menu_collect_current_report
returning its +0xc (cursor node setting) and +0x10 (children[cursor row].key)
words; both fields are checked in the collector. A gate is an ascent when its
listed path requests menu event 0x11 and never 0x10.

The lent key is the smallest key every ascent gate lists that is no stock row's
key and that no other MOVIE SET-UP key test names (X30: 1; the other tests
name only 6). Hooks cannot reach these X30-only handlers (they are not in the
paired symbol map), so key_gates.c lends the key through the lib's own
children table for the length of the key press instead.
"""
from pathlib import Path
import struct

HERE = Path(__file__).resolve().parent
from decomp.mods.lib.menu import located_list
from decomp.mods.lib.menu_movie import menu_movie
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs, StockInputError, run_generator

COLLECTOR = 'ui_menu_collect_current_report'
# The words that mark a getter: it clears a 0x30-byte report on its stack, has the collector fill it
# and returns one field.
GETTER_HEAD = (0xe92d4800, 0xe28db004, 0xe24dd030, 0xe3a03000)
GETTER_STORES = tuple(0xe50b3000 | offset for offset in range(0x30, 0x4, -4))
GETTER_TAIL = (0xe24bd004, 0xe8bd8800)
REPORT_SETTING, REPORT_KEY = 0xc, 0x10
ASCEND, DESCEND = 0x11, 0x10
OK_PATH_WORDS = 32


def _branch(address, word, prefix):
    """Target of a b/bl whose top byte is prefix, else None."""
    if word >> 24 != prefix:
        return None
    offset = word & 0xffffff
    if offset & 0x800000:
        offset -= 0x1000000
    return (address + 8 + 4 * offset) & 0xffffffff


def _bl(address, word):
    return _branch(address, word, 0xeb)


def _cmp_r0(word):
    """Immediate of cmp r0,#imm, else None."""
    if word & 0xffff_f000 != 0xe350_0000:
        return None
    rotate, imm = (word >> 8) & 0xf, word & 0xff
    return ((imm >> (2 * rotate)) | (imm << (32 - 2 * rotate))) & 0xffffffff


def _movw_r3(word):
    if word & 0xfff0_f000 != 0xe300_3000:
        return None
    return (word >> 4) & 0xf000 | word & 0xfff


def _words(data):
    return struct.unpack_from(f'<{len(data) // 4}I', data)


def _report_getters(firmware, collector):
    """{getter address: report byte offset} of the collector's frame wrappers."""
    getters = {}
    for base, data in firmware.spans:
        words = _words(data)
        for i in range(len(words) - 20):
            if words[i:i + 4] != GETTER_HEAD or words[i + 4:i + 15] != GETTER_STORES:
                continue
            load = words[i + 17]
            if (words[i + 15] != 0xe24b0030 or _bl(base + 4 * (i + 16), words[i + 16]) != collector
                    or load & 0xffff_f000 != 0xe51b_0000 or words[i + 18:i + 20] != GETTER_TAIL):
                continue
            getters[base + 4 * i] = 0x30 - (load & 0xfff)
    return getters


def _check_collector(firmware, collector, fields):
    """The collector stores node->setting at +0xc and children[cursor row].key at +0x10."""
    cursor = firmware.symbol('menu_cursor')
    words = [firmware.word(collector + 4 * i) for i in range(64)]
    sequences = (
        (0xe593_2000 | fields['setting_id'], 0xe584_200c),          # ldr r2,[r3,#setting]; str r2,[r4,#0xc]
        (0xe593_1000 | fields['item_array'], 0xe351_0000),          # ldr r1,[r3,#children]; cmp r1,#0
        (0xe300_2000 | (cursor >> 12 & 0xf) << 16 | cursor & 0xfff,  # movw/movt r2,menu_cursor
         0xe340_2000 | (cursor >> 28 & 0xf) << 16 | cursor >> 16 & 0xfff,
         0xe592_0008, 0xe791_1180, 0xe584_1010))                   # ldr r0,[r2,#8]; ldr r1,[r1,r0,lsl#3]; str r1,[r4,#0x10]
    for sequence in sequences:
        if not any(tuple(words[i:i + len(sequence)]) == sequence for i in range(len(words))):
            raise StockInputError('Menu report collector differs from the checked setting/row-key fields')


def _exit(base, words, j):
    """(form, size) of a not-equal exit: bne L, or movne r0,#0; popne {..., pc}."""
    target = _branch(base + 4 * j, words[j], 0x1a)
    if target is not None:
        return ('b', target), 1
    if j + 1 < len(words) and words[j] == 0x13a0_0000 and words[j + 1] & 0xffff_8000 == 0x18bd_8000:
        return ('return0', words[j + 1]), 2
    return None, 0


def _requests(base, words, start):
    """Menu events and routines of mov r0,#e; mov r1,#n; bl request on a listed path."""
    events, routines = set(), set()
    for j in range(start, min(start + OK_PATH_WORDS, len(words) - 2)):
        if words[j] & 0xffff_ff00 == 0xe3a0_0000 and words[j + 1] & 0xffff_ff00 == 0xe3a0_1000:
            routine = _bl(base + 4 * (j + 2), words[j + 2])
            if routine is not None:
                events.add(words[j] & 0xff)
                routines.add(routine)
    return events, routines


def _gates(firmware, setting_getters, key_getters, setting):
    gates = []
    for base, data in firmware.spans:
        words = _words(data)
        count = len(words)
        for i in range(count - 8):
            if _bl(base + 4 * i, words[i]) not in setting_getters:
                continue
            j = i + 1
            if _movw_r3(words[j]) == setting and words[j + 1] == 0xe150_0003:
                j += 2
            elif _cmp_r0(words[j]) == setting:
                j += 1
            else:
                continue
            miss, size = _exit(base, words, j)
            if miss is None:
                continue
            j += size
            call, keys, hits = base + 4 * j, [], set()
            while j + 3 < count and _bl(base + 4 * j, words[j]) in key_getters:
                key = _cmp_r0(words[j + 1])
                if key is None:
                    break
                hit = _branch(base + 4 * (j + 2), words[j + 2], 0x0a)
                if hit is not None:
                    keys.append(key)
                    hits.add(hit)
                    j += 3
                    continue
                form, size = _exit(base, words, j + 2)
                if form == miss:
                    keys.append(key)
                    j += 2 + size
                    if len(keys) > 1 and hits == {base + 4 * j}:
                        gates.append(dict(call=call, getter=_bl(call, words[(call - base) // 4]),
                                          keys=keys, path=_requests(base, words, j)))
                break
    return gates


def _other_tests(firmware, setting_getters, key_getters, setting, gate_calls):
    """Keys compared right after any other MOVIE SET-UP setting test."""
    keys = set()
    for base, data in firmware.spans:
        words = _words(data)
        for i in range(len(words) - 8):
            if _bl(base + 4 * i, words[i]) not in setting_getters:
                continue
            j = i + 1
            if _movw_r3(words[j]) == setting and words[j + 1] == 0xe150_0003:
                j += 2
            elif _cmp_r0(words[j]) == setting:
                j += 1
            else:
                continue
            for j in range(j + 1, j + 3):
                if _bl(base + 4 * j, words[j]) in key_getters:
                    break
            else:
                continue
            if base + 4 * j in gate_calls:
                continue
            while j + 1 < len(words) and _bl(base + 4 * j, words[j]) in key_getters:
                key = _cmp_r0(words[j + 1])
                if key is None:
                    raise StockInputError('MOVIE SET-UP row key read without an immediate test')
                keys.add(key)
                j += 2
                while j < len(words) and words[j] >> 28 != 0xe:
                    j += 1
    return keys


def contract(firmware):
    rows = menu_movie.contract(firmware)['STOCK_ROWS']
    node, children = (firmware.symbol(name) for name in menu_movie.SYMBOLS[:2])
    descriptor = firmware.fact('menu_tree')['descriptor']
    stock_keys = {key for key, _ in located_list._stock_rows(
        firmware, children, descriptor)}
    if len(stock_keys) != rows:
        raise StockInputError('MOVIE SET-UP stock row keys are not unique')
    collector = firmware.symbol(COLLECTOR)
    _check_collector(firmware, collector, descriptor['fields'])
    getters = _report_getters(firmware, collector)
    setting_getters = {a for a, offset in getters.items() if offset == REPORT_SETTING}
    key_getters = {a for a, offset in getters.items() if offset == REPORT_KEY}
    if not setting_getters or not key_getters:
        raise StockInputError('Menu report setting/row-key getters not found')
    setting = firmware.native_node(node)[2]
    gates = _gates(firmware, setting_getters, key_getters, setting)
    ascents = []
    for gate in gates:
        events, routines = gate['path']
        if not stock_keys <= set(gate['keys']):
            raise StockInputError('MOVIE SET-UP key gate omits a stock row key')
        if len(routines) != 1:
            raise StockInputError('MOVIE SET-UP key gate path calls more than one request routine')
        if ASCEND in events and DESCEND not in events:
            ascents.append(gate)
    if not ascents:
        raise StockInputError('No MOVIE SET-UP ascent key gate located')
    named = _other_tests(firmware, setting_getters, key_getters, setting, {gate['call'] for gate in gates})
    free = set.intersection(*(set(gate['keys']) for gate in ascents)) - stock_keys - named
    if not free:
        raise StockInputError('No listed MOVIE SET-UP key is free to lend')
    return dict(KEY=min(free))


def generate(out, firmware_id):
    firmware = StockInputs(firmware_id)
    out.mkdir(parents=True, exist_ok=True)
    (out / 'menu_movie_key_gates.h').write_text(
        located_list.header('menu_movie_key_gates', 'FUJIMOD_MOVIE_KEY_GATE', contract(firmware)))
    return firmware.inputs


if __name__ == '__main__':
    run_generator(generate)
