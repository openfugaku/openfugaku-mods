"""Native More-page navigation and stock-choice transactions, with strict locks.

No settings writes are injected. Getter calls observe native state; all changes
use physical navigation. A row whose native input locks it in the emulator
(APERTURE with an aperture-ring lens, ROWS status 2) has no transaction scenario:
native_policy checks its lock, and its enabled option coverage stays unqualified.
"""
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.applicability import needs
from tools.walkthroughs.per_theme import for_each_theme
from tools.walkthroughs.navigation import select_value
from tools.bringup.fixed_backup_bank import FIRMWARE, FIXTURE, FIRMWARE_SHA256, PREFIX_SHA256
from tools.walkthroughs.target import firmware_id
from hashlib import sha256

PAGE = ref(menu='FM_More_item')
ROOT = 'ui_shooting_menu_node'
BLANK = 0x7ffffffd
# Native setting, old shooting key, original popup, native keys and captions.
# Caption word 1 is the compiled production choice label/resource.
ROWS = (
    ('FM_More_long_nr', 'LONG EXPOSURE NR', 36, 102, 0xa85cf0, (0, 1), (1106, 1107), 0),
    ('FM_More_ae_lock', 'AE/AF-LOCK MODE', 31, 87, 0xaa43ac, (0, 1), (1196, 1197), 0),
    ('FM_More_af_lock', 'AF-L BUTTON FUNCTION', 223, 84, 0xaa909c, (1, 2), (1204, 1205), 0),
    ('FM_More_lmo', 'LENS MODULATION OPTIMIZER', 385, 103, 0xaa9eb4, (0, 1), (2992, 2993), 0),
    ('FM_More_without_lens', 'SHOOT WITHOUT LENS', 171, 10, 0xa891ac, (0, 1), (2770, 2771), 0),
    ('FM_More_aperture', 'APERTURE SETTING', 542, 111, 0xa8a178, (0, 1, 2), (2692, 2693, 2694), 2),
)


# Independent original native descriptors, retained for other consumers.
POPUP_SHA256 = {'0xa85cf0': 'fb9141216fedb9a52aba7d256b289f1f8c615e71456891a13c9f76f3353b76ac', '0xaa43ac': 'd6dd4703ef56c92197cd532cb3961be380d41c01c6db912d014c54889d10892a', '0xaa909c': '735307cb5af3d0304b1e83b46f5fd78b0860f090fcebd1e06b5a206b8eb7a2cc', '0xaa9eb4': 'df0b799fb974cbd29e45d3f68d4b5d39847e305a34e5ef62f81e814ff8e3de24', '0xa891ac': 'c2ebd7ec9ff5f70a1cd64e440fb8702d5d053de1ed852dbf17153b5ce35689bd', '0xa8a178': 'c54b7c6b419c048e6d7cbeae8c25e93a34ae818e164e879911e957d6763bd6c2'}

def _attach(camera):
    from emulator.viewer.native_setting_observation import NativeSettingObservation
    camera._more_observer = NativeSettingObservation.attach(camera, {
        'ui_setting_current_value': [(row[2],) for row in ROWS],
        'x70_settings_availability_stock': [(5, row[3]) for row in ROWS]})
    camera._more_mark = camera._more_observer.mark()


def _retire(camera, guide):
    observer = camera._more_observer
    guide.report.setdefault('more_native_scalar_returns', []).append(dict(
        completed=list(observer.events), pending=list(observer.pending)))
    observer.close()


def _observed(function):
    from functools import wraps
    @wraps(function)
    def run(camera, guide):
        _attach(camera)
        try:
            return function(camera, guide)
        finally:
            _retire(camera, guide)
    return run


def _mark(camera):
    camera._more_mark = camera._more_observer.mark()


def _press(camera, *args, **kwargs):
    _mark(camera)
    camera.press(*args, **kwargs)


def _select(camera, value):
    _mark(camera)
    select_value(camera, value)


