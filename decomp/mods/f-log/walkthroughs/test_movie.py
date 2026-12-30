"""Recording image bounds follow the programmed visible-video rectangle."""
import unittest
from importlib import import_module

_movie_rectangle = import_module('decomp.mods.f-log.walkthroughs.movie')._movie_rectangle


class MovieRectangleTests(unittest.TestCase):
    def test_programmed_clip_selects_visible_rows_independently_of_pixel_color(self):
        state = dict(width=720,height=480,stride=1440,
            clip_rectangle=dict(x=0,y=37,width=720,height=405))
        self.assertEqual(_movie_rectangle(state), (0,37,720,405))

    def test_full_allocation_or_rounded_dma_cannot_supply_the_display_clip(self):
        for y,height in ((0,480),(36,408)):
            with self.subTest(y=y,height=height), self.assertRaisesRegex(AssertionError, 'display clip'):
                _movie_rectangle(dict(width=720,height=480,stride=1440,
                    clip_rectangle=dict(x=0,y=y,width=720,height=height)))
