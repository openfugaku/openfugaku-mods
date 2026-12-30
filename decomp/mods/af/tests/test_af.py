"""Built C setup/parser/hooks in the Rust FirmwareHarness; no SD or camera."""
import json
import struct
import unittest

from decomp.mods.lib.tests import modtest
from decomp.mods.lib.settings.runtime_layout import MAX_FILES
from decomp.mods.lib.tests import shared_words
from tools.emulator.prepare.harness import FirmwareHarness
from tools.firmware_registry import firmware_for_source
from decomp.mods.af.tests.af_test_config import ALL_OFF, VERDICT_DEFAULTS, is_af, schema, set_fields

SECTIONS = ('kernel0', 'section4', 'section5', 'overlay48')
MAIN_PHASE = 2
ONE_SHOT = 0x10f


class AFFoundation(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.builds = {'runtime': modtest.runtime('af'), 'image': modtest.shared('x70-release')}

    def fixture(self, directory):
        m = json.loads((directory / 'manifest.json').read_text())
        self.assertIn('af', [x['name'] for x in m['mods']])
        payloads = []
        for r in m['regions']:
            data = (directory / r['file']).read_bytes()
            self.assertEqual(modtest.sha256(data), r['sha256'])
            self.assertEqual(len(data), r['size'])
            payloads.append((int(r['address'], 16), data))
        mapped = shared_words.inside(m['words'], SECTIONS)
        af_words = [w for w in m['words'] if is_af(w['mod'])]
        self.assertEqual(shared_words.inside(af_words, SECTIONS), af_words)
        words = {int(w['address'], 16): int(w['old'], 16) for w in af_words}
        expected = {0x12330f0: 0xeb005eff, 0x12490c8: 0xeb00ed8d,
                                0x1232b40: 0xeb005ccc,
                                0x124995c: 0xebdbef17, 0x124a134: 0xebdbed21,
                                0x124a154: 0xebdbed19, 0x125e9cc: 0xebdb9afb,
                                0x124a0d0: 0xebdbed3a, 0x1249fc8: 0xebdbed7c,
                                0x127c33c: 0xebdb249f,
                                0x124b560: 0xebdbe816,
                                0x135051c: 0xebd7d447,
                                0x122eeb8: 0xeb00581e,
                                0x123cee4: 0xebdf2e91, 0x123cf38: 0xebdf2e7c,
                                0x123cf70: 0xebdf2e6e,
                                0x1226a2c: 0xeb005369, 0x1226a60: 0xeb00535c,
                                0x1226abc: 0xeb005345, 0x1226b20: 0xeb00532c,
                                0x1226b3c: 0xeb005325,
                                0x12f788c: 0xeb0015b8, 0x1233aa8: 0xeb004df0,
                                0x1248540: 0xebffed84, 0x12488ec: 0xebffec99,
                                0x1247184: 0xeb00f5b1}
        expected.update({0x134a4b0: 0xebfffc08, 0x134a4cc: 0xebfffc01,
                         0x134a730: 0xebfffb68, 0x134a748: 0xebfffb62,
                         0x134a528: 0xebfffc67, 0x134a884: 0xebfffb90})
        self.assertEqual({a: words[a] for a in expected}, expected)
        h = FirmwareHarness(firmware=firmware_for_source(__file__), sections=SECTIONS,
                            ram_fixture=(), payloads=payloads)
        for word in mapped:
            address, old = (int(word[name], 16) for name in ('address', 'old'))
            self.assertEqual(int.from_bytes(h.read(address, 4), 'little'), old, hex(address))
        from tools.emulator.prepare.core_devices import kernel_timers
        h.attach(kernel_timers())
        symbols = {s['name']: int(s['address'], 16) for s in m['symbols']}
        symbols['af_boot'] = int(next(i['address'] for i in m['inits']
                                      if i['mod'] == 'af' and i['name'] == 'af_boot'), 16)
        return h, symbols

    def settings_timers(self, h, symbols):
        """Declare the stock clock and deliver only armed one-shot callbacks."""
        now = 0
        next_handle = 1
        timers = {}

        def start(ctx):
            nonlocal next_handle
            self.assertEqual(ctx.arg(0), ONE_SHOT)
            handle = next_handle
            next_handle += 1
            timers[handle] = (now + ctx.arg(1), ctx.arg(2))
            ctx.write(ctx.arg(3), struct.pack('<I', handle))
            return 0

        def cancel(ctx):
            timers.pop(ctx.arg(0), None)
            return 0

        def fire():
            nonlocal now
            self.assertTrue(timers, 'settings must arm work')
            handle = min(timers, key=lambda key: timers[key][0])
            now, callback = timers.pop(handle)
            result = h.call(callback, (), max_instructions=100_000)
            self.assertTrue(result['returned'], result)

        h.stub(0x103c8a0, start, label='Declared successful stock one-shot timer registration')
        h.stub(0x103c964, cancel, label='Declared stock timer cancellation')
        h.stub(symbols['FM_TimerClock_milliseconds'], lambda _ctx: now, label='Declared settings work clock in milliseconds')
        h.stub(0x9c3508, lambda _ctx: now, label='Declared elapsed milliseconds')
        return timers, fire

    def test_setup_validation_parser_and_stock_callee_abi(self):
        for mode, directory in self.builds.items():
            with self.subTest(mode=mode):
                h, s = self.fixture(directory)
                def read(name, size=4):
                    return h.read(s[name], size)
                def call(name, *args):
                    result = h.call(s[name], args, max_instructions=100000)
                    self.assertTrue(result['returned'], result)
                    return result['return_value'] & 0xffffffff
                def write(address, data):
                    h.replace_payload(address & ~0x40000000, data, reason="AF test candidate/settings input")
                manifest = json.loads((directory / 'manifest.json').read_text())
                sizes = {s['name']: s['size'] for s in manifest['symbols']}
                effective_size = sizes['af_effective']
                schema_count = sizes['af_schema'] // 24
                default = read('af_effective', effective_size)
                self.assertEqual(call('af_setup', s['af_candidate']), 0)
                self.assertEqual(read('af_effective', effective_size), default)
                # Unimplemented enables reject atomically.
                schema = h.read(s['af_schema'], schema_count * 24)
                for index in range(schema_count):
                    if struct.unpack_from('<IiiiIi', schema, index * 24)[5] != 2:
                        continue
                    write(s['af_candidate'], default)
                    write(s['af_candidate'] + 4 * index, struct.pack('<i', 1))
                    self.assertEqual(call('af_setup', s['af_candidate']), (-95) & 0xffffffff)
                    self.assertEqual(int.from_bytes(read('af_error_key'), 'little'), index + 1)
                    self.assertEqual(read('af_effective', effective_size), default)
                # Bounds and extra odd rule through exactly the same C setup.
                schema = h.read(s['af_schema'], schema_count * 24)
                for index in range(schema_count):
                    _, low, high, initial, offset, rule = struct.unpack_from('<IiiiIi', schema, index * 24)
                    write(s['af_candidate'], default)
                    self.assertEqual(call('af_setup', s['af_candidate']), 0)
                    for value in (low - 1, high + 1):
                        write(s['af_candidate'], default)
                        write(s['af_candidate'] + offset, struct.pack('<i', value))
                        self.assertEqual(call('af_setup', s['af_candidate']), (-22) & 0xffffffff)
                        self.assertEqual(read('af_effective', effective_size), default)
                    if rule != 2:
                        for value in (low, high):
                            write(s['af_candidate'], default)
                            write(s['af_candidate'] + offset, struct.pack('<i', value))
                            invalid_span = ((index == 23 and value == high) or
                                            (index == 24 and value == low) or
                                            (index == 34 and value == high))
                            expected = (-22) & 0xffffffff if invalid_span else 0
                            self.assertEqual(call('af_setup', s['af_candidate']), expected)
                write(s['af_candidate'], default)
                self.assertEqual(call('af_setup', s['af_candidate']), 0)
                write(s['af_candidate'] + 96, struct.pack('<i', -31))
                self.assertEqual(call('af_setup', s['af_candidate']), (-22) & 0xffffffff)
                self.assertEqual(read('af_effective', effective_size), default)
                write(s['af_candidate'], default)
                text = b'{"pd_frames":2,"contrast_window":5}'
                write(s['af_settings_buffer'], text)
                self.assertEqual(call('af_parse', len(text)), 1)
                self.assertEqual(struct.unpack_from('<i', read('af_effective', effective_size), 28)[0], 2)
                previous = read('af_effective', effective_size)
                for text, status in [(b'{"contrast_window":2}', -22), (b'{"diagnostic_sweep":1}', -95)]:
                    write(s['af_candidate'], default)
                    write(s['af_settings_buffer'], text)
                    self.assertEqual(call('af_parse', len(text)), status & 0xffffffff)
                    self.assertEqual(struct.unpack('<i', read('af_status'))[0], status)
                    self.assertEqual(read('af_effective', effective_size), previous)
                # Equivalence uses an explicit off arm, not the adopted defaults.
                write(s['af_candidate'], default)
                set_fields(h, manifest, 'af_candidate', ALL_OFF)
                self.assertEqual(call('af_setup', s['af_candidate']), 0)
                calls = []
                h.stub(0x124acf4, lambda ctx: calls.append(('decision',)) or 0)
                h.stub(0x1284704, lambda ctx: calls.append(('plan', ctx.arg(0), ctx.arg(1))) or 73)
                call('x70_af_decide')
                self.assertEqual(call('FM_FocusExr2_scanPlan', 123, 456), 73)
                self.assertEqual(calls, [('decision',), ('plan', 123, 456)])
                timers, _ = self.settings_timers(h, s)
                write(s['af_candidate'], default)
                call('af_boot')
                call('af_boot')
                self.assertFalse(timers)
                call('FM_Event_phaseArrived', MAIN_PHASE)
                call('x70_settings_boot_done')
                layout = f'<{MAX_FILES}I6i'
                runtime = struct.unpack(layout, read('x70_settings_runtime', struct.calcsize(layout)))
                self.assertEqual(runtime[0], s['af_settings'])
                self.assertEqual(runtime[MAX_FILES], 1)
                self.assertEqual(runtime[MAX_FILES + 2:MAX_FILES + 4], (300, 1))
                self.assertEqual([deadline for deadline, _ in timers.values()], [0])

    def test_defaults_equal_adopted_set_with_unchanged_abi(self):
        for mode, directory in self.builds.items():
            with self.subTest(mode=mode):
                h, s = self.fixture(directory)
                manifest = json.loads((directory / 'manifest.json').read_text())
                fields = schema(h, manifest)
                self.assertEqual(list(fields), list(VERDICT_DEFAULTS))
                self.assertEqual({k: f['initial'] for k, f in fields.items()}, VERDICT_DEFAULTS)
                self.assertEqual([f['offset'] for f in fields.values()],
                                 list(range(0, 4 * len(fields), 4)))
                expected = struct.pack('<' + 'i' * len(fields), *VERDICT_DEFAULTS.values())
                for name in ('af_candidate', 'af_effective'):
                    self.assertEqual(h.read(s[name], len(expected)), expected)

    def test_missing_af_json_boot_publishes_adopted_defaults(self):
        for mode, directory in self.builds.items():
            with self.subTest(mode=mode):
                h, s = self.fixture(directory)
                manifest = json.loads((directory / 'manifest.json').read_text())
                expected = struct.pack('<' + 'i' * len(VERDICT_DEFAULTS),
                                       *VERDICT_DEFAULTS.values())
                set_fields(h, manifest, 'af_effective', ALL_OFF)
                timers, fire = self.settings_timers(h, s)
                opens = []
                ui_posts = []
                h.stub(0x8faf8c, lambda c: ui_posts.append((c.arg(0), c.arg(1))) or 0,
                       label='Declared UI event queue for settings-changed subscribers; no receiver')
                h.stub(0x99997c, ord('A'), label='Explicit mounted SD drive A')
                h.stub(0x9968dc, lambda c: opens.append((c.arg(0),
                    c.read(c.arg(1), 48).split(b'\0', 1)[0], c.arg(2))) or 0,
                    label='Explicit absent AF.TXT; callback delivered below')
                # Stock settings-library card/REC gates: s4-low-b-u symbols,
                # frame_policy.h +ce08, ui_current_operation_status[CREC=70].
                device = h.alloc(0x200)
                h.write(0xc57efc, struct.pack('<I', device))  # storage_context_slot
                h.write(device + 0x114, struct.pack('<i', 0))
                h.write(0xcb05d8 + 0xce08, struct.pack('<I', 3))  # UI mode REC
                h.write(0x15e4ebc + 70 * 2, struct.pack('<H', 4))  # C_REC idle

                def call(address, *args):
                    result = h.call(address, args, max_instructions=100000)
                    self.assertTrue(result['returned'], result)
                    return result['return_value']

                def until(predicate):
                    for _ in range(8):
                        if predicate():
                            return
                        fire()
                    self.assertTrue(predicate(), 'settings work did not finish')

                call(s['af_boot'])
                self.assertEqual(h.read(s['af_effective'], len(expected)), expected)
                self.assertFalse(timers)
                call(s['FM_Event_phaseArrived'], MAIN_PHASE)
                call(s['x70_settings_boot_done'])
                self.assertEqual([deadline for deadline, _ in timers.values()], [0])
                fire()
                self.assertEqual([(p, mode) for _, p, mode in opens], [(b'A:\\FUJIMOD\\AF.JSN', 0)])
                self.assertEqual(call(s['x70_settings_loaded'], s['af_settings']), 0)
                call(opens[0][0], 6, 0)  # public missing-entry status, after stock filesystem mapping
                # Safe-save recovery checks the temporary file before using defaults.
                until(lambda: len(opens) >= 2)
                self.assertEqual([(p, mode) for _, p, mode in opens],
                                 [(b'A:\\FUJIMOD\\AF.JSN', 0), (b'A:\\FUJIMOD\\AF.TMP', 0)])
                self.assertEqual(call(s['x70_settings_loaded'], s['af_settings']), 0)
                call(opens[1][0], 6, 0)
                until(lambda: call(s['x70_settings_loaded'], s['af_settings']) == 1)
                self.assertEqual(call(s['x70_settings_loaded'], s['af_settings']), 1)
                io = struct.unpack('<15i', h.read(s['af_settings'] + 8 * 4, 15 * 4))
                self.assertEqual(io[0], 2)  # X70_SETTINGS_READY
                self.assertEqual(io[5:7], (1, 0))  # one default publication, no save
                self.assertEqual(io[8:10], (0, 0))  # last error, file not found
                self.assertEqual(len(opens), 2)
                self.assertTrue(all(key == 0x211 and argument >> 28 == 5
                                    for key, argument in ui_posts), ui_posts)
                for name in ('af_candidate', 'af_effective'):
                    self.assertEqual(h.read(s[name], len(expected)), expected)
                self.assertEqual(h.read(s['af_status'], 4), bytes(4))



if __name__ == '__main__':
    unittest.main()
