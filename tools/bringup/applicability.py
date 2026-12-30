"""Checked per-body mod applicability for EXR Processor II and Milbeaut EV9XES bodies.

A shipped mod that a body cannot run is omitted from that body's build and
reported separately from failures. An option a body cannot expose is omitted
from the mod's option set. Both decisions come from the body layer:

- `body_capabilities.json` records each body's hardware and stock settings
  capacity with the manual, catalog controls and located menu facts behind it.
- `mod_applicability.json` records the mods and options each body lacks.
- An `architecture` record names the instruction sets a mod's code is written
  for. The mod is inapplicable on every body, of any processor, whose
  registered firmware runs none of them (`cpu.arch` in its registry entry).

`check()` rejects an inapplicable record on a body that has the capability, an
option record on a body whose controls expose that option, and a custom-bank
limit that disagrees with the body's menu facts or manual count.

The X70 is the reference product: every shipped mod runs on it with every
option. A mod may leave the X70 out only when the X70's stock firmware already
provides it natively: the mod's own `reference_exception` names that native
equivalent, an X70 `stock_features` entry in `body_capabilities.json` with its
evidence, and gives a reason. No exception covers an option, an architecture
or a processor-wide record, and an exception the X70 does not use is rejected.
"""
from __future__ import annotations

from functools import cache
import json
from pathlib import Path
import tomllib
from tools import catalog_records

ROOT = Path(__file__).resolve().parents[2]
CAPABILITIES = Path(__file__).with_name('body_capabilities.json')
RECORDS = Path(__file__).with_name('mod_applicability.json')
IDENTITIES = ROOT / 'firmware/body-identities.json'
SELECTION = ROOT / 'decomp/mods/fujimod.json'
MODS = ROOT / 'decomp/mods'

REFERENCE = 'x70'
CONTROL = 'control:'
# `key:NAME`: some one control whose press is the stock key NAME, whatever the
# catalog calls it (`key:DELETE` is `delete_button` on the X70, `fn2_button` on
# the X-E2 and X-E2S).
KEY = 'key:'
CAPABILITY_NAMES = frozenset({
    'touchscreen', 'wireless', 'digital_teleconverter', 'custom_banks',
    'viewfinder', 'hot_shoe', 'level_sensor', 'interchangeable_lens',
    'sensor_cfa', 'hdmi', 'lens',
})
CAPABILITY_TYPES = {
    'touchscreen': bool, 'wireless': str, 'digital_teleconverter': bool,
    'custom_banks': int, 'viewfinder': str, 'hot_shoe': bool,
    'level_sensor': bool, 'interchangeable_lens': bool, 'sensor_cfa': str,
    'hdmi': str, 'lens': str,
}


@cache
def identities():
    return json.loads(IDENTITIES.read_text())['bodies']


@cache
def processor_bodies(processor):
    """Registered firmware ids of one processor family by catalog body id."""
    result = {}
    for path in sorted(ROOT.glob('firmware/*/*/firmware.json')):
        entry = json.loads(path.read_text())
        if (entry.get('generation') or {}).get('processor') != processor:
            continue
        body = identities().get(entry['model_slug'], entry['model_slug'])
        result.setdefault(body, []).append(entry['id'])
    return {body: sorted(ids) for body, ids in sorted(result.items())}


def exr2_bodies():
    return processor_bodies('EXR Processor II')


@cache
def capabilities():
    return json.loads(CAPABILITIES.read_text())['bodies']


@cache
def records():
    return json.loads(RECORDS.read_text())['mods']


@cache
def platforms():
    """Mods a whole processor family cannot run, keyed by platform name."""
    return json.loads(RECORDS.read_text()).get('platforms', {})


@cache
def selection():
    return tuple(json.loads(SELECTION.read_text())['mods'])


@cache
def omitted(firmware):
    """Shipped mods the FujiMod selection leaves out of this firmware's build."""
    entry = json.loads(SELECTION.read_text()).get('omitted', {}).get(firmware, {})
    return frozenset(entry.get('mods', ()))


@cache
def controls(body):
    return json.loads((catalog_records.body_directory(body) / 'controls.json').read_text())['controls']


def key_control(body_controls, name):
    """The id of the one control whose press is the stock key `name`, whatever
    the catalog calls it. None when no single control has that press."""
    found = [key for key, control in body_controls.items()
             if ((control.get('behavior') or {}).get('press') or {}) == {'kind': 'debug_key', 'name': name}]
    return found[0] if len(found) == 1 else None


