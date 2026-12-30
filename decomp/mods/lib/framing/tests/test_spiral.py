"""Golden spiral geometry, including the joins that distinguish it from scallops."""
import importlib.util
import math
from pathlib import Path
import unittest

DIRECTORY = Path(__file__).resolve().parents[1]
ROOT = DIRECTORY.parents[3]
from tools.walkthroughs.framing.outcomes import _golden_spiral_construction

spec = importlib.util.spec_from_file_location('framing_icons', DIRECTORY / 'icons.py')
icons = importlib.util.module_from_spec(spec)
spec.loader.exec_module(icons)
guide_spec = importlib.util.spec_from_file_location(
    'canvas_spirals', DIRECTORY.parent / 'stock-display/camera/canvas-guides/spirals.py')
canvas = importlib.util.module_from_spec(guide_spec)
guide_spec.loader.exec_module(canvas)


def turns(vector):
    """The stroke's quarter turns: (start, control, control, end) per cubic."""
    strokes = [path for path in vector.paths if path.flags == 1]
    assert len(strokes) == 1
    assert strokes[0].segments[0] == 2 and set(strokes[0].segments[1:]) == {12}
    coordinates = strokes[0].coordinates
    points = list(zip(coordinates[::2], coordinates[1::2]))
    return [tuple(points[index:index + 4]) for index in range(0, len(points) - 1, 3)]


def at(cubic, t):
    p0, p1, p2, p3 = cubic
    weights = ((1 - t) ** 3, 3 * (1 - t) ** 2 * t, 3 * (1 - t) * t * t, t ** 3)
    return tuple(sum(w * point[axis] for w, point in zip(weights, cubic)) for axis in (0, 1))


def curve(vector):
    """The quarter turns sampled as the construction is: ends and midpoints."""
    points = []
    for cubic in turns(vector):
        points += ([cubic[0]] if not points else []) + [at(cubic, 0.5), cubic[3]]
    return points


class SpiralTests(unittest.TestCase):
    def test_every_rotation_and_mirror_winds_without_cusps(self):
        for rotation in range(4):
            for mirror in (False, True):
                with self.subTest(rotation=rotation, mirror=mirror):
                    cubics = turns(icons.golden_spiral_guide(640, 396, rotation, mirror))
                    self.assertGreater(len(cubics), 9)  # includes the inner turns
                    cross = lambda a, b: a[0] * b[1] - a[1] * b[0]
                    vector = lambda a, b: (b[0] - a[0], b[1] - a[1])
                    signs = []
                    for cubic in cubics:
                        signs.append(cross(vector(cubic[0], cubic[1]), vector(cubic[2], cubic[3])))
                    # Every turn bends the same way.
                    self.assertTrue(all(sign * signs[0] > 0 for sign in signs))
                    for outer, inner in zip(cubics, cubics[1:]):
                        # The join is smooth: incoming and outgoing tangents are collinear
                        # and point the same way. The old arcs reversed there (a cusp).
                        incoming, outgoing = vector(outer[2], outer[3]), vector(inner[0], inner[1])
                        self.assertEqual(outer[3], inner[0])
                        self.assertAlmostEqual(cross(incoming, outgoing) / (math.hypot(*incoming) * math.hypot(*outgoing)),
                                               0, delta=1e-6)
                        self.assertGreater(incoming[0] * outgoing[0] + incoming[1] * outgoing[1], 0)

    def test_each_quarter_turn_shrinks_by_the_golden_ratio(self):
        phi = (1 + math.sqrt(5)) / 2
        cubics = turns(icons.golden_spiral_guide(640, 640 / phi))
        chords = [math.dist(cubic[0], cubic[3]) for cubic in cubics]
        for outer, inner in zip(chords, chords[1:]):
            self.assertAlmostEqual(outer / inner, phi, delta=0.0001)
        # First arc bows toward the outer corner; the old arc bows inward.
        middle = at(cubics[0], 0.5)
        self.assertGreater(middle[0], 500)
        self.assertGreater(middle[1], 250)

    def test_four_landscape_guides_match_independent_tangent_construction(self):
        for position, (rotation, mirror) in enumerate(((0, False), (0, True), (2, True), (2, False))):
            with self.subTest(position=position):
                actual = curve(icons.golden_spiral_guide(640, 396, rotation, mirror))
                _, expected = _golden_spiral_construction(position)
                # The construction samples each quarter turn 12 times; compare its
                # ends exactly and its midpoints within the cubic's 0.027% of the radius.
                expected = expected[::6]
                self.assertEqual(len(actual), len(expected))
                for index, (point, reference) in enumerate(zip(actual, expected)):
                    self.assertLess(math.dist(point, reference), 0.0001 if index % 2 == 0 else 0.15)

    def test_named_resources_preserve_circles_and_transpose_for_portrait(self):
        resources = dict(icons.resources())
        guides = dict(canvas.spirals())
        phi = (1 + math.sqrt(5)) / 2
        for position in ('bottom_left', 'bottom_right', 'top_left', 'top_right'):
            with self.subTest(position=position):
                landscape = [p for cubic in turns(guides[f'FM_CanvasGuides_spiral_{position}_landscape']) for p in cubic]
                portrait = [p for cubic in turns(guides[f'FM_CanvasGuides_spiral_{position}_portrait']) for p in cubic]
                glyph = [p for cubic in turns(resources[f'shape_golden_spiral_{position}_icon']) for p in cubic]
                for (x, y), turned, small in zip(landscape, portrait, glyph):
                    self.assertAlmostEqual(turned[0] / 396, y / 396, delta=0.000001)
                    self.assertAlmostEqual(turned[1] / 640, x / 640, delta=0.000001)
                    self.assertAlmostEqual((small[0] - 2) / 35, x / 640, delta=0.000001)
                    self.assertAlmostEqual((small[1] - 7) / 22, y / 396, delta=0.000001)
                stretch = lambda point: (point[0], point[1] * (640 / phi) / 396)
                cubics = [tuple(map(stretch, cubic))
                          for cubic in turns(guides[f'FM_CanvasGuides_spiral_{position}_landscape'])]
                for cubic in cubics:
                    # Equal-angle halves of a circular quarter turn have
                    # equal chords; a stretched ellipse fails this check.
                    middle = at(cubic, 0.5)
                    self.assertAlmostEqual(math.dist(cubic[0], middle), math.dist(middle, cubic[3]), delta=0.0001)
                chords = [math.dist(cubic[0], cubic[3]) for cubic in cubics]
                for outer, inner in zip(chords, chords[1:]):
                    self.assertAlmostEqual(outer / inner, phi, delta=0.0001)

    def test_dividers_are_one_nonzero_path(self):
        guide = icons.golden_spiral_guide(640, 396)
        fills = [path for path in guide.paths if path.flags == 2]
        self.assertEqual(len(fills), 1)
        self.assertEqual(fills[0].words[6], icons.FILL)
        self.assertEqual(len(guide.serialize()), 1040)  # 2,724 as 133 lines and 15 paths


if __name__ == '__main__':
    unittest.main()
