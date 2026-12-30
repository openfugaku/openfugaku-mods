"""size_only.c's hidden() keeps the IMAGE SIZE keys that stock-choice-filters.json declares for each target.

stock-choice-filters.json states, per build target, the IMAGE SIZE property, the keys the lists keep and
the kept keys that stay hidden while stock's availability request (menucom_request) answers hidden, as
it does for the 1.25x size while SPORTS FINDER MODE is off (`stock_hidden`).
hidden() in size_only.c keeps the 3:2 row of each size, XP4_IMAGE_SIZE_KEY(size, NATIVE_3_2), whose
property and key layout (XP4_IMAGE_SIZE_PROPERTY, XP4_IMAGE_SIZE_KEY_STEP, XP4_IMAGE_SIZE_KEY_LARGE) are
the X-T3's in fm_xp4_image_size.h unless the target header (decomp/mods/targets/TARGET.h) or the target's located
"defines" (decomp/mods/targets/TARGET.json) set them. This host
test reads the sources and the JSON and fails when they differ.
"""
import json
from pathlib import Path
import re
import unittest

MOD = Path(__file__).resolve().parents[1]
TARGETS = MOD.parents[2] / 'targets'
NUMBERS = MOD.parents[1] / 'stock-settings/xp4/picture-aspect/include/fm_xp4_image_size.h'
NATIVE_3_2 = 1
SIZES = 4  # 0 L, 1 M, 2 S, 3 the 1.25x size


def image_size_numbers(text):
    return {name: int(value, 0) for name, value in
            re.findall(r'#define\s+(XP4_IMAGE_SIZE_(?:PROPERTY|KEY_STEP|KEY_LARGE))\s+(0x[0-9a-fA-F]+|\d+)u?\b', text)}


class ImageSizeKeptKeysTests(unittest.TestCase):
    def test_hidden_keeps_the_declared_keys(self):
        source = (MOD / 'size_only.c').read_text()
        sizes = {name: int(size) for name, size in
                 re.findall(r'\b(KEY_\w+)\s*=\s*XP4_IMAGE_SIZE_KEY\((\d+)u?,\s*NATIVE_3_2\)', source)}
        body = re.search(r'static int hidden\(.*?\{(.*?)\n\}', source, re.S).group(1)
        kept_sizes = sorted(sizes[name] for name in re.findall(r'key != (KEY_\w+)', body))
        stock_hidden_sizes = sorted(sizes[name] for name in re.findall(
            r'key == (KEY_\w+) && menucom_request\(IMAGE_SIZE_PROPERTY, key\) == MENUCOM_HIDDEN', body))
        self.assertEqual(kept_sizes, list(range(SIZES)))
        defaults = image_size_numbers(NUMBERS.read_text())
        facts = json.loads((MOD / 'stock-choice-filters.json').read_text())
        self.assertEqual(sorted(facts), sorted(json.loads((MOD / 'lib.json').read_text())['xp4']['target_sources']))
        for target, fact in facts.items():
            with self.subTest(target=target):
                header = TARGETS / f'{target}.h'
                numbers = {**defaults, **(image_size_numbers(header.read_text()) if header.exists() else {})}
                located = json.loads((TARGETS / f'{target}.json').read_text()).get('defines', {})
                numbers.update({name: int(value, 0) for name, value in located.items()
                                if name in ('XP4_IMAGE_SIZE_PROPERTY', 'XP4_IMAGE_SIZE_KEY_STEP',
                                            'XP4_IMAGE_SIZE_KEY_LARGE')})
                def key_of(size):
                    return (size * numbers['XP4_IMAGE_SIZE_KEY_STEP'] if size < 3
                            else numbers['XP4_IMAGE_SIZE_KEY_LARGE']) + NATIVE_3_2
                kept = [key_of(size) for size in kept_sizes]
                self.assertEqual(int(fact['property'], 0), numbers['XP4_IMAGE_SIZE_PROPERTY'])
                self.assertEqual(sorted(kept), sorted(fact['keep']))
                self.assertEqual([key_of(size) for size in stock_hidden_sizes], fact['stock_hidden'])


if __name__ == '__main__':
    unittest.main()
