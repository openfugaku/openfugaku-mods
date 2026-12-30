"""Film icons come from our own SVG drawings, never from firmware artwork (#187, #188)."""
import ast
import builtins
import io
from pathlib import Path
import unittest
import xml.etree.ElementTree as ET

HERE = Path(__file__).resolve().parent
from decomp.mods.lib.films import film_svg  # noqa: E402
from tools import gvff_from_svg  # noqa: E402
from tools.gvff import GVFF, render  # noqa: E402


# The films with X-Processor Pro artwork (xt20-icons), which adds the menu badge.
BADGE_SLUGS = ['eterna', 'classic-neg', 'bleach-bypass', 'nostalgic-neg', 'reala-ace', 'neutral', 'warm-chrome']
ICONS = ([(slug, style) for slug in film_svg.SLUGS for style in film_svg.SIZES]
         + [('warm-chrome', style) for style in film_svg.SIZES]
         + [(slug, 'badge') for slug in BADGE_SLUGS])


class NoFirmwareRead(unittest.TestCase):
    def test_compiles_with_firmware_unreadable(self):
        real_open = builtins.open
        firmware = (film_svg.ROOT / 'firmware').resolve()

        def guarded(file, *args, **kwargs):
            if isinstance(file, (str, Path)) and Path(file).resolve().is_relative_to(firmware):
                raise AssertionError(f'film icons read firmware: {file}')
            return real_open(file, *args, **kwargs)
        builtins.open = io.open = guarded
        try:
            icons = {key: film_svg.compile_icon(*key) for key in ICONS}
        finally:
            builtins.open = io.open = real_open
        self.assertEqual(len(icons), len(ICONS))

    def test_generator_does_not_extract_or_cut_stock_artwork(self):
        tree = ast.parse((HERE / 'generate.py').read_text())
        imported = {alias.name for node in ast.walk(tree) if isinstance(node, ast.Import) for alias in node.names}
        self.assertNotIn('film_icons', imported)
        calls = {f'{node.func.value.id}.{node.func.attr}' for node in ast.walk(tree)
                 if isinstance(node, ast.Call) and isinstance(node.func, ast.Attribute)
                 and isinstance(node.func.value, ast.Name)}
        self.assertNotIn('ui_assets.extract', calls)
        self.assertNotIn('ui_assets.vectors', calls)
        self.assertIn('film_svg.generate', calls)

    def test_sources_are_plain_svg_paths(self):
        self.assertEqual(sorted(film_svg.path(*key).name for key in ICONS),
                         sorted(path.name for path in film_svg.ICONS.glob('*.svg')))
        for slug, style in ICONS:
            root = ET.parse(film_svg.path(slug, style)).getroot()
            ids = [e.get('id') for e in root if e.tag.endswith('path')]
            self.assertEqual(ids, ['plate', 'canister'], (slug, style))


class Geometry(unittest.TestCase):
    icons = {key: film_svg.compile_icon(*key) for key in ICONS}

    def test_records_and_palette_keys(self):
        for (slug, style), (width, height, blob) in self.icons.items():
            vector = GVFF.parse(blob)
            self.assertEqual(tuple(int(v) for v in vector.size), (width, height))
            plate, canister = vector.paths
            self.assertEqual(plate.words[4], gvff_from_svg.PLATE_KEY)
            self.assertEqual((canister.words[3], canister.words[4]), (gvff_from_svg.OUTLINE_KEY, gvff_from_svg.INK_KEY))
            self.assertEqual(len(vector.paints), 3)

    def test_on_half_unit_grid_and_inside_tile(self):
        for (slug, style), (width, height, blob) in self.icons.items():
            coords = GVFF.parse(blob).paths[1].coordinates
            for value in coords:
                self.assertEqual(value * 2, round(value * 2), (slug, style))
            xs, ys = coords[0::2], coords[1::2]
            self.assertTrue(0 <= min(xs) and max(xs) <= width and 0 <= min(ys) and max(ys) <= height)

    def test_lettering_is_cut_and_every_icon_differs(self):
        for style in film_svg.STYLE_SIZES:
            seen = {}
            for slug in [slug for slug, drawn in ICONS if drawn == style]:
                vector = GVFF.parse(self.icons[slug, style][2])
                image = render(vector, scale=2, background=(0, 0, 0, 255)).convert('RGB').tobytes()
                self.assertFalse(image in seen, f'{slug} draws like {seen.get(image)}')
                seen[image] = slug
                # Canister contour, sprocket holes and at least one letter cut.
                self.assertGreater(vector.paths[1].segments.count(2), 4, (slug, style))


if __name__ == '__main__':
    unittest.main()
