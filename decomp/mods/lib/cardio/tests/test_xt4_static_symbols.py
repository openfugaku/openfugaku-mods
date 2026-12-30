"""Static contract checks for eleven X-T4 2.12 core/storage/cfgstore/CMOS symbols.

Checks firmware/xt4/2.12/mod-stock-addresses.json and
decomp/mods/stock/xt4-212.generated.json against stream-00260274 and
stream-005c0274:
- cfgstore_get8_wrapper (0x01263be4), cfgstore_get16 (0x01263bf4),
  cfgstore_get_s13 (0x01263c78)
- storage_close_file_async (0x0127a0e0, vtable 0x018eacd8 + 0x7c)
- card_write_pages (0x011b42d0, unique 6-word prologue + 96B SHA-256)
- backup_set_field (0x010b8cd0, unique 7-word prologue + jump table limit 0x84a)
- led_submit (0x020ed01c, unique 96B match to X-S10 3.11)
- text_append_counted (0x0128123c, unique 96B match to X-S10 3.11)
- cmos_rec_window (0x022a9d20), cmos_rec_active (0x022aad6c),
  cmos_h_decimation (0x022aa304, calling cfgstore_get8_wrapper 0x01263be4)
"""
import hashlib
import json
from pathlib import Path
import struct
import unittest
from tools import firmware_registry, stock_facts

ROOT = Path(__file__).resolve().parents[5]
XT4 = 'xt4-212'
EXPECTED = {
    'backup_set_field': 0x010b8cd0,
    'card_write_pages': 0x011b42d0,
    'cfgstore_get16': 0x01263bf4,
    'cfgstore_get8_wrapper': 0x01263be4,
    'cfgstore_get_s13': 0x01263c78,
    'cmos_h_decimation': 0x022aa304,
    'cmos_rec_active': 0x022aad6c,
    'cmos_rec_window': 0x022a9d20,
    'led_submit': 0x020ed01c,
    'storage_close_file_async': 0x0127a0e0,
    'text_append_counted': 0x0128123c,
}
CARD_WRITE_SHA256 = '76dd50ce8bb0cd0c87c65ea5c5d7037154295c36260a010a47450c6fa272518f'
BACKUP_SET_FIELD_SHA256 = '51e3f64f3cea6aa04970d4f9f481a7c90417682a374c92dbe7eb5ce5bbea5c01'
LED_SUBMIT_SHA256 = '16237a99e05f933f098ea664b7eb2a4690459166d4d810e41a5d04fafcf6706b'
TEXT_APPEND_SHA256 = '391bb1416c04423eb89d8997070b5e9d10bb3758f3af70f2763e5d055349218a'
CMOS_REC_WINDOW_SHA256 = '9aa89c0a30a4c009449b07ec474b050e16dd0ca540fdc08f688b4dce6aa9eab8'
CMOS_REC_ACTIVE_SHA256 = '07f045e1e0149512e94bdb5c1a94e94c313dce98a50207953af028c76659351e'
CMOS_H_DECIMATION_SHA256 = 'dda8772fafa95669a5163648c9fbecc37d898a7c3dedb44f6716038e21cdedc4'


def bl_target(site, insn):
    assert insn >> 24 == 0xeb, hex(insn)
    off = insn & 0xffffff
    if off & 0x800000:
        off -= 1 << 24
    return site + 8 + 4 * off


