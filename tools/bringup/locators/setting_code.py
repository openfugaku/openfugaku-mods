"""Name settings that no menu row opens by the order stock code accesses them.

A body without setting-name strings (X20 1.03) has settings that its menus
never show: the clock-set flag, the exposure compensation value, the time zone
the GPS uses. The same stock routine accesses them on each generation, between
settings the menu captions name. Each rule below names one run of accesses in
the reference. It holds only when the target has that run exactly once, and the
reference itself reads back its own names from it.
"""
from collections import namedtuple

from .menu_layout import accessor

GETTER = 'ui_setting_get_current_profile_value_forward'
SETTER = 'ui_setting_set_current_profile_value_forward'
# function: the stock routine, or None for the one routine holding the run.
# whole: the run is every access the routine makes.
# value: the constant written to the unnamed settings.
Rule = namedtuple('Rule', 'function access before names after whole value', defaults=(False, None))
RULES = (
    Rule('ui_frame_choose_first_disabled_setting', GETTER, (),
         ('UI_SETP_LANGUAGE_SET', 'UI_SETP_DATETIME_SET', 'UI_SETP_PERFORMANCE_SET'), (), whole=True),
    Rule('ui_initialize_record_settings', GETTER,
         ('UI_SETP_STILLCOLOR', 'UI_SETP_MF_ASSIST', 'UI_SETP_MF_ASSIST_PEAKING'), ('UI_SETP_EXPOSURE',), ()),
    Rule(None, SETTER, ('UI_SETP_DATE_FORMAT', 'UI_SETP_WORLDSELECT'), ('UI_SETP_GPS_TIME_DEAL',),
         ('UI_SETP_WORLDSIGN', 'UI_SETP_WORLDHOUR', 'UI_SETP_WORLDMINUTES'), value=2),
)


def function(corpus, name):
    """(view, entry) of a named stock routine.

    The names come from the committed function tables whichever index the
    caller has, so the setting names do not depend on a local corpus build.
    """
    from .corpus import CommittedFamilies, Corpus
    named = corpus.cached('setting code names',
                          lambda: Corpus(corpus.entry['id'], families=CommittedFamilies()))
    view, code = accessor(named, name, [])
    return corpus.in_unit(view.unit), code[0].address


def accesses(view, entry, callee):
    """[(setting ID, value argument)] of a routine's calls of one accessor, in address order."""
    return [(args.get('r0'), args.get('r1')) for lo, hi in view.function_ranges(entry)
            for _, target, args in view.call_arguments(lo, hi - lo) if target == callee]


def run(corpus, names, rule):
    """The IDs a rule's unnamed settings have in the corpus, given its named ones."""
    view, callee = function(corpus, rule.access)
    known = [[names[name] for name in part] for part in (rule.before, rule.after)]
    if rule.function:
        view, entry = function(corpus, rule.function)
        entries = {entry}
    else:
        entries = set()
        for site in view.direct_call_sites(callee):
            try:
                entries.add(view.function_at(site)[0])
            except ValueError:
                continue
    size = len(rule.before) + len(rule.names) + len(rule.after)
    found = set()
    for entry in entries:
        calls = accesses(view, entry, callee)
        if rule.whole and len(calls) != size:
            continue
        for start in range(len(calls) - size + 1):
            part = calls[start:start + size]
            middle = part[len(rule.before):size - len(rule.after)]
            ids = [setting for setting, _ in part]
            if (ids[:len(rule.before)] == known[0] and ids[size - len(rule.after):] == known[1]
                    and all(setting is not None for setting, _ in middle)
                    and (rule.value is None or all(value == rule.value for _, value in middle))):
                found.add((entry, start, tuple(setting for setting, _ in middle)))
    if len(found) != 1:
        raise ValueError(f'{len(found)} access runs name {", ".join(rule.names)}')
    return next(iter(found))


def setting_names(target, reference, target_names, reference_names):
    """{name: target ID} for each rule that holds on both bodies."""
    found, refused = {}, {}
    for rule in RULES:
        try:
            _, _, ids = run(reference, reference_names, rule)
            if ids != tuple(reference_names[name] for name in rule.names):
                raise ValueError('Reference access run differs from its setting names')
            entry, start, ids = run(target, target_names, rule)
            taken = set(target_names.values()) | set(found.values())
            if len(set(ids)) != len(ids) or taken & set(ids):
                raise ValueError('Access run reaches a setting that already has a name')
        except (KeyError, ValueError) as error:
            refused[', '.join(rule.names)] = str(error)
            continue
        found.update(zip(rule.names, ids))
        target.diagnostics.append(dict(locator='setting_code.setting_names', names=rule.names,
                                       ids=ids, function=entry, access=start))
    if refused:
        target.diagnostics.append(dict(locator='setting_code.setting_names', refused=refused))
    return found
