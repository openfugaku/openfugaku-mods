"""Option matrix: every option of every mod a body builds against its guide assertions.

One row per (mod, option) from the build's catalog menu manifest, plus one row
per mod-level gap (the mod is unavailable in the build, or has no executable
guide). A row is `observed` (a passing integration report earned it),
`asserted` (an executable guide calls `camera.verify_option` for it, but no
report supplied evidence yet) or `FAIL`. Unsupported options are failing rows;
nothing is exempted. Nothing boots: the matrix reads the build manifest, the
catalog menu manifest and the guides' source.

    python -m tools.walkthroughs option-matrix --target xs20-330 --build DIR
"""
from tools.walkthroughs.card_json import card_json
import ast
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
MODS = ROOT / 'decomp/mods'

OBSERVED, ASSERTED, FAIL = 'observed', 'asserted', 'FAIL'


def component_directory(component, root=MODS):
    """A mod's or library's directory; `lib-NAME` components live under lib/."""
    return root / 'lib' / component[4:] if component.startswith('lib-') else root / component


def _constants(tree):
    values = {}
    for node in tree.body:
        if (isinstance(node, ast.Assign) and len(node.targets) == 1 and isinstance(node.targets[0], ast.Name)
                and isinstance(node.value, ast.Constant) and isinstance(node.value.value, str)):
            values[node.targets[0].id] = node.value.value
    return values


def _is_walkthrough(decorator):
    call = decorator.func if isinstance(decorator, ast.Call) else decorator
    return (isinstance(call, ast.Name) and call.id == 'walkthrough') or (
        isinstance(call, ast.Attribute) and call.attr == 'walkthrough')


def guide_source(component, root=MODS):
    """Parse a component's guide files: its guides and each verify_option call.

    Returns `guides` (names declared with @walkthrough), `files` (the guide
    files) and `assertions`: `item -> {file: set of indexes or '*'}`. A
    `verify_option` whose item or index is not a literal (a helper taking the
    index as a parameter) counts as `'*'` for the resolved item: the guide
    asserts every option through a parametrized helper, and the observed
    report decides which indexes it really reached.
    """
    directory = component_directory(component, root)
    guides, files, assertions = [], [], defaultdict(lambda: defaultdict(set))
    for path in sorted((directory).rglob('*.py')) if directory.is_dir() else ():
        relative = path.relative_to(directory)
        if (path.name.startswith('test_') or 'tests' in relative.parts or '__pycache__' in relative.parts
                or 'walkthroughs' not in relative.parts):
            continue
        tree = ast.parse(path.read_text(), str(path))
        constants = _constants(tree)
        declared = [node.name for node in ast.walk(tree)
                    if isinstance(node, ast.FunctionDef) and any(map(_is_walkthrough, node.decorator_list))]
        calls = [node for node in ast.walk(tree) if isinstance(node, ast.Call)
                 and isinstance(node.func, ast.Attribute) and node.func.attr == 'verify_option']
        if not declared and not calls:
            continue
        files.append(relative.as_posix())
        guides.extend(f'{relative.as_posix()}::{name}' for name in declared)
        for call in calls:
            if len(call.args) < 2:
                continue
            item, index = call.args[0], call.args[1]
            if isinstance(item, ast.Constant) and isinstance(item.value, str):
                name = item.value
            elif isinstance(item, ast.Name) and item.id in constants:
                name = constants[item.id]
            else:
                name = '*'
            literal = isinstance(index, ast.Constant) and type(index.value) is int
            assertions[name][relative.as_posix()].add(index.value if literal else '*')
    return dict(guides=guides, files=files, assertions={k: dict(v) for k, v in assertions.items()})


def asserted(source, identity, index):
    """Guide files whose verify_option calls assert this option, by item name."""
    name = identity.rsplit('/', 1)[-1]
    result = []
    for item in (name, '*'):
        for file, indexes in source['assertions'].get(item, {}).items():
            # Index -1 is a shared catalog's per-row requirement: any exercised option of the row.
            if index < 0 or index in indexes or '*' in indexes:
                result.append(file)
    return sorted(set(result))


def owner_of(identity, components):
    """The component (mod or lib-NAME) an identity such as `usb-debug/item` belongs to."""
    return next((name for name in sorted(components, key=len, reverse=True)
                 if identity.startswith(name + '/')), identity.split('/')[0])