def delete_control(body_controls, declared=None):
    """The id of the button that deletes pictures: `delete_button` on the X70,
    `fn2_button` on the X-E2 and X-E2S, found by its stock DELETE press.
    `declared` is a target's `delete_control`: the catalog control on a body
    whose delete button presses another stock key in shooting (the X-S10's
    `drive_delete_button`, DRIVE). None when neither names a control."""
    found = key_control(body_controls, 'DELETE')
    if declared is None:
        return found
    if found is not None or declared not in body_controls:
        raise ValueError('delete_control must name a catalog control on a body without a DELETE press')
    return declared


def target_delete_control(firmware_id):
    """The `delete_control` a firmware's mod target declares, or None."""
    from tools.sd_boot.xp4_mods import card_target_name
    path = MODS / 'targets' / f'{card_target_name(firmware_id)}.json'
    return json.loads(path.read_text()).get('delete_control') if path.is_file() else None


def back_control(body_controls):
    """The DISP/BACK button: the one control whose press is the stock DISP_B
    key (`disp_back_button` on most bodies, `display_back_button` on the
    X-S10). None when no single control has that press."""
    return key_control(body_controls, 'DISP_B')


@cache
def declared_options(mod):
    """The option and card names a mod's docs.toml declares."""
    path = MODS / mod / 'docs.toml'
    if not path.is_file():
        return frozenset()
    data = tomllib.loads(path.read_text())
    names = set()
    for feature in data.get('feature', []):
        if isinstance(feature.get('id'), str):
            names.add(feature['id'])
        for control in feature.get('controls') or []:
            if isinstance(control.get('menu'), str):
                names.add(control['menu'])
    for card in data.get('card', []):
        for key in ('id', 'menu'):
            if isinstance(card.get(key), str):
                names.add(card[key])
    return frozenset(names)


def body_id(entry):
    if isinstance(entry, str):
        return entry
    slug = entry.get('model_slug')
    return identities().get(slug, slug)


def stock_feature_present(body, name, body_facts):
    """Whether the body's stock firmware already offers the feature `name`."""
    return name in (body_facts[body].get('stock_features') or {})


def capability_present(body, name, body_facts, controls_of):
    if name.startswith(CONTROL):
        return name[len(CONTROL):] in controls_of(body)
    if name.startswith(KEY):
        return key_control(controls_of(body), name[len(KEY):]) is not None
    value = body_facts[body]['capabilities'].get(name)
    if value is None:
        return False
    if name == 'wireless':
        return value == 'built-in'
    if name == 'viewfinder':
        return value != 'none'
    if name == 'custom_banks':
        return value >= 1
    return bool(value)


@cache
def body_architectures(body):
    """The instruction sets of every registered firmware of this catalog body."""
    found = set()
    for path in sorted(ROOT.glob('firmware/*/*/firmware.json')):
        entry = json.loads(path.read_text())
        if body_id(entry) == body:
            found.add((entry.get('cpu') or {}).get('arch') or 'arm32')
    return frozenset(found)


ARCHITECTURES = frozenset({'arm32', 'aarch64'})


def architecture_decision(body, mod):
    record = (records().get(mod) or {}).get('architecture')
    running = body_architectures(body)
    if not record or not running or running & set(record['runs_on']):
        return None
    return dict(missing=['architecture'], bodies=[body],
                reason=f"{record['reason']} The body runs {' and '.join(sorted(running))}.")


def inapplicable(body, mod):
    decided = architecture_decision(body, mod)
    if decided:
        return decided
    record = records().get(mod)
    if record and 'inapplicable' in record and body in record['inapplicable']['bodies']:
        return record['inapplicable']
    for platform in platforms().values():
        if mod in platform['mods'] and body in processor_bodies(platform['processor']):
            return {'processor': platform['processor'], 'reason': platform['mods'][mod]}
    return None


def partial(body, mod):
    record = records().get(mod)
    if not record:
        return []
    return [item for item in record.get('partial', []) if body in item['bodies']]


def applicable_mods(entry, mods=None):
    """The shipped mods this entry's body runs, preserving the selection order."""
    body = body_id(entry)
    names = selection() if mods is None else mods
    return [name for name in names if inapplicable(body, name) is None]


def check():
    body_facts = capabilities()
    problems = check_bodies(body_facts)
    problems += check_records(records(), body_facts, controls)
    problems += check_platforms(platforms(), records())
    return problems


