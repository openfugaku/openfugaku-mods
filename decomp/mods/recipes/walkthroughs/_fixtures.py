"""Legitimate SD documents for the custom settings v3 guides.

Files live in FUJIMOD/CSETTING (new files) and FUJIMOD/RECIPES (legacy
files). The catalog is populated by the native boot listing; guides never
write parsed catalogs, caches or slot maps.
"""
from tools.walkthroughs.card_json import card_json
import json

from decomp.mods.recipes.import_recipe import file_document


CATALOG_CAPACITY = 255
FILMS = (('Provia', 0), ('Velvia', 3), ('Astia', 1),
         ('Classic Chrome', 13), ('Pro Neg. Hi', 12),
         ('Pro Neg. Std', 11), ('Monochrome STD', 7))
AUTHORS = ('Walkthrough fixture', 'Second fixture', None)
MONO_FILMS = ('Monochrome STD', 'Monochrome Yellow', 'Monochrome Red',
              'Monochrome Green', 'Sepia')


def document(index, name=None, protected=False, **settings):
    """One recipe file; `settings` are flat (import_recipe.file_document)."""
    film, _ = FILMS[index % len(FILMS)]
    result = {'v': 1, 'name': name or ('Kodachrome 64' if index == 3 else f'Recipe {index + 1:02d}'),
              'description': f'Card setting {index + 1:02d}',
              'film_simulation': film, 'iso': (200, 400, 800)[index % 3],
              'dynamic_range': 'dr100', 'white_balance': 'auto',
              'white_balance_red': 0, 'white_balance_blue': 0,
              'highlight': 0, 'shadow': 0, 'color': 0,
              'sharpness': 0, 'high_iso_nr': 0}
    if AUTHORS[index % len(AUTHORS)]:
        result['author'] = AUTHORS[index % len(AUTHORS)]
    if protected:
        result['protected'] = True
    return file_document({**result, **settings})


def filename(index, legacy=False):
    return f'{"REC" if legacy else "CS"}{index:05d}.JSN'


def files(count=7, *, folder='CSETTING', legacy_count=0, names=None):
    if count < 7:
        raise ValueError('The seven favorites need seven real setting files')
    result = {}
    for index in range(count):
        result[f'FUJIMOD/{folder}/{filename(index)}'] = json.dumps(
            document(index, names[index] if names else None), separators=(',', ':')).encode('ascii')
    for index in range(legacy_count):
        result[f'FUJIMOD/RECIPES/{filename(index, True)}'] = json.dumps(
            document(index, names[index] if names else None), separators=(',', ':')).encode('ascii')
    slots = {f'c{slot}': filename(slot - 1) for slot in range(1, 8)}
    settings = {'recipes': {**slots, 'current': filename(0), 'auto_update': False},
                'recipe_marks': {'hidden': ''}}
    result['FUJIMOD/SETTINGS.JSN'] = json.dumps(settings).encode('ascii')
    return result


FULL_CARD = files(CATALOG_CAPACITY)
WRITABLE_CARD = files(7)
LIBRARY_CARD = files(10)
LEGACY_CARD = files(7, folder='RECIPES')
PROTECTED_CARD = files(7)
PROTECTED_CARD[f'FUJIMOD/CSETTING/{filename(1)}'] = json.dumps(
    document(1, protected=True), separators=(',', ':')).encode('ascii')

SPARSE_FAVORITES = files(7)
SPARSE_FAVORITES['FUJIMOD/SETTINGS.JSN'] = json.dumps(
    {'recipes': {'c1': filename(0), 'current': filename(0), 'auto_update': False},
     'recipe_marks': {'hidden': ''}}).encode('ascii')



def loading_card():
    """A full catalog whose seven favorites differ in every picture setting Q
    shows, with SETTINGS.JSN's cached favorite names. Q lists C1..C7 by those
    names from REC on; each favorite's recipe is cached only once the boot
    listing has read it."""
    card = files(CATALOG_CAPACITY)
    for index in range(7):
        path = f'FUJIMOD/CSETTING/{filename(index)}'
        recipe = document(index, iso=(800, 1600, 3200)[index % 3],
                          dynamic_range=('dr100', 'dr200', 'dr400')[index % 3],
                          highlight=index % 5 - 2, shadow=2 - index % 5, color=index % 5 - 2,
                          sharpness=2 - index % 4, high_iso_nr=index % 5 - 2)
        card[path] = json.dumps(recipe, separators=(',', ':')).encode('ascii')
    settings = card_json(card['FUJIMOD/SETTINGS.JSN'])
    settings['recipes']['names'] = [dict(file=filename(index), name=document(index)['name'])
                                    for index in range(7)]
    card['FUJIMOD/SETTINGS.JSN'] = json.dumps(settings).encode('ascii')
    return card

def preloaded_card():
    """The optional preloaded recipe set, with the seven names that sort last
    as favorites so BY NAME lists the rest from the top. The reel starts
    without a selected recipe and applies its first recipe from this list."""
    from pathlib import Path
    folder = Path(__file__).parents[1]/'optional/preloaded/FUJIMOD/RECIPES'
    recipes = {path.name: card_json(path.read_bytes())['name'] for path in folder.glob('*.JSN')}
    ordered = sorted(recipes, key=lambda file: (recipes[file].lower(), file))
    slots = {f'c{slot}': file for slot, file in enumerate(ordered[-7:], 1)}
    settings = {'recipes': {**slots, 'auto_update': False},
                'recipe_marks': {'hidden': ''}}
    result = {f'FUJIMOD/RECIPES/{file}': (folder/file).read_bytes() for file in sorted(recipes)}
    result['FUJIMOD/SETTINGS.JSN'] = json.dumps(settings).encode('ascii')
    return result


PRELOADED_CARD = preloaded_card()
