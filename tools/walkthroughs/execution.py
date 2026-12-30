"""Walkthrough execution qualification, independent of release/debug build mode.

Read existing board/checkpoint provenance; never change or reclassify it.
"""
from copy import deepcopy


QUALIFYING = ('strict', 'camera')


def checked(value, mode=None):
    """Require qualifying provenance: strict emulator execution, or `camera`, a run on a physical camera
    over USB. Camera provenance applies the same rules and adds `physical`: the USB transport and a
    passed build identity check. `mode` demands one of the two."""
    found = value.get('execution_mode') if isinstance(value, dict) else None
    if found not in QUALIFYING or mode is not None and found != mode:
        raise ValueError('Walkthroughs require explicit strict execution provenance')
    if value.get('substitutions') != [] or value.get('continuations') != []:
        raise ValueError('Strict walkthroughs refuse substitutions and continuations')
    if found == 'camera':
        physical = value.get('physical')
        if (not isinstance(physical, dict) or physical.get('transport') != 'usb'
                or physical.get('build_verified') is not True):
            raise ValueError('Camera walkthroughs require USB transport and a verified build identity')
    origin = value.get('started_from')
    if (not isinstance(origin, dict) or origin.get('execution_mode') != found
            or origin.get('kind') not in ('cold', 'checkpoint')
            or found == 'camera' and origin.get('kind') != 'cold'):
        raise ValueError('Walkthrough requires a strict cold or checkpoint origin')
    records = origin.get('ancestry')
    if not isinstance(records, list):
        raise ValueError('Walkthrough checkpoint ancestry must be explicit')
    for record in records:
        if (not isinstance(record, dict) or record.get('execution_mode') != found
                or record.get('substitutions') != [] or record.get('continuations') != []):
            raise ValueError('Strict walkthrough refuses discovery/substitution checkpoint ancestry')
    return value




def observe(board):
    """Observe current construction and discovery policy before checking strictness."""
    mode = 'discovery' if getattr(board, 'discovery', False) else 'strict'
    ancestry = []
    substitutions, continuations = [], []
    for name in ('_probe_hero_path', '_discovery_hero_path'):
        hero = getattr(board, name, None)
        if hero is not None:
            continuations.append(dict(policy=name, report=deepcopy(hero.report())))
    factory = getattr(board, '_factory_options', None)
    if factory is None:
        # Native graph boards declare their current policy directly.
        if getattr(board, 'execution_policy', None) != 'exact':
            mode = 'discovery'
    elif factory.get('discovery'):
        mode = 'discovery'
    return dict(execution_mode=mode, substitutions=substitutions, continuations=continuations,
        started_from=dict(kind='cold', execution_mode=mode, ancestry=ancestry))


def checkpoint_origin(execution):
    checked(execution)
    return dict(kind='checkpoint', execution_mode=execution['execution_mode'],
        ancestry=deepcopy([*execution['started_from']['ancestry'],
            {key:execution[key] for key in ('execution_mode','substitutions','continuations')}]))
