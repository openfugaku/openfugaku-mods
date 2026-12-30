"""A burst borrows stock settings and gives the user's values back."""
import ctypes as c
import unittest
from pathlib import Path

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

SOURCE = Path(__file__).resolve().parents[1]
LIBS = SOURCE.parents[2]
ROOT = LIBS.parents[2]
FLAGS = ('-fPIC', '-std=gnu99', '-Wall', '-Wextra', '-Werror')

OFFSETS = dict(quality=0xc3, raw=0x23, rate=0x19e, shutter=0x1b1, drive=0xf6)
USER = dict(quality=2, raw=2, rate=2, shutter=2, drive=0)
LENT = dict(quality=0, raw=0, rate=7, shutter=1, drive=1)
NORMAL = dict(quality=1, raw=0)
APPLY = c.CFUNCTYPE(None, c.c_void_p, c.c_uint)


class Loan(c.Structure):
    _fields_ = [(name, c.c_uint) for name in ('valid', 'drive', 'leaf', 'key', 'advanced')] + [('user', c.c_uint * 5)]


class LoanTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = c.CDLL(str(HostBuilder(ROOT, cc='cc').build_library(HostLink('burst_settings_loan', tuple(
            HostObject(source, FLAGS, (LIBS / 'event/include',), optional_warnings=False)
            for source in (SOURCE / 'loan.c', SOURCE / 'tests/loan_host.c'))))))
        cls.lib.FM_BurstSettings_giveBack.argtypes = [c.c_void_p, c.c_void_p, c.c_uint]
        cls.lib.FM_BurstSettings_giveBack.restype = None
        cls.lib.FM_BurstSettings_save.argtypes = [c.c_void_p, c.c_void_p, c.c_uint]
        cls.lib.FM_BurstSettings_save.restype = None
        cls.bank = (c.c_ubyte * 0xe74).in_dll(cls.lib, 'host_bank')
        cls.loan = Loan.in_dll(cls.lib, 'FM_BurstSettings_loan')

    def setUp(self):
        c.memset(c.byref(self.loan), 0, c.sizeof(self.loan))
        self.bank[:] = [0x55] * len(self.bank)
        self.count('host_raw_held', 0)

    def count(self, name, value=None):
        variable = c.c_uint.in_dll(self.lib, name)
        if value is not None:
            variable.value = value
        return variable.value

    def put(self, **values):
        for name, value in values.items():
            self.bank[OFFSETS[name]] = value

    def values(self, data=None):
        return {name: (data or self.bank)[offset] for name, offset in OFFSETS.items()}

    def borrow(self, **user):
        self.put(**{**USER, **user})
        self.assertEqual(self.lib.FM_BurstSettings_note(), 0)
        self.loan.valid, self.loan.leaf = 1, 0x26a
        self.put(**LENT)

    def back(self, apply=None):
        self.lib.FM_BurstSettings_giveBack(apply, None, 0)
        self.assertEqual(self.loan.valid, 0)
        return self.values()

    def save(self):
        image = (c.c_ubyte * len(self.bank))()
        before = bytes(self.bank)
        self.count('host_writes', 0)
        self.count('host_applies', 0)
        self.lib.FM_BurstSettings_save(image, self.bank, len(self.bank))
        self.assertEqual((self.count('host_writes'), self.count('host_applies')), (0, 0))
        self.assertEqual(bytes(self.bank), before)
        return image

    def test_a_save_without_a_loan_is_stocks_copy(self):
        self.put(**LENT)
        self.assertEqual(bytes(self.save()), bytes(self.bank))

    def test_a_save_holds_the_users_values_and_leaves_the_live_ones(self):
        self.borrow()
        image = self.save()
        self.assertEqual(self.values(image), USER)
        for offset, value in enumerate(image):
            if offset not in OFFSETS.values():
                self.assertEqual(value, 0x55, hex(offset))

    def test_a_save_keeps_what_the_user_chose_during_the_loan(self):
        self.borrow()
        self.put(quality=1, shutter=0)
        self.assertEqual(self.values(self.save()), dict(USER, **NORMAL, shutter=0))

    def test_leaving_restores_every_setting(self):
        self.borrow()
        self.assertEqual(self.back(), USER)

    def test_normal_without_raw_chosen_during_the_loan_stays(self):
        self.borrow()
        self.put(**NORMAL)
        self.assertEqual(self.back(), dict(USER, **NORMAL))

    def test_raw_returns_where_stock_holds_it_back(self):
        self.borrow()
        self.count('host_raw_held', 1)
        self.assertEqual(self.back(), USER)

    def test_a_second_loan_keeps_the_users_later_choice(self):
        self.borrow()
        self.put(quality=3, raw=2)
        self.assertEqual(self.lib.FM_BurstSettings_note(), 1)
        self.put(**LENT)
        self.assertEqual(self.back(), dict(USER, quality=3))

    def test_a_second_loan_after_a_drive_choice_asks_for_its_row(self):
        self.borrow(drive=13)
        self.put(drive=0)
        self.assertEqual(self.lib.FM_BurstSettings_note(), 0)
        self.assertEqual(list(self.loan.user), list(USER.values()))

    def test_a_drive_row_chosen_in_stocks_menu_stays(self):
        chosen = c.cast(self.lib.FM_BurstSettings_driveChosen, c.c_void_p)
        self.borrow(drive=13)
        self.put(drive=0)
        self.assertEqual(self.back(chosen), USER)
        self.borrow()
        self.assertEqual(self.back(chosen), dict(USER, drive=1, rate=7))

    def test_a_picker_applies_its_drive_mode_last(self):
        seen = []
        apply = APPLY(lambda context, key: seen.append(self.values()) or self.put(drive=5))
        self.borrow()
        self.assertEqual(self.back(c.cast(apply, c.c_void_p)), dict(USER, drive=5))
        self.assertEqual((seen[0]['quality'], seen[0]['raw']), (2, 2))


if __name__ == '__main__':
    unittest.main()