@cache
def required_mods(mod, body=None):
    """The mods a mod's mod.json lists in requires_mods. On an AArch64 body the
    mod's aarch64 section replaces the list, as decomp.tools.mod.mod_dependencies does."""
    path = MODS / mod / 'mod.json'
    if not path.is_file():
        return ()
    meta = json.loads(path.read_text())
    section = meta.get('aarch64') or {}
    if 'requires_mods' in section and body is not None and 'aarch64' in body_architectures(body):
        return tuple(section['requires_mods'])
    return tuple(meta.get('requires_mods') or ())


def check_platforms(platform_records, mods, requires=required_mods, covered=None, left_out=None):
    problems = []
    shipped = set(selection())
    covered = set(capabilities()) if covered is None else set(covered)
    left_out = omitted if left_out is None else left_out
    for name, platform in sorted(platform_records.items()):
        if not processor_bodies(platform.get('processor')):
            problems.append(f'platform {name}: no registered body has processor {platform.get("processor")!r}')
        restricted = platform.get('mods') or {}
        for mod, reason in sorted(restricted.items()):
            if mod not in shipped:
                problems.append(f'platform {name}: {mod} is not in the shipped FujiMod selection')
            if not isinstance(reason, str) or not reason:
                problems.append(f'platform {name}: {mod} has no reason')
            if REFERENCE in processor_bodies(platform.get('processor')):
                problems.append(f'platform {name}: the X70 reference product cannot be restricted')
        # A mod that requires a mod a body cannot run, or that the body's build leaves out, cannot run there
        # either. On a body with its own capabilities entry it has its own record: restricted on the platform, or
        # left out of the body's FujiMod build with the selection's reason. A missing port is not a restriction.
        for body in sorted(covered & set(processor_bodies(platform.get('processor')))):
            for firmware in registered_bodies().get(body, ()):
                skipped = set(restricted) | set(left_out(firmware))
                for mod in sorted(shipped - skipped):
                    blocked = sorted(set(requires(mod, body)) & skipped)
                    if blocked:
                        problems.append(f'platform {name}: {mod} requires {", ".join(blocked)}, which {firmware} '
                                        f'cannot run; restrict {mod} or leave it out of {firmware} with its own reason')
    return problems


@cache
def registered_bodies():
    """Registered firmware ids of every processor family by catalog body id."""
    result = {}
    for path in sorted(ROOT.glob('firmware/*/*/firmware.json')):
        entry = json.loads(path.read_text())
        body = identities().get(entry['model_slug'], entry['model_slug'])
        result.setdefault(body, []).append(entry['id'])
    return {body: sorted(ids) for body, ids in sorted(result.items())}


def check_bodies(body_facts):
    """Every EXR Processor II and Milbeaut EV9XES body is covered; a body of another
    processor family is covered only when it has its own entry (bodies with the same
    processor do not share features)."""
    problems = []
    required = exr2_bodies() | processor_bodies('Milbeaut EV9XES')
    registered = registered_bodies()
    extra = set(body_facts) - set(registered)
    missing = set(required) - set(body_facts)
    if extra or missing:
        problems.append('body capabilities differ from the registered bodies of the covered processors: '
                        f'extra={sorted(extra)} missing={sorted(missing)}')
    for body in sorted(set(body_facts) & set(registered)):
        entry = body_facts[body]
        expected_controls = (catalog_records.body_directory(body) / 'controls.json').relative_to(ROOT).as_posix()
        if entry.get('controls') != expected_controls:
            problems.append(f'{body}: controls path is not {expected_controls}')
        elif not (ROOT / expected_controls).is_file():
            problems.append(f'{body}: missing {expected_controls}')
        if sorted(entry.get('firmware') or []) != registered[body]:
            problems.append(f'{body}: firmware list {entry.get("firmware")} is not {registered[body]}')
        for path in entry.get('manual') or []:
            if not (ROOT / path).is_file():
                problems.append(f'{body}: missing manual {path}')
        caps = entry.get('capabilities') or {}
        if set(caps) != set(CAPABILITY_TYPES):
            problems.append(f'{body}: capability keys differ: {sorted(set(CAPABILITY_TYPES) - set(caps))} '
                            f'extra {sorted(set(caps) - set(CAPABILITY_TYPES))}')
        for name, kind in CAPABILITY_TYPES.items():
            value = caps.get(name)
            if not isinstance(value, kind) or (kind is int and value < 1):
                problems.append(f'{body}: capability {name} is not a positive {kind.__name__}: {value!r}')
        if isinstance(caps.get('touchscreen'), bool) and (ROOT / expected_controls).is_file():
            touch = any((control.get('behavior') or {}).get('kind') == 'touch'
                        for control in controls(body).values())
            if caps['touchscreen'] != touch:
                problems.append(f'{body}: touchscreen capability disagrees with controls.json')
        if caps.get('sensor_cfa') not in ('xtrans', 'bayer'):
            problems.append(f'{body}: sensor_cfa is not xtrans or bayer')
        if caps.get('wireless') not in ('built-in', 'eye-fi'):
            problems.append(f'{body}: wireless is not built-in or eye-fi')
        if not entry.get('notes'):
            problems.append(f'{body}: no evidence notes')
        for name, evidence in sorted((entry.get('stock_features') or {}).items()):
            if not isinstance(evidence, str) or not evidence.strip():
                problems.append(f'{body}: stock feature {name} has no evidence')
        if fact := entry.get('custom_banks_fact'):
            problems += _check_bank_fact(body, caps, fact)
        elif not entry.get('custom_banks_source'):
            problems.append(f'{body}: custom_banks needs a menu fact or a manual source')
    return problems