def _call(camera, name, *args):
    return camera._more_observer.value(name, args, after=camera._more_mark)


def _current(camera, row):
    return _call(camera, 'ui_setting_current_value', row[2])


def _status(camera, row):
    return _call(camera, 'x70_settings_availability_stock', 5, row[3])


def _target(camera):
    assert camera.catalog.firmware_id == 'xe2-411', camera.catalog.firmware_id


def _open(camera):
    _target(camera)
    _mark(camera)
    camera.return_to_shooting()
    camera.select_menu_item(PAGE)
    _press(camera, 'right', navigation=True)
    menu = camera.menu()
    assert [r['value'] for r in menu['raw_items']] == list(range(1, 7)), menu
    return menu


def _snapshot(camera):
    m = camera.menu()
    return dict(pointer=m['pointer'], cursor=m['cursor'],
                selected=m['selected_item']['value'],
                values=[r['value'] for r in m['raw_items']], statuses=m['item_statuses'])


@needs(PAGE)
@walkthrough('More shooting options: six native labels, values and availability gates', role='test')
@_observed
def native_policy(camera, guide):
    menu = _open(camera)
    observations = []
    for index, row in enumerate(ROWS):
        original = bytes(camera.board.read_memory(row[4], 36, 0))
        assert sha256(original).hexdigest() == POPUP_SHA256[hex(row[4])], row[1]
        status, value = _status(camera, row), _current(camera, row)
        label = camera.menu_reference(ref(menu=row[0])).name
        observations.append(dict(item=row[0], label=label, native_setting=row[2],
                                 native_key=row[3], status=status, current=value))
        assert label == row[1], observations[-1]
        assert status == row[7], observations[-1]
        assert menu['item_statuses'][index] == status, observations[-1]
        assert value in row[5], observations[-1]
    guide.report['more_native_policy'] = observations
    with guide.step('All six rows preserve native status, including locked APERTURE'):
        assert menu['item_statuses'] == [r[7] for r in ROWS]


@needs(PAGE)
@walkthrough('Five shooting tabs retain each page and cursor through LEFT then RIGHT', role='test')
@_observed
def five_tab_cursor(camera, guide):
    _target(camera)
    _mark(camera)
    camera.return_to_shooting()
    camera.select_menu_item(PAGE)
    root = camera.menu()
    shown = [r for r, s in zip(root['raw_items'], root['item_statuses']) if s != 3]
    shown_keys = [r['value'] for r in shown]
    raw_keys = [r['value'] for r in root['raw_items']]
    assert ROWS[0][3] in shown_keys
    assert not set(shown_keys).intersection(row[3] for row in ROWS[1:])
    assert raw_keys.index(ROWS[0][3]) == raw_keys.index(0x55) + 1, raw_keys
    pitch = root['rows_per_page']
    assert pitch > 0 and (len(shown) + pitch - 1) // pitch == 5, (len(shown), pitch)
    owned = {i['key'] for i in camera.inventory.items.values()
             if i.get('parent') == camera.symbols[ROOT]}
    statuses = dict(zip((r['value'] for r in root['raw_items']), root['item_statuses']))
    guide.report['more_tab_roundtrips'] = []
    for page in range(5):
        candidates = [r for r in shown[page*pitch:(page+1)*pitch]
                      if r['value'] not in owned and statuses[r['value']] == 0]
        assert candidates, ('No selectable native LEFT-to-tabs row on page', page+1)
        camera.select_menu_item(ref(menu=ROOT, key=candidates[0]['value']))
        before = _snapshot(camera)
        _press(camera, 'left', navigation=True)
        tabs = camera.menu()
        assert tabs['pointer'] == camera.address('tabs'), tabs
        keys = [r['value'] for r, s in zip(tabs['raw_items'], tabs['item_statuses']) if s != 3]
        assert keys == list(range(0xc6, 0xcb)), keys
        assert tabs['selected_item']['value'] == 0xc6 + page, tabs
        _press(camera, 'right', navigation=True)
        after = _snapshot(camera)
        guide.report['more_tab_roundtrips'].append(dict(page=page+1, before=before, after=after))
        with guide.step(f'Page {page+1}: RIGHT restores the same row after LEFT tab focus'):
            assert after == before, (before, after)


