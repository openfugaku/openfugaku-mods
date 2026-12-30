"""Host test of the visibility set: 100 keys, so well past 64 bits."""
from pathlib import Path
import subprocess
import unittest

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

COMPONENT = Path(__file__).resolve().parents[1]
JSON = COMPONENT.parent / "json"
HIDDEN_SET = COMPONENT.parent / "hidden-set"


def compile_driver():
    sanitize = ("-fsanitize=undefined",)
    flags = ("-std=gnu11", "-Wall", "-Wextra", "-Werror", "-Wno-misleading-indentation", *sanitize)
    sources = (COMPONENT / "visibility.c", JSON / "json.c", HIDDEN_SET / "hidden_set.c", COMPONENT / "tests/driver.c")
    includes = (COMPONENT / "include", JSON / "include", HIDDEN_SET / "include")
    objects = tuple(HostObject(source, flags, includes, optional_warnings=False) for source in sources)
    return HostBuilder(COMPONENT.parents[3]).build_check(HostLink("visibility-driver", objects, sanitize))


class VisibilityTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.executable = compile_driver()

    def run_ops(self, text, *ops):
        result = subprocess.run([str(self.executable), *ops], input=text, text=True, capture_output=True, check=True)
        return result.stdout.splitlines()

    def test_absent_array_uses_defaults_and_stays_absent(self):
        self.assertEqual(self.run_ops('{}', 'd', 'e'), ['d 1', 'e 0 {}', 'publishes 1'])
        self.assertEqual(self.run_ops('{}', 'd', 'h:1000', 'e')[2], 'e 0 {"hidden":[1000,1003,1291,1297]}')

    def test_a_release_build_saving_other_settings_leaves_the_array_absent(self):
        self.assertEqual(self.run_ops('{}', 'r', 'd', 'e')[1], 'e 0 {}')

    def test_one_document_serves_a_release_and_a_profile_build(self):
        section = '{}'
        for build, hidden in (('r', 'l'), ('u', 'l 1003 1291 1297'), ('r', 'l'), ('u', 'l 1003 1291 1297')):
            # Each build loads the section, then a save of another setting writes it again.
            _, listed, encoded, _ = self.run_ops(section, build, 'd', 'l', 'e')
            self.assertEqual(listed, hidden)
            section = encoded.removeprefix('e 0 ')
            self.assertEqual(section, '{}')

    def test_a_build_without_the_items_keeps_their_stored_keys(self):
        self.assertEqual(self.run_ops('{"hidden":[1000,1003,1291]}', 'k', 'd', 'e')[1],
                         'e 0 {"hidden":[1000,1003,1291]}')
        self.assertEqual(self.run_ops('{"hidden":[1000,1003]}', 'k', 'd', 's:1000', 'e')[2], 'e 0 {"hidden":[1003]}')

    def test_showing_every_default_on_a_profile_build_stores_an_empty_array(self):
        self.assertEqual(self.run_ops('{"hidden":[1003]}', 'u', 'd', 's:1003', 'e')[2], 'e 0 {"hidden":[]}')
        self.assertEqual(self.run_ops('{"hidden":[]}', 'u', 'd', 'e')[1], 'e 0 {"hidden":[]}')

    def test_every_key_hidden_fits_the_token_workspace(self):
        every = ','.join(str(1000 + 3 * n) for n in range(100))
        text = '{"hidden":[%s]}' % every
        self.assertEqual(self.run_ops(text, 'r', 'd', 'e')[1], 'e 0 %s' % text)

    def test_more_unknown_keys_than_fit_are_rejected(self):
        for count, result in ((64, 'd 1'), (65, 'd -22')):
            text = '{"hidden":[%s]}' % ','.join(map(str, range(5000, 5000 + count)))
            self.assertEqual(self.run_ops(text, 'r', 'd')[0], result)

    def test_round_trip_across_all_words(self):
        keys = [1000, 1003 * 1, 1093, 1096, 1189, 1192, 1267]
        text = '{"hidden":[%s]}' % ','.join(map(str, keys))
        lines = self.run_ops(text, 'd', 'e')
        self.assertEqual(lines[0], 'd 1')
        self.assertEqual(lines[1], 'e 0 {"hidden":[%s]}' % ','.join(map(str, sorted(keys))))

    def test_encoding_is_ascending_whatever_the_input_order(self):
        self.assertEqual(self.run_ops('{"hidden":[1102,1000,1291]}', 'd', 'e')[1],
                         'e 0 {"hidden":[1000,1102,1291]}')

    def test_rejections_leave_the_set_untouched(self):
        for text in ('{"hidden":[1001,1001]}', '{"hidden":[65536]}', '{"hidden":[1000,1000]}', '{"hidden":[-1]}',
                     '{"hidden":"x"}', '{"hidden":[],"other":1}', '[]', '{"hidden":[1.5]}', '{'):
            with self.subTest(text=text):
                self.assertEqual(self.run_ops(text, 'd', 'e'), ['d -22', 'e 0 {}', 'publishes 0'])

    def test_unknown_and_invalid_keys_are_kept(self):
        self.assertEqual(self.run_ops('{"hidden":[1294,1001,1000]}', 'd', 'e')[:2],
                         ['d 1', 'e 0 {"hidden":[1000,1294,1001]}'])

    def test_failed_decode_keeps_previous_bits(self):
        out = self.run_ops('{"hidden":[1000]}', 'd', 'e')
        self.assertEqual(out[1], 'e 0 {"hidden":[1000]}')
        # second decode of the same buffer cannot differ; use set_hidden to prove state survives errors
        out = self.run_ops('{"hidden":[1000]}', 'd', 'h:1001', 'e')
        self.assertEqual(out[1:3], ['h -22', 'e 0 {"hidden":[1000]}'])

    def test_hiding_every_reachable_item_is_rejected(self):
        shown = ','.join(str(1000 + 3 * n) for n in range(90))
        self.assertEqual(self.run_ops('{"hidden":[%s]}' % shown, 'd', 'e')[0], 'd -22')
        # unreachable keys alone do not count
        shown = ','.join(str(1000 + 3 * n) for n in range(89))
        self.assertEqual(self.run_ops('{"hidden":[%s]}' % shown, 'd')[0], 'd 1')

    def test_last_item_guard_for_set_hidden(self):
        keys = [1000 + 3 * n for n in range(90) if n != 42]
        out = self.run_ops('{"hidden":[%s]}' % ','.join(map(str, keys)), 'd', 'h:1126', 's:1000', 'h:1126', 'h:1126', 'e')
        self.assertEqual(out[0:4], ['d 1', 'h -22', 's 0', 'h 0'])
        self.assertEqual(out[4], 'h 0')  # hiding a hidden item again is allowed
        self.assertIn('publishes 4', out)

    def test_absent_and_unknown_keys_cannot_be_changed(self):
        out = self.run_ops('{}', 'h:1280', 's:1280', 'h:5', 'h:1000', 'e')
        self.assertEqual(out[:3], ['h -22', 's -22', 'h -22'])
        self.assertEqual(out[3], 'h 0')
        self.assertEqual(out[4], 'e 0 {"hidden":[1000]}')

    def test_keys_in_the_last_word_work(self):
        out = self.run_ops('{}', 'h:1294', 's:1294', 'h:1291')
        self.assertEqual(out[0], 'h -22')  # not installed (key >= 1270)
        out = self.run_ops('{"hidden":[1267]}', 'd', 'e')
        self.assertEqual(out[1], 'e 0 {"hidden":[1267]}')


    def test_unguarded_set_hides_every_item(self):
        every = ','.join(str(1000 + 3 * n) for n in range(90))
        self.assertEqual(self.run_ops('{"hidden":[%s,1001,5]}' % every, 'u', 'd', 'e')[:2],
                         ['d 1', 'e 0 {"hidden":[%s,1001,5]}' % every])
        self.assertEqual(self.run_ops('{"hidden":[]}', 'u', 'd', 'h:1000', 'e')[1:3],
                         ['h 0', 'e 0 {"hidden":[1000]}'])


if __name__ == '__main__':
    unittest.main()