def _check_bank_fact(body, caps, fact):
    problems = []
    path = ROOT / fact.get('path', '')
    if not path.is_file():
        return [f'{body}: missing custom-bank facts {fact.get("path")}']
    facts = json.loads(path.read_text()).get('facts') or {}
    nodes = ((facts.get('menu_tree') or {}).get('value') or {}).get('nodes') or {}
    node = nodes.get(str(fact.get('node')))
    if node is None:
        return [f'{body}: custom-bank node {fact.get("node")} is not in {fact["path"]}']
    setting = ((facts.get('menu_setting_names') or {}).get('value') or {}).get(fact.get('setting'))
    if setting is None or node.get('setting') != setting:
        problems.append(f'{body}: custom-bank node {fact.get("node")} is not {fact.get("setting")}')
    if node.get('row_count') != fact.get('value'):
        problems.append(f'{body}: custom-bank menu has {node.get("row_count")} rows, not {fact.get("value")}')
    if fact.get('value') != caps.get('custom_banks'):
        problems.append(f'{body}: custom_banks {caps.get("custom_banks")} disagrees with its fact {fact.get("value")}')
    for key in ('node_sha256', 'children_sha256'):
        if not isinstance(node.get(key), str):
            problems.append(f'{body}: custom-bank node lacks {key}')
    return problems