def build_rows(*, availability, option_requirements, choice_sets, observed=(), sources, also=()):
    """The matrix rows, as dicts, from already-loaded data.

    availability: mod name -> builder decision (`available`, `reasons`); options
    belong to a mod or `lib-NAME` component; observed: (identity, index) pairs
    from passing reports; sources: component -> `guide_source`; also: mod names
    to list even when the build does not know them.
    """
    from . import choice_sets as sets
    required = sets.options(set(map(tuple, option_requirements)), choice_sets)
    seen = sets.covered_options(set(observed), set(map(tuple, option_requirements)), choice_sets)
    components = set(availability) | {owner_of(identity, set(availability)) for identity, _ in required}
    rows = []

    def row(component, kind, option, status, detail, guides=()):
        rows.append(dict(mod=component, kind=kind, option=option, status=status, detail=detail,
                         guides=list(guides)))

    for component in sorted(components | set(also)):
        decision = availability.get(component)
        source = sources.get(component) or dict(guides=[], files=[], assertions={}, prose=[])
        if component.startswith('lib-'):
            pass
        elif decision is None:
            row(component, 'build', '-', FAIL, 'not in this build: the mod does not build for the body')
            continue
        elif not decision['available']:
            row(component, 'build', '-', FAIL,
                'unavailable: ' + '; '.join(r['message'] for r in decision['reasons']))
            continue
        owned = sorted(pair for pair in required if owner_of(pair[0], components) == component)
        if component.startswith('lib-') and not owned:
            continue
        if not source['guides']:
            row(component, 'guide', '-', FAIL, 'no executable guide'
                + (' (prose only: ' + ', '.join(sorted(source['prose'])) + ')' if source.get('prose') else ''))
        known = {identity.rsplit('/', 1)[-1] for identity, _ in owned}
        for item in sorted(set(source['assertions']) - known - {'*'}):
            row(component, 'option', item + '[*]', FAIL,
                'a guide asserts this option but the build declares no such item',
                sorted(source['assertions'][item]))
        for identity, index in owned:
            files = asserted(source, identity, index)
            label = f'{identity.rsplit("/", 1)[-1]}[{"row" if index < 0 else index}]'
            if (identity, index) in seen:
                row(component, 'option', label, OBSERVED, 'passing integration report', files)
            elif files:
                row(component, 'option', label, ASSERTED, 'guide verifies it; no passing report supplied', files)
            else:
                row(component, 'option', label, FAIL,
                    'no guide asserts it' if source['guides'] else 'no executable guide')
        if not owned and decision is not None and decision['available'] and not source['assertions']:
            row(component, 'option', '-', 'none', 'the build declares no selectable options')
    return rows


def summary(rows):
    counts = defaultdict(int)
    for row in rows:
        counts[row['status']] += 1
    mods = defaultdict(lambda: defaultdict(int))
    for row in rows:
        mods[row['mod']][row['status']] += 1
    return dict(rows=len(rows), counts=dict(counts), failing_mods=sorted(m for m, c in mods.items() if c[FAIL]),
                complete_mods=sorted(m for m, c in mods.items() if not c[FAIL] and (c[OBSERVED] or c[ASSERTED])))


def passed(rows, require_observed=False):
    bad = {FAIL, ASSERTED} if require_observed else {FAIL}
    return not any(row['status'] in bad for row in rows)


def format_table(rows):
    lines = []
    for row in rows:
        guides = ','.join(row['guides'])
        lines.append('\t'.join((row['status'], row['mod'], row['kind'], row['option'], row['detail'] + (f' [{guides}]' if guides else ''))))
    return '\n'.join(lines)


def load(build, reports=None):
    """The matrix inputs read from an image build (and optional report directory)."""
    from tools.walkthroughs.__main__ import components, owned_by, validated_reports
    from .grading import availability
    from .inventory import Inventory
    manifest = card_json((Path(build) / 'manifest.json').read_bytes())
    decisions = availability(manifest)
    libs = {'lib-' + lib['name'] for lib in manifest.get('libs', [])}
    if manifest.get('menu_manifest') is None:
        return manifest, decisions, set(), {}, set(), libs
    inventory = Inventory(build)
    observed = set()
    if reports is not None and Path(reports).is_dir():
        selected = set(components(manifest))
        for _, outcome in validated_reports(Path(reports), inventory, lambda name: owned_by(name, selected)):
            if outcome is not None:
                observed |= outcome['options']
    return manifest, decisions, inventory.option_requirements, inventory.choice_sets, observed, libs


def matrix(build, *, reports=None, also=(), root=MODS):
    manifest, decisions, options, choice_sets, observed, libs = load(build, reports)
    names = set(decisions) | libs | set(also)
    sources = {name: guide_source(name, root) for name in names | {
        owner_of(identity, names) for identity, _ in options}}
    for name, source in sources.items():
        directory = component_directory(name, root) / 'walkthroughs'
        source['prose'] = [p.name for p in directory.glob('*.md')] if directory.is_dir() else []
    rows = build_rows(availability=decisions | {name: dict(available=True, reasons=[]) for name in libs},
                      option_requirements=options, choice_sets=choice_sets, observed=observed,
                      sources=sources, also=also)
    return dict(target=manifest['target'], summary=summary(rows), rows=rows)
