"""Write the header of a recipe's stock setting ids for one X-Processor 4 body.

recipes/xp4/fields.c applies a recipe through setp_apply_row(property, row), and the property numbers
(UI_SETP_*) differ per body: the X-T3 5.11's film simulation 0x2fc is CMD_DIAL on the X-E4 2.01.
property_ids.json names the stock setting behind each property macro of fields.c and lists the
bodies that have ids. For the body being built this writes recipes_xp4_ids.generated.h, taking the
ids from the firmware's menu_setting_names fact, or from the body's pinned ids when its firmware has
no such fact. A field the body "skips" gets no macro, only its reason: fields.c applies it only
#ifdef its macro (SKIPPABLE). A body without ids is refused; it is in recipes' "unported".
"""
import argparse
from hashlib import sha256
import json
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[5]
TABLE = HERE / 'property_ids.json'
HEADER = 'recipes_xp4_ids.generated.h'
# pinned: ids for a firmware without a menu_setting_names fact, with their evidence. added_films: the
# film-sims added films in the body's choice-key order (from FILM_BODY_FIRST) and its evidence.
# defines: {macro: value} fields.c switches on (RX_*, RECIPES_XP4_*).
# skip: {macro: why the target does not apply that field}. evidence: what shows the ids and values hold.
TARGET_KEYS = {'pinned', 'evidence', 'added_films', 'skip', 'fields', 'defines'}
# The films film-sims adds on some body, by their FILM_BODY_NAMES name: the code a recipe gives them (lib/recipe-codes).
ADDED_FILMS = {'classic_neg': 'FM_RECIPE_FILM_CLASSIC_NEGATIVE', 'bleach_bypass': 'FM_RECIPE_FILM_ETERNA_BLEACH',
               'nostalgic_neg': 'FM_RECIPE_FILM_NOSTALGIC_NEGATIVE', 'reala_ace': 'FM_RECIPE_FILM_REALA_ACE',
               'neutral': 'FM_RECIPE_FILM_NEUTRAL', 'positive_film': 'FM_RECIPE_FILM_POSITIVE_FILM'}
# The fields fields.c applies only #ifdef their macro.
SKIPPABLE = {'P_KELVIN'}


def table():
    return json.loads(TABLE.read_text())


def facts_path(firmware_id):
    from tools import firmware_registry
    from tools import stock_facts
    return stock_facts.firmware_file(firmware_registry.load(firmware_id), 'facts.json')


def fact_names(firmware_id):
    """{UI_SETP name: id} from the firmware's menu_setting_names fact, or None when it has none."""
    facts = json.loads(facts_path(firmware_id).read_text())['facts']
    return (facts.get('menu_setting_names') or {}).get('value')


def target_fields(target, spec=None):
    spec = table() if spec is None else spec
    return dict(spec['fields'], **spec['targets'][target].get('fields', {}))


def target_ids(target, spec=None):
    """({UI_SETP name: id} for every field, where the ids come from) for one firmware id."""
    spec = table() if spec is None else spec
    wanted = list(target_fields(target, spec).values())
    if len(set(wanted)) != len(wanted):
        raise ValueError('property_ids.json: two fields name the same setting')
    source = spec['targets'][target]
    unknown = set(source) - TARGET_KEYS
    if unknown:
        raise ValueError(f'{target}: unknown keys ' + ', '.join(sorted(unknown)))
    added = source.get('added_films')
    if added is not None:
        if not isinstance(added, dict) or set(added) - {'order', 'evidence'}:
            raise ValueError(f'{target}: added_films needs order and evidence')
        if not added.get('evidence'):
            raise ValueError(f'{target}: added_films needs its evidence')
        if not added.get('order'):
            raise ValueError(f'{target}: added_films needs its order')
        unknown = set(added['order']) - set(ADDED_FILMS)
        if unknown:
            raise ValueError(f'{target}: unknown added films ' + ', '.join(sorted(unknown)))
    for macro, reason in source.get('skip', {}).items():
        if macro not in SKIPPABLE:
            raise ValueError(f'{target}: fields.c cannot skip {macro} (skippable: {", ".join(sorted(SKIPPABLE))})')
        if not reason:
            raise ValueError(f'{target}: skipping {macro} needs its reason')
    names = fact_names(target)
    if 'pinned' in source:
        if names is not None:
            raise ValueError(f'{target} has a menu_setting_names fact; take its ids from the fact')
        if not source.get('evidence'):
            raise ValueError(f'{target}: pinned ids need their evidence')
        ids = {name: int(value, 16) for name, value in source['pinned'].items()}
        origin = f'the ids pinned there ({target} has no menu_setting_names fact)'
    else:
        if names is None:
            raise ValueError(f'{target} has no menu_setting_names fact; pin its ids with their evidence')
        ids = {name: names[name] for name in wanted if name in names}
        origin = f'the menu_setting_names fact of {target}'
    if set(ids) != set(wanted):
        raise ValueError(f'{target}: no id for ' + ', '.join(sorted(set(wanted) - set(ids))))
    if len(set(ids.values())) != len(ids):
        raise ValueError(f'{target}: two settings share an id')
    return ids, origin


def render(target, spec=None):
    spec = table() if spec is None else spec
    ids, origin = target_ids(target, spec)
    fields = target_fields(target, spec)
    defines = spec['targets'][target].get('defines', {})
    width = max(len(macro) for macro in fields)
    skip = spec['targets'][target].get('skip', {})
    added = (spec['targets'][target].get('added_films') or {}).get('order', [])

    def define(macro, name):
        if macro in skip:
            return f'/* {macro} ({name} {ids[name]:#x}) is not applied: {skip[macro]} */'
        return f'#define {macro.ljust(width)} {f"{ids[name]:#x}u":<6} /* {name} */'

    lines = [
        f'/* The setting ids (UI_SETP_*) recipes/xp4/fields.c applies on {target}. Generated by',
        f' * decomp/mods/lib/stock-settings/xp4/recipe-ids/generate.py from property_ids.json and {origin}. */',
        '#ifndef RECIPES_XP4_IDS_GENERATED_H',
        '#define RECIPES_XP4_IDS_GENERATED_H',
        '',
        *(define(macro, name) for macro, name in fields.items()),
        *([''] + [f'#define {macro} {value}' for macro, value in defines.items()] if defines else []),
        '',
        *(['/* The added films of film-sims, from its first choice key on (property_ids.json added_films). */',
           '#define RECIPES_XP4_ADDED_FILMS \\',
           *(f'    {ADDED_FILMS[slug]}' + (', \\' if n + 1 < len(added) else '') for n, slug in enumerate(added)), '']
          if added else []),
        '#endif',
        '',
    ]
    return '\n'.join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--target', type=Path, required=True)
    parser.add_argument('--inputs', type=Path, required=True)
    args = parser.parse_args()
    firmware_id = json.loads(args.target.read_text())['firmware']
    try:
        spec = table()
        if firmware_id not in spec['targets']:
            raise ValueError(f'{firmware_id}: no recipe setting ids: list it in property_ids.json, '
                             "or in recipes' unported")
        text = render(firmware_id, spec)
        inputs = {str(path.relative_to(ROOT)): sha256(path.read_bytes()).hexdigest()
                  for path in (TABLE, facts_path(firmware_id))}
    except (OSError, ValueError, KeyError) as error:
        sys.stderr.write(json.dumps(dict(kind='target-input', message=str(error))))
        return 78
    args.out.mkdir(parents=True, exist_ok=True)
    (args.out / HEADER).write_text(text)
    args.inputs.write_text(json.dumps(inputs, sort_keys=True, indent=2) + '\n')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
