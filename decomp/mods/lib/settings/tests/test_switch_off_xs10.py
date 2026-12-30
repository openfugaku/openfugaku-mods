"""The X-S10 3.11's switching off as the settings gate reads it (../xpp/gate.c), from the stock image.

Static checks, no build and no emulator. The power switch and AUTO POWER OFF ask stock for operation 0x12, which stores
mode 14 as the next mode; stock then takes no other operation and commits the mode.
"""
from functools import cache
import json
from pathlib import Path
import struct
import unittest

from tools.code_shape import digest

ROOT = Path(__file__).resolve().parents[5]
XS10 = 'xs10-311'
SELECT_OPERATION, SELECT_END = 0x020bb650, 0x020bbe44       # ui_select_next_operation_state
SWITCH = 0x020bb680                                         # its jump table, operation 1 at +8
OPERATION_ALLOWED = 0x020bb58c
STATE = 0x01c1b640                                          # stock's UI state block
NEXT = 0x14b                                                # its next mode


@cache
def target():
    return json.loads((ROOT / 'decomp/mods/targets' / f'{XS10}.json').read_text())


@cache
def stocks():
    from decomp.tools import mod_port
    return mod_port.load_target(XS10)[1]


def words(address, count=1):
    for stock in stocks():
        if stock['base'] <= address and address + 4 * count <= stock['base'] + len(stock['data']):
            return struct.unpack_from(f'<{count}I', stock['data'], address - stock['base'])
    raise AssertionError(f'{address:#x} is outside every stock unit')


def branch(address, word):
    offset = word & 0xffffff
    return address + 8 + ((offset - (1 << 24) if offset & 0x800000 else offset) << 2)


def number(name, table):
    return int(target()[table][name], 0)


class SwitchOff(unittest.TestCase):
    def setUp(self):
        self.mode = number('XPP_SETTINGS_SWITCH_OFF_MODE', 'defines')
        self.code = dict(zip(range(SELECT_OPERATION, SELECT_END, 4),
                             words(SELECT_OPERATION, (SELECT_END - SELECT_OPERATION) // 4)))

    def test_next_mode_is_the_byte_the_commit_copies(self):
        commit = number('ui_commit_pending_frame_mode', 'symbols')
        self.assertEqual(words(commit + 8), (0xe59f4324,))                                     # ldr r4, =STATE
        self.assertEqual(words(commit + 0x10 + 0x324), (STATE,))
        self.assertEqual(words(commit + 0x1c, 4), (0xe5d4314b, 0xe5c43148, 0xe3a05000, 0xe5c4514b))
        self.assertEqual(number('ui_mode_pending', 'symbols'), STATE + NEXT)
        self.assertEqual(number('ui_mode', 'symbols'), STATE + 0x148)

    def stores(self):
        """The stores of the mode as the next mode: mov rX, #mode, then strb rX, [state, #0x14b] within four words."""
        found = set()
        for address, word in self.code.items():
            if word & 0x0fff0fff == 0x03a00000 | self.mode:
                register = word >> 12 & 15
                found |= {at for at in range(address + 4, address + 20, 4)
                          if self.code.get(at, 0) & 0x0ff0ffff == 0x05c00000 | register << 12 | NEXT}
        return found

    def code_of(self, operation):
        """The addresses that can run from the operation's own case on, both ways at each condition."""
        self.assertEqual(self.code[SWITCH], 0x979ff103)                                        # ldrls pc, [pc, r3, lsl #2]
        seen, work = set(), [self.code[SWITCH + 4 + 4 * operation]]
        while work:
            at = work.pop()
            while at in self.code and at not in seen:
                seen.add(at)
                word = self.code[at]
                if word & 0x0ffff000 == 0x079ff000:                                            # a second switch
                    count = (self.code[at - 4] & 0xff) + 1
                    work += [self.code[at + 8 + 4 * i] for i in range(count)]
                if word & 0x0f000000 == 0x0a000000:
                    work.append(branch(at, word))
                if word >> 28 == 14 and (word & 0x0f000000 == 0x0a000000 or word & 0x0fff8000 == 0x08bd8000):
                    break                                                                       # b, pop {..., pc}
                at += 4
        return seen

    def test_only_switching_off_selects_the_mode(self):
        """Of stock's operations 1 to 0x14, 0x12 (switching off) and 0x13 (its second half, from mode 13) reach a store
        of the mode."""
        stores = self.stores()
        self.assertEqual(len(stores), 5)
        self.assertEqual({operation for operation in range(1, 0x15) if self.code_of(operation) & stores}, {0x12, 0x13})

    def test_no_operation_follows_it(self):
        """While the next mode is 13, 14 or 15, 0x020bb58c refuses every operation but 0x14."""
        self.assertEqual(digest(words(OPERATION_ALLOWED + 0x14, 13)),
                         '75048bb033e9700effde785efe6c4b30f5d577e25ba5db36bde720e0f4bcedd1')
        self.assertIn(self.mode, range(13, 16))


if __name__ == '__main__':
    unittest.main()
