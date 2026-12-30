"""Completed recipe reads wait for SD DMA without hiding invalid documents."""
from importlib import import_module
import json
from types import SimpleNamespace
import unittest

from tools.emulator.prepare.card import CardBusy, InvalidFile
from tools.walkthroughs.target import selected


with selected('x70-110', ('recipes',)):
    read_json = import_module('decomp.mods.film-sims.walkthroughs.custom_profile')._read_json


class RecipeReadTests(unittest.TestCase):
    def test_pending_sd_transfer_retries_before_validating_saved_contents(self):
        values = iter((CardBusy('transfer'), b'{"film_simulation":"Velvia"}'))
        paths = []
        def read(path):
            paths.append(path)
            value = next(values)
            if isinstance(value, Exception):
                raise value
            return value
        def wait(predicate, description, *, seconds):
            self.assertFalse(predicate())
            self.assertTrue(predicate())
        camera = SimpleNamespace(card_file=read, wait_until=wait)
        self.assertEqual(read_json(camera, 'FUJIMOD/RECIPES/C1.JSN'),
                         dict(film_simulation='Velvia'))
        self.assertEqual(paths, ['FUJIMOD/RECIPES/C1.JSN']*2)

    def test_invalid_file_and_invalid_json_still_fail(self):
        for value, error in ((InvalidFile('missing'), InvalidFile),
                             (b'{invalid', json.JSONDecodeError)):
            with self.subTest(value=value):
                def read(path):
                    if isinstance(value, Exception):
                        raise value
                    return value
                camera = SimpleNamespace(card_file=read,
                    wait_until=lambda predicate, description, **kwargs: predicate())
                with self.assertRaises(error):
                    read_json(camera, 'FUJIMOD/RECIPES/C1.JSN')


if __name__ == '__main__':
    unittest.main()