def _exit(camera, guide, key):
    before = _open(camera)
    pointer = before['pointer']
    with guide.step('Enter More with physical RIGHT, then leave using ' + key):
        if key == 'half_press':
            camera.half_press_shutter()
        else:
            _press(camera, key, navigation=True)
        if key == 'back':
            assert camera.menu()['pointer'] == camera.symbols[ROOT]
            assert camera.menu()['selected_item']['value'] == 102
        else:
            assert not camera.menu_is_open()
            assert camera.session.sample(False)['ui']['mode'] == camera.catalog.modes['record']
            assert camera.shooting_display()
            from emulator.viewer.native_menu import TICKS_PER_SECOND
            end = camera.board.virtual_ticks + TICKS_PER_SECOND
            camera.wait_until(lambda: camera.board.virtual_ticks >= end,
                              'settle after More half-press', seconds=2, until_tick=end)
            assert not camera.menu_is_open() and camera.shooting_display()
    # Re-enter through REC/MENU, not a direct function invocation.
    camera.return_to_shooting()
    _press(camera, 'menu', navigation=True)
    camera.select_menu_item(PAGE)
    _press(camera, 'right', navigation=True)
    with guide.step('MENU and RIGHT reopen the six-row More page'):
        assert camera.menu()['pointer'] == pointer
        assert len(camera.menu()['raw_items']) == 6


def _popup(camera, row):
    from emulator.viewer.stock_menu import descriptor
    original = descriptor(lambda a, n: camera.board.read_memory(a, n, 0),
        row[4], camera.catalog.menu_layout,
        root_count=camera.catalog.data['menus']['root_count'])
    assert original['setting_id'] == row[2], original
    assert tuple(r['value'] for r in original['raw_items']) == row[5], original
    _mark(camera)
    camera.open_menu_item(ref(menu=row[0]))
    m = camera.menu()
    logical = [r['value'] for r in m['raw_items'] if r['value'] != BLANK]
    assert logical == list(range(len(row[5]))), (row[0], logical)
    # Labels come from this target's initialized resource catalog, not X70 text.
    resources = camera._menu_references().resources
    labels = [resources.text(resource)[0] for resource in row[6]]
    assert all(labels), (row[0], labels)
    # Inspect actual card-popup records: word0 is zero; word1 holds row.resource.
    # The checked catalog supplies descriptor offsets and record width.
    layout = camera.catalog.menu_layout
    address = m['pointer'] + layout.fields['handlers_pointer']
    records = int.from_bytes(camera.board.read_memory(address, 4, 0), 'little')
    actual = []
    for item in m['raw_items']:
        if item['value'] == BLANK:
            continue
        resource = int.from_bytes(camera.board.read_memory(
            records + item['index'] * layout.caption_words * 4 + 4, 4, 0), 'little')
        actual.append(resource)
    assert actual == list(row[6]), (row[0], actual, row[6])
    assert [resources.text(r)[0] for r in actual] == labels
    return labels


def _available(camera, guide, row):
    _open(camera)
    status = _status(camera, row)
    guide.report['native_option_qualification'] = dict(item=row[0], status=status,
        qualified=status == 0, native_keys=list(row[5]))
    assert status == 0, (row[1], 'Native input locks this row; enabled option coverage is unqualified', status)