def check_records(mods, body_facts, controls_of):
    problems = []
    bodies = sorted(body_facts)
    control_keys = {key for body in bodies for key in controls_of(body)}
    shipped = set(selection())

    def known(name):
        if name.startswith(CONTROL):
            return name[len(CONTROL):] in control_keys
        if name.startswith(KEY):
            return any(key_control(controls_of(body), name[len(KEY):]) for body in bodies)
        return name in CAPABILITY_NAMES

    for mod in sorted(mods):
        record = mods[mod]
        # A mod the release leaves out (menu-tap) keeps its record for the day it ships.
        if mod not in shipped and not (SELECTION.parent/mod/'mod.json').is_file():
            problems.append(f'{mod}: not in the shipped FujiMod selection')
        if not any(record.get(key) for key in ('inapplicable', 'partial', 'architecture')):
            problems.append(f'{mod}: record has no inapplicable, partial or architecture entry')
        if 'architecture' in record:
            item = record['architecture']
            runs_on = item.get('runs_on') or []
            if not runs_on or not set(runs_on) <= ARCHITECTURES:
                problems.append(f'{mod}: architecture runs_on {runs_on!r} is not a subset of {sorted(ARCHITECTURES)}')
            if not body_architectures(REFERENCE) & set(runs_on):
                problems.append(f'{mod}: the X70 reference product cannot be restricted')
            if not str(item.get('reason') or '').strip():
                problems.append(f'{mod}: architecture record needs a reason')
        if 'inapplicable' in record:
            item = record['inapplicable']
            missing = item.get('missing') or []
            stock = item.get('stock') or []
            if bool(missing) == bool(stock):
                problems.append(f'{mod}: inapplicable record needs either missing capabilities or stock features')
            unknown_names = [name for name in missing if not known(name)]
            for name in unknown_names:
                problems.append(f'{mod}: unknown missing capability {name}')
            listed = set(item.get('bodies') or [])
            unknown = listed - set(bodies)
            if unknown:
                problems.append(f'{mod}: unknown bodies {sorted(unknown)}')
            if stock and not unknown:
                # The body already offers the mod's feature in stock firmware.
                expected = {body for body in bodies
                            if all(stock_feature_present(body, name, body_facts) for name in stock)}
                if listed - expected:
                    problems.append(f'{mod}: inapplicable on bodies without the stock feature: '
                                    f'{sorted(listed - expected)}')
                if expected - listed:
                    problems.append(f'{mod}: omits bodies with the stock feature: {sorted(expected - listed)}')
            if missing and not unknown_names:
                expected = {body for body in bodies
                            if not all(capability_present(body, name, body_facts, controls_of)
                                       for name in missing)}
                extra = listed - expected
                omitted = expected - listed
                if extra:
                    problems.append(f'{mod}: inapplicable on bodies that have the capability: {sorted(extra)}')
                if omitted:
                    problems.append(f'{mod}: omits bodies without the capability: {sorted(omitted)}')
        for item in record.get('partial') or []:
            option = item.get('option')
            if option not in declared_options(mod):
                problems.append(f'{mod}: undeclared option {option}')
            missing = item.get('missing') or []
            for name in missing:
                if not known(name):
                    problems.append(f'{mod} {option}: unknown missing capability {name}')
            listed = item.get('bodies') or {}
            if isinstance(listed, dict):
                if 'custom_banks' not in missing:
                    problems.append(f'{mod} {option}: counted bodies need custom_banks')
                limit = item.get('limit')
                if not isinstance(limit, int) or limit < 2:
                    problems.append(f'{mod} {option}: missing a custom-bank limit')
                    continue
                expected = {body for body in bodies
                            if body_facts[body]['capabilities']['custom_banks'] < limit}
                if set(listed) != expected:
                    problems.append(f'{mod} {option}: bank-limited bodies are {sorted(listed)}, '
                                    f'expected {sorted(expected)}')
                for body, count in listed.items():
                    if body not in body_facts:
                        problems.append(f'{mod} {option}: unknown body {body}')
                        continue
                    actual = body_facts[body]['capabilities']['custom_banks']
                    if count != actual:
                        problems.append(f'{mod} {option}: {body} has {actual} custom banks, not {count}')
                    if actual >= limit:
                        problems.append(f'{mod} {option}: {body} exposes all {limit} banks')
            else:
                unknown = set(listed) - set(bodies)
                if unknown:
                    problems.append(f'{mod} {option}: unknown bodies {sorted(unknown)}')
                for body in listed:
                    if body not in body_facts:
                        continue
                    for name in missing:
                        if capability_present(body, name, body_facts, controls_of):
                            problems.append(f'{mod} {option}: {body} exposes the option ({name})')
    for mod in sorted(mods):
        problems += check_reference(mod, mods[mod], body_facts)
    return problems


def check_reference(mod, record, body_facts):
    """The X70 runs every mod with every option, except where the mod's own
    `reference_exception` names the X70 stock feature that already provides it
    natively (`native`, an X70 `stock_features` entry with its evidence)."""
    problems = []
    exception = record.get('reference_exception')
    item = record.get('inapplicable')
    inapplicable = isinstance(item, dict) and REFERENCE in (item.get('bodies') or [])
    if exception is not None:
        if not isinstance(exception, dict):
            exception = {}
        if not str(exception.get('reason') or '').strip():
            problems.append(f'{mod}: reference exception needs a reason')
        native = exception.get('native')
        if not isinstance(native, str) or not stock_feature_present(REFERENCE, native, body_facts):
            problems.append(f'{mod}: reference exception native {native!r} is not an X70 stock feature')
        if not inapplicable:
            problems.append(f'{mod}: reference exception but the X70 is not in its inapplicable record')
    elif inapplicable:
        problems.append(f'{mod}: the X70 reference product cannot be restricted without a reference exception')
    for option in record.get('partial') or []:
        if isinstance(option, dict) and REFERENCE in (option.get('bodies') or []):
            problems.append(f'{mod} {option.get("option")}: the X70 reference product cannot be restricted')
    return problems


def main():
    problems = check()
    for problem in problems:
        print(problem)
    return 1 if problems else 0


if __name__ == '__main__':
    raise SystemExit(main())
