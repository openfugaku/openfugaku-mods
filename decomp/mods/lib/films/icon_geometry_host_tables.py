"""Host generator: the shared-geometry tables of every film_svg icon (no firmware)."""
import argparse
import json
from pathlib import Path

from decomp.mods.lib.films import film_icon_geometry, film_svg
from decomp.mods.lib.films.generate import RESTYLED_SLUGS


def groups():
    """generate.py's two groups over every film_svg icon, by film_svg slug."""
    result = {'film_icon_group_catalog': [], 'film_icon_group_stock': []}
    for (slug, style), (_, _, blob) in film_svg.generate().items():
        group = 'film_icon_group_stock' if slug in RESTYLED_SLUGS else 'film_icon_group_catalog'
        result[group].append((f'film_icon_{style}_{slug.replace("-", "_")}', style, blob))
    return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    for option in ('--out', '--inputs'):
        parser.add_argument(option, type=Path, required=True)
    parser.add_argument('--target')
    args = parser.parse_args()
    tables = film_icon_geometry.plan(groups())
    (args.out / 'film_icon_tables.c').write_text('\n'.join(film_icon_geometry.render_c(tables)) + '\n')
    args.inputs.write_text(json.dumps({str(path): 'film icon artwork'
                                       for path in sorted(film_svg.ICONS.glob('*.svg'))}))
