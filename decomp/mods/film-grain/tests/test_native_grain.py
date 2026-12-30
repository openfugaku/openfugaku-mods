"""Our grain is for bodies without a GRAIN EFFECT of their own; one that has it uses the camera's.

The camera's own table of setting names decides, not a list of bodies: a body gets our grain only when the whole table
is on record and names no grain setting. A body with no table on record is refused too, since nothing shows that it has
no grain of its own."""
import json
from pathlib import Path

import pytest

from tools import firmware_registry as registry, stock_facts

ROOT = Path(__file__).resolve().parents[4]
MODS = ROOT / 'decomp/mods'
# Every located table has over 800 names; a shorter one is a partial find.
WHOLE_TABLE = 800
# Ports from before the rule: remove entries, never add one.
OLD_PORTS = {'xe5-112'}


def ported():
    """The bodies film-grain ships on, or names in a manifest. A body it builds for must be in `required` or `omitted`
    (tools/build_fujimod.py, check_required_mods)."""
    manifest = json.loads((MODS / 'film-grain/mod.json').read_text())
    required = json.loads((MODS / 'fujimod.json').read_text())['required']
    parts = [manifest, *(json.loads(path.read_text()) for path in (MODS / 'film-grain').glob('*/mod.json'))]
    named = {body for part in parts for key in ('targets', 'boot_event_targets') for body in part.get(key, ())}
    named |= {body for part in parts for key, value in part.items()
              if key.startswith('target_') or key.endswith('_targets')
              if isinstance(value, dict) for body in value}
    return named | {body for body, mods in required.items() if 'film-grain' in mods}


def setting_names():
    """Each firmware's setting names, by firmware id."""
    files = {firmware: stock_facts.firmware_file(entry, 'facts.json') for firmware, entry in registry.entries().items()}
    return {firmware: json.loads(path.read_text())['facts'].get('menu_setting_names', {}).get('value', {})
            for firmware, path in files.items() if path.is_file()}


def refusal(names):
    """Why a body with these setting names may not have our grain, or None."""
    grain = sorted(name for name in names if 'GRAIN' in name)
    if grain:
        return f'the camera has its own GRAIN EFFECT ({grain[0]}); use that'
    if len(names) < WHOLE_TABLE:
        return f'its setting names are not on record ({len(names)}), so nothing shows it has no GRAIN EFFECT of its own'
    return None


def test_our_grain_is_only_on_bodies_without_their_own():
    names = setting_names()
    refused = {body: why for body in ported() if (why := refusal(names.get(body, {})))}
    new = {body: why for body, why in refused.items() if body not in OLD_PORTS}
    assert not new, f'film-grain may not be ported to: {new}'
    assert OLD_PORTS <= refused.keys(), f'no longer ports, remove from OLD_PORTS: {sorted(OLD_PORTS - refused.keys())}'


def test_exr2_bodies_are_ports_the_rule_allows():
    names = setting_names()
    store = {path.stem for path in (MODS / 'targets').glob('*.json') if 'grain_large_taps' in json.loads(path.read_text())}
    assert {'x70-110', 'xe2s-111'} <= store
    assert {body: refusal(names.get(body, {})) for body in store} == dict.fromkeys(store)


@pytest.mark.parametrize('names, allowed', [
    ({f'UI_SETP_{n}' for n in range(900)}, True),
    ({f'UI_SETP_{n}' for n in range(900)} | {'UI_SETP_GRAIN'}, False),
    ({f'UI_SETP_{n}' for n in range(70)}, False),
    (set(), False),
])
def test_the_rule(names, allowed):
    assert (refusal(names) is None) == allowed