def _transaction(camera, guide, row, index):
    _available(camera, guide, row)
    baseline = _current(camera, row)
    assert baseline in row[5]
    # Ensure SET actually changes a native key even if requested key was initial.
    other = (index + 1) % len(row[5])
    for chosen in (other, index):
        labels = _popup(camera, row)
        _select(camera, chosen)
        with guide.step(f'{row[1]}: SET logical {chosen}, native key {row[5][chosen]} ({labels[chosen]})'):
            _press(camera, 'ok', navigation=True)
            assert _current(camera, row) == row[5][chosen]
        if chosen == other:
            _press(camera, 'back', navigation=True)
            assert camera.menu()['pointer'] == camera.symbols[ROOT]
            _open(camera)
            assert _current(camera, row) == row[5][chosen]
    committed = row[5][index]

    def verify(camera, guide):
        _press(camera, 'back', navigation=True)
        assert camera.menu()['pointer'] == camera.symbols[ROOT]
        _open(camera)
        assert _current(camera, row) == committed
        _popup(camera, row)
        assert camera.menu()['selected_item']['value'] == index
        _select(camera, other)
        assert _current(camera, row) == committed, 'Moving selection committed before SET'
        _press(camera, 'back', navigation=True)
        assert _current(camera, row) == committed
        _press(camera, 'back', navigation=True)
        assert camera.menu()['pointer'] == camera.symbols[ROOT]
        _open(camera)
        assert _current(camera, row) == committed
        _popup(camera, row)
        with guide.step('Changed-choice BACK and parent BACK preserve the accepted value on reopen'):
            assert _current(camera, row) == committed
            assert camera.menu()['selected_item']['value'] == index

    camera.verify_option(row[0], index, verify)
    guide.report['more_transaction'] = dict(item=row[0], initial=baseline,
        logical=index, native_key=committed, captions=labels, cancelled_logical=other)


def _bank(camera, guide, label):
    provenance, = [r for r in camera.boot_run['external_inputs'] if r.get('kind') == FIXTURE]
    assert provenance['firmware_sha256'] == FIRMWARE_SHA256
    assert provenance['source_window']['sha256'] == PREFIX_SHA256
    assert provenance['reference_sections'] == {}
    signature = bytes(camera.configuration_byte(n) for n in (0x202, 0x203)).hex()
    assert signature == '55aa', signature
    guide.report.setdefault('more_persistence_banks', []).append(dict(phase=label,
        provenance=provenance, ram_signature_hex=signature))


def _set_native(camera, guide, row, native_key):
    # Persistence stays on the card between children. Separate transaction
    # cases already exercise SET followed by root BACK for every option.
    card = camera._nodes()[camera.symbols[PAGE.menu]]
    assert camera.menu()['pointer'] == card
    assert _status(camera, row) == 0, row[1]
    index = row[5].index(native_key)
    _popup(camera, row)
    _select(camera, index)
    with guide.step(f'{row[1]}: SET native key {native_key}'):
        # The enclosing illustrated step captures the completed card once.
        _press(camera, 'ok', navigation=True, capture=False)
        assert camera.menu()['pointer'] == card
        assert _current(camera, row) == native_key


def _verify_cold(camera, guide, expected, phase):
    _retire(camera, guide)
    with guide.fixture('Native POWER off and cold boot with retained NAND and SD; no USB transport'):
        camera.power_cycle()
    _attach(camera)
    _open(camera)
    signature = bytes(camera.configuration_byte(n) for n in (0x202, 0x203)).hex()
    assert signature == '55aa', signature
    actual = {r[0]: _current(camera, r) for r in ROWS}
    assert actual == expected, (phase, expected, actual)
    observations = []
    for row in ROWS:
        if row[7] != 0:
            # Disabled-policy proof remains independent of enabled option tests.
            continue
        _popup(camera, row)
        selected = camera.menu()['selected_item']['value']
        assert selected == row[5].index(expected[row[0]])
        assert _current(camera, row) == expected[row[0]]
        observations.append(dict(item=row[0], native_key=expected[row[0]], selected=selected))
        # This transit still waits for native UI consumption; the cycle's
        # illustrated step captures the final card, not every intermediate BACK.
        _press(camera, 'back', navigation=True, capture=False)
        assert camera.menu()['pointer'] == camera._nodes()[camera.symbols[PAGE.menu]]
    with guide.step(phase + ': retained native values and all available popup selections'):
        assert actual == expected
    guide.report.setdefault('more_persistence_cycles', []).append(dict(
        phase=phase, ram_signature_hex=signature, expected=expected, actual=actual,
        selected_options=observations))


