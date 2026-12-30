"""Persistent facts contain reusable values and the strongest observed execution mode."""

CONFIRMATION_MODES = ('strict', 'discovery')


def fact(value, locator, absent=None):
    """One fact, or a verified absence record when nothing can carry a value.

    An absence is evidence about the image (a scan that rules the value out),
    not a substitute value: it stays null and consumers fall back to the
    registered body instead of inventing one.
    """
    item = dict(value=value, locator=locator, emulator_confirmed=False)
    if absent is not None:
        if value is not None:
            raise ValueError('A located fact cannot also be recorded as absent')
        item['absent'] = absent
    return item


def is_fact(item):
    """True when item has the shape `fact` writes, with a recorded confirmation mode."""
    return (isinstance(item, dict)
            and set(item) - {'absent'} == {'value', 'locator', 'emulator_confirmed'}
            and isinstance(item['locator'], str) and bool(item['locator'])
            and (item['emulator_confirmed'] is False or item['emulator_confirmed'] in CONFIRMATION_MODES)
            and ('absent' not in item or (item['value'] is None and item['emulator_confirmed'] is False)))


def confirm_fact(item, mode, previous=None):
    if mode not in CONFIRMATION_MODES:
        raise ValueError('Unknown confirmation execution mode')
    if item['value'] is None:
        raise ValueError('Cannot confirm an unresolved fact')
    old = previous if previous is not None else item
    item['emulator_confirmed'] = ('strict' if old['value'] == item['value']
                                  and old['emulator_confirmed'] == 'strict' else mode)
    return item


def merge_changes(before, current, observed):
    """Merge this run's changed facts while preserving concurrent discoveries."""
    from copy import deepcopy
    for key in ('format_version','firmware_id','firmware_sha256'):
        if before[key]!=current[key] or before[key]!=observed[key]:
            raise ValueError('Facts changed firmware identity during execution')
    from ..private_facts import require_legacy
    # The freeze refuses new names; observations of names the document holds still merge.
    require_legacy(set(observed['facts']) - set(current['facts']) - set(before['facts']), observed['firmware_id'])
    merged=deepcopy(current)
    for name,item in observed['facts'].items():
        previous=before['facts'].get(name)
        if item==previous:continue
        existing=current['facts'].get(name)
        if (existing!=previous and existing!=item
                and (existing is None or existing['value']!=item['value'])):
            raise ValueError('Concurrent fact changed its value: '+name)
        concurrent_same_value=(existing is not None and existing!=previous
                               and existing['value']==item['value'])
        value=deepcopy(existing if concurrent_same_value else item)
        mode=item['emulator_confirmed']
        if mode in CONFIRMATION_MODES and existing is not None:
            confirm_fact(value,mode,previous=existing)
        merged['facts'][name]=value
    return merged