class Xt4StaticCoreSymbols(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        from decomp.tools import mod_port
        _, stocks, _, _ = mod_port.load_target(XT4)
        cls.s26 = next(s for s in stocks if s['name'] == 'stream-00260274')
        cls.s5c = next(s for s in stocks if s['name'] == 'stream-005c0274')
        cls.declared = json.loads(stock_facts.firmware_file(firmware_registry.load('xt4-212'), 'mod-stock-addresses.json').read_text())['addresses']
        cls.packaged = json.loads((ROOT / 'decomp/mods/stock' / f'{XT4}.generated.json').read_text())['targets'][XT4]['symbols']['addresses']

    def word(self, stream, va):
        return struct.unpack_from('<I', stream['data'], va - stream['base'])[0]

    def slice(self, stream, va, size):
        off = va - stream['base']
        return stream['data'][off:off + size]

    def test_declared_and_packaged(self):
        for name, addr in EXPECTED.items():
            self.assertEqual(int(self.declared[name], 16), addr, name)
            self.assertEqual(int(self.packaged[name], 16), addr, name)

    def test_cfgstore_getters(self):
        self.assertEqual(self.word(self.s26, 0x01263be4), 0xe92d4800)
        self.assertEqual(bl_target(0x01263bec, self.word(self.s26, 0x01263bec)), 0x01263954)
        self.assertEqual(bl_target(0x01263c00, self.word(self.s26, 0x01263c00)), 0x01263954)
        self.assertEqual(bl_target(0x01263c0c, self.word(self.s26, 0x01263c0c)), 0x01263954)
        self.assertEqual(self.word(self.s26, 0x01263c14), 0xe6ff0070)  # uxth r0, r0
        self.assertEqual(bl_target(0x01263c80, self.word(self.s26, 0x01263c80)), 0x01263bf4)
        self.assertEqual(self.word(self.s26, 0x01263c84), 0xe6bf0070)  # sxth r0, r0

    def test_storage_close_file_async_vtable_slot(self):
        self.assertEqual(self.word(self.s26, 0x0127a0e0), 0xe3510000)  # cmp r1, #0
        self.assertEqual(self.word(self.s26, 0x0127a110), 0xe30a3cd8)  # movw r3, #0xacd8
        self.assertEqual(self.word(self.s26, 0x0127a114), 0xe340318e)  # movt r3, #0x18e
        self.assertEqual(self.word(self.s26, 0x0127a11c), 0xe593307c)  # ldr r3, [r3, #0x7c]

    def test_card_write_pages_unique_and_matching(self):
        pat = struct.pack('<6I', 0xe92d4ff0, 0xe28db020, 0xe24dd01c, 0xe1a09001, 0xe1a06002, 0xe1a07003)
        self.assertEqual(self.s26['data'].count(pat), 1)
        self.assertEqual(hashlib.sha256(self.slice(self.s26, 0x011b42d0, 96)).hexdigest(), CARD_WRITE_SHA256)

    def test_backup_set_field_unique_and_film_handlers(self):
        pat = struct.pack('<7I', 0xe92d4bf0, 0xe28db01c, 0xe24dd010, 0xe1a04001, 0xe1a05002, 0xe1a06003, 0xe2403001)
        self.assertEqual(self.s26['data'].count(pat), 1)
        self.assertEqual(self.word(self.s26, 0x010b8cec), 0xe300284a)  # movw r2, #0x84a
        self.assertEqual(hashlib.sha256(self.slice(self.s26, 0x010b8cd0, 56)).hexdigest(), BACKUP_SET_FIELD_SHA256)
        default_target = 0x0110c354
        for field in (0x42e, 0x42f, 0x430):
            target = self.word(self.s26, 0x010b8cfc + 4 * (field - 1))
            self.assertNotEqual(target, default_target, hex(field))

    def test_led_submit_and_text_append_counted_unique(self):
        led = self.slice(self.s5c, 0x020ed01c, 96)
        txt = self.slice(self.s26, 0x0128123c, 96)
        self.assertEqual(self.s5c['data'].count(led), 1)
        self.assertEqual(self.s26['data'].count(txt), 1)
        self.assertEqual(hashlib.sha256(led).hexdigest(), LED_SUBMIT_SHA256)
        self.assertEqual(hashlib.sha256(txt).hexdigest(), TEXT_APPEND_SHA256)

    def test_cmos_helpers_and_cfgstore_cross_check(self):
        self.assertEqual(hashlib.sha256(self.slice(self.s5c, 0x022a9d20, 64)).hexdigest(), CMOS_REC_WINDOW_SHA256)
        self.assertEqual(hashlib.sha256(self.slice(self.s5c, 0x022aad6c, 64)).hexdigest(), CMOS_REC_ACTIVE_SHA256)
        self.assertEqual(hashlib.sha256(self.slice(self.s5c, 0x022aa304, 64)).hexdigest(), CMOS_H_DECIMATION_SHA256)
        # cmos_h_decimation calls cfgstore_get8_wrapper (0x01263be4).
        self.assertEqual(bl_target(0x022aa32c, self.word(self.s5c, 0x022aa32c)), 0x01263be4)


if __name__ == '__main__':
    unittest.main()