def _proof_identity(guide):
    # During prerequisite replay this report belongs to the eventual child;
    # the current prerequisite entry names the function actually executing.
    if guide._preparing:
        return guide.report['prerequisites'][-1]['walkthrough']
    return guide.report['identity']['walkthrough']


def _persistent_changed(camera, guide):
    from copy import deepcopy
    _target(camera)
    _bank(camera, guide, 'initial fixed backup input')
    _open(camera)
    baseline = {r[0]: _current(camera, r) for r in ROWS}
    changed = dict(baseline)
    for row in ROWS:
        assert _status(camera, row) == row[7], row[0]
        if row[7] == 0:
            assert baseline[row[0]] in row[5]
            alternatives = [key for key in row[5] if key != baseline[row[0]]]
            assert len(alternatives) == 1, (row[0], alternatives)
            changed[row[0]] = alternatives[0]
            _set_native(camera, guide, row, changed[row[0]])
    camera.return_to_shooting()
    _verify_cold(camera, guide, changed, 'Changed keys after first cold cycle')
    guide.report['more_persistence_baseline'] = dict(baseline)
    receipt = dict(source=_proof_identity(guide), firmware=camera.catalog.firmware_id,
        style=camera.word('x70_menu_style_selected'), profile=deepcopy(guide.report['profile']),
        baseline=baseline, changed=changed,
        first_cold=deepcopy(guide.report['more_persistence_cycles'][-1]))
    # Host-only state is carried by the existing native camera checkpoint/resume.
    # It is never applied to guest settings; the child must read the actual state.
    camera._more_persistence_change_receipt = deepcopy(receipt)
    guide.report['more_persistence_change_receipt'] = deepcopy(receipt)


def _persistent_restored(camera, guide):
    from copy import deepcopy
    _target(camera)
    receipt = deepcopy(getattr(camera, '_more_persistence_change_receipt', None))
    assert receipt, 'Missing passed changed-key cold proof and actual baseline'
    own = _proof_identity(guide)
    prefix, name = own.rsplit('/', 1)
    assert name.startswith('persistent_restored_rows'), own
    source = prefix + '/' + name.replace('persistent_restored_rows', 'persistent_changed_rows', 1)
    parents = [row for row in guide.report['prerequisites'] if row['walkthrough'] == source]
    assert len(parents) == 1 and parents[0]['passed'], ('Changed-key prerequisite did not pass', source, parents)
    assert receipt['source'] == source, (receipt['source'], source)
    assert receipt['firmware'] == camera.catalog.firmware_id
    assert receipt['style'] == camera.word('x70_menu_style_selected')
    assert receipt['profile'] == guide.report['profile'], 'Native profile changed between cold phases'
    baseline, changed = receipt['baseline'], receipt['changed']
    assert set(baseline) == set(changed) == {r[0] for r in ROWS}
    for row in ROWS:
        assert baseline[row[0]] in row[5] and changed[row[0]] in row[5]
        assert (changed[row[0]] != baseline[row[0]]) == (row[7] == 0), row[0]
    first = receipt['first_cold']
    assert first['ram_signature_hex'] == '55aa'
    assert first['expected'] == first['actual'] == changed
    selected = {row['item']: row for row in first['selected_options']}
    assert set(selected) == {r[0] for r in ROWS if r[7] == 0}
    for row in ROWS:
        if row[7] == 0:
            assert selected[row[0]]['native_key'] == changed[row[0]]
            assert selected[row[0]]['selected'] == row[5].index(changed[row[0]])
    # Re-observe all six native settings on this actual resumed board before
    # restoring anything; no default, fixture reapplication or getter substitute.
    _open(camera)
    signature = bytes(camera.configuration_byte(n) for n in (0x202, 0x203)).hex()
    assert signature == '55aa', signature
    actual = {r[0]: _current(camera, r) for r in ROWS}
    assert actual == changed, (changed, actual)
    for row in ROWS:
        assert _status(camera, row) == row[7], row[0]
    guide.report['more_persistence_restore_parent'] = dict(
        source=source, prerequisite=deepcopy(parents[0]), receipt=receipt,
        observed_before_restore=actual, ram_signature_hex=signature)
    for row in ROWS:
        if row[7] == 0:
            _set_native(camera, guide, row, baseline[row[0]])
    camera.return_to_shooting()
    _verify_cold(camera, guide, baseline, 'Restored baseline keys after second cold cycle')


@needs(PAGE)
@walkthrough('MENU enters the selected More child; BACK restores the same card cursor', role='test')
@_observed
def menu_child_entry(camera, guide):
    _open(camera)
    camera.select_menu_item(ref(menu=ROWS[0][0]))
    before = _snapshot(camera)
    with guide.step('MENU enters the selected native-choice child'):
        _press(camera, 'menu', navigation=True)
        assert camera.menu()['pointer'] != before['pointer']
        values = [r['value'] for r in camera.menu()['raw_items'] if r['value'] != BLANK]
        assert values == list(range(len(ROWS[0][5])))
    _press(camera, 'back', navigation=True)
    with guide.step('BACK restores the same More card cursor'):
        assert _snapshot(camera) == before


def _register(name, title, body, *, persistence=False):
    @needs(PAGE)
    @walkthrough(title, role='test')
    @_observed
    def scenario(camera, guide):
        body(camera, guide)
    scenario.__name__ = scenario.__qualname__ = name
    scenario.walkthrough_factory = True
    if persistence:
        scenario.walkthrough_board_profile = {'configuration_storage': FIXTURE}
    globals()[name] = scenario
    for_each_theme(scenario)
    return scenario


for _body in (native_policy, five_tab_cursor, menu_child_entry):
    for_each_theme(_body)
for _key in ('back', 'half_press'):
    _register('exit_' + _key, 'More shooting options: native exit ' + _key,
              lambda camera, guide, key=_key: _exit(camera, guide, key))
for _row in ROWS:
    if _row[7] != 0:
        continue   # natively locked here: native_policy checks the lock; options unqualified
    for _index in range(len(_row[5])):
        _stem = _row[0].removeprefix('FM_More_') + '_key_' + str(_row[5][_index])
        _register('transaction_' + _stem, _row[1] + ': native SET, parent BACK and changed-choice cancellation',
                  lambda camera, guide, row=_row, index=_index: _transaction(camera, guide, row, index))

# The fixed-backup bank fixture boots only its checked firmware; other bodies cannot
# run the cold-boot persistence guides.
if firmware_id() == FIRMWARE:
    _changed = _register('persistent_changed_rows',
        'More shooting options: all four available native keys survive one cold boot',
        _persistent_changed, persistence=True)
    _restored = _register('persistent_restored_rows',
        'More shooting options: restore all four actual baselines after the passed changed-key cold boot',
        _persistent_restored, persistence=True)
    _restored.walkthrough_start_from = _changed
    # for_each_theme constructs its own Scenario with start_from=None. Wire only
    # same-theme dependencies after both factories exist; never resume STOCK into X100VI.
    for _theme in ('x100vi', 'cupertino', 'teenage', 'eva01'):
        _parent = globals().get('persistent_changed_rows_' + _theme)
        _child = globals().get('persistent_restored_rows_' + _theme)
        if _child is not None:
            assert _parent is not None
            _child.walkthrough_start_from = _parent
