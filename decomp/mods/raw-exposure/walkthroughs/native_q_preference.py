"""Real initialized X-E2 Q assignment, native baseline and RAW owner decisions.

The complete selected image owns startup, RTOS, menu rebuild, clock and SD.
No cursor, input field, getter, profile bank, interrupt or callback is replaced.
"""
from contextlib import contextmanager
from importlib import import_module
import json

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.target import firmware_id
from tools.emulator.prepare.card import CardBusy, InvalidFile

photometry = import_module('decomp.mods.highlight-meter.walkthroughs.photometry')
SETTINGS = 'FUJIMOD/SETTINGS.JSN'
BASELINE = 'raw-exposure/native_q_preference/prepared_q_owner'


def _open_q(camera):
    checked = photometry._contract(camera)
    camera.return_to_shooting()
    camera.press('q', navigation=True, capture=False)
    photometry._wait_for_q_grid(camera)
    camera.select_q_tile(2, 4)
    assert camera.menu()['selected_item']['child_pointer'] == checked['q_picker']
    assert camera.menu()['menu_id'] == camera.catalog.grid['menu_code']


def _dial(camera, value):
    underlay=photometry._underlay(camera)
    observations=[]
    for _ in range(5):
        if photometry.photometry_value(camera) == value:
            break
        before=photometry._underlay(camera)
        camera.dial(1)
        effective=photometry.photometry_value(camera)
        native=photometry._underlay(camera)
        if effective==4:
            assert native==before,(before,native)
        else:
            assert native==effective,(effective,native)
        underlay=native
        observations.append(dict(effective=effective,native_underlay=native))
    else:
        raise AssertionError(('Native assigned Q cannot select', value,
                              photometry.photometry_value(camera)))
    assert photometry.photometry_value(camera) == value
    assert photometry.q_photometry(camera) == value
    if camera.guide is not None:
        camera.guide.report.setdefault('native_q_preview',[]).append(observations)
    return underlay


def _stored(camera):
    """Read actual native SD output, never synthesize a preference document."""
    try:
        document = json.loads(camera.card_file(SETTINGS))
    except InvalidFile as error:
        if str(error)!='Card path not found':
            raise
        # The settings writer replaces a temp file asynchronously. Missing
        # remains false until the same bounded wait observes the exact result.
        camera.guide.report['settings_path_missing_observations']=camera.guide.report.get('settings_path_missing_observations',0)+1
        return []
    values = document.get('stock_choices', {}).get('current', {}).get('values', [])
    return [row for row in values if row.get('setting') == 'photometry']


def _wait_stored(camera, expected):
    def saved():
        try:
            return _stored(camera) == expected
        except CardBusy:
            return False
    camera.wait_until(saved, 'actual named photometry SD preference', seconds=10)
    assert _stored(camera) == expected


def _prepare(camera, guide):
    assert camera.catalog.firmware_id == 'xe2-411'
    mods = {row['name'] for row in camera.inventory.manifest['mods']}
    assert {'highlight-meter', 'raw-exposure'} <= mods
    assert photometry.choice_count(camera) == 5
    checked = photometry._contract(camera)
    assert checked['raw']['native_photometry']['bits'] == 2
    photometry.ready(camera, guide)
    # assign_q uses the manifest-verified live assignment selector when qfn
    # clones it, then real Q entry rebuilds the display root from the saved slot.
    photometry.assign_q(camera, guide)
    _open_q(camera)
    observations = []
    for value in (1, 2, 0):
        _dial(camera, value)
        with guide.step('Native Q baseline: commit ' + photometry.LABELS[value]):
            assert photometry.photometry_value(camera) == value
        camera.press('q', navigation=True)
        camera.return_to_shooting()
        assert photometry.photometry_value(camera) == value
        photometry._saved(camera, guide, value)
        _open_q(camera)
        assert photometry.photometry_value(camera) == value
        assert photometry.q_photometry(camera) == value
        observations.append(dict(value=value, reopened_effective=photometry.photometry_value(camera),
            child=camera.menu()['selected_item']['child_pointer']))
    camera.half_press_shutter()
    guide.report['native_photometry_q_baseline'] = observations


@contextmanager
def _close_trace(camera, guide, direct):
    """Passively observe the native close tuple and swap choice."""
    from fujimod.emulator.registers import R0, R1, R2, R3
    names = ('x70_settings_input_dispatch', 'x70_stock_choice_finish_preview', 'x70_settings_input_stock')
    if direct:
        names += ('Focalized_qSessionEnd', 'x70_qfn_context')
    points = {camera.symbols[name]: name for name in names}
    points[photometry._contract(camera)['stock'].symbol('ui_input_swap_state')] = 'ui_input_swap_state'
    rows = guide.report.setdefault('native_q_close_calls', [])

    def observe(cpu, name):
        if len(rows) < 256:
            rows.append(dict(entry=name,
                args=[cpu.reg_read(register) & 0xffffffff for register in (R0, R1, R2, R3)],
                effective=photometry.photometry_value(camera),
                selected=camera.word('FM_RawPhotometry_selected'),
                native_underlay=photometry._underlay(camera)))
        else:
            guide.report['native_q_close_dropped'] = guide.report.get('native_q_close_dropped', 0) + 1

    # Keep the menu and heap observers active through the same native close.
    callbacks = {address: (lambda cpu, name=name: observe(cpu, name))
                 for address, name in points.items()}
    for address, callback in callbacks.items():
        camera._probes.setdefault(address, [])
        camera._observation_probes.setdefault(address, []).append(callback)
    try:
        with camera.pause_menu_probes(retain=callbacks):
            yield
    finally:
        for address, callback in callbacks.items():
            observers = camera._observation_probes[address]
            observers.remove(callback)
            if not observers:
                del camera._observation_probes[address]
                if not camera._probes[address]:
                    del camera._probes[address]
        for core in (0, 1):
            camera.board.native.instruction_points(core, sorted(camera._probes))


def _exercise(camera, guide, close_key):
    assert close_key in ('q','back')
    parents = [row for row in guide.report['prerequisites'] if row['walkthrough'] == BASELINE]
    assert len(parents) == 1 and parents[0]['passed'], parents
    # Establish this episode's own actual native underlay; inherit no custom
    # report fields and never point a cursor at a ROM catalog as a substitute.
    photometry.select_quality(camera, guide, 2)
    _open_q(camera)
    _dial(camera, 2)
    camera.press('q', navigation=True)
    camera.return_to_shooting()
    photometry._saved(camera, guide, 2)
    native = photometry._underlay(camera)
    assert native == 2
    baseline_saved=[dict(setting='photometry')]
    _wait_stored(camera, baseline_saved)
    _open_q(camera)
    checked = photometry._contract(camera)
    # Prove the mod's real Q child extension, not merely its conversion table.
    leaf = camera.menu()['selected_item']['child_pointer']
    from emulator.viewer.stock_menu import descriptor
    node = descriptor(lambda a,n: camera.board.read_memory(a,n,0), leaf,
        camera.catalog.menu_layout, root_count=camera.catalog.data['menus']['root_count'])
    assert node['setting_id'] == checked['setting']
    assert [row['value'] for row in node['raw_items']] == [0,1,2,3,4]
    preview_underlay=_dial(camera, 4)
    photometry._saved(camera, guide, 4, preview_underlay)
    with guide.step('RAW HIGHLIGHT in Q'):
        assert photometry.photometry_value(camera) == 4
        assert photometry.q_photometry(camera) == 4
    direct = ('x70_menu_style_focalized_only' in camera.symbols
              and camera.focalized_ui_menu.native_q(camera.board))
    with _close_trace(camera, guide, direct):
        camera.press(close_key, navigation=True)
        camera.return_to_shooting()
    logical = 4
    observed=dict(accept=True,close_key=close_key,effective=photometry.photometry_value(camera),
        selected=camera.word('FM_RawPhotometry_selected'),
        native_underlay=photometry._underlay(camera),expected_logical=logical,
        entry_underlay=native,raw_preview_underlay=preview_underlay)
    guide.report['native_q_after_close']=observed
    calls=guide.report['native_q_close_calls']
    # Focalized Q applies the dial turn immediately. On exit it forwards
    # the stock close tuple to x70_qfn_context. BACK cancels pending mod
    # bindings but leaves the already applied PHOTOMETRY setting in place.
    dispatch = 'x70_qfn_context' if direct else 'x70_settings_input_dispatch'
    if direct:
        assert any(row['entry'] == 'Focalized_qSessionEnd'
                   and row['args'][0] == int(close_key == 'q') for row in calls), calls
    assert any(row['entry'] == dispatch and row['args'] == [2, 0xad, 0x1f, 5]
               for row in calls), calls
    assert any(row['entry'] == 'ui_input_swap_state' and row['args'][0] == 0
               for row in calls), calls
    assert observed['effective'] == logical,observed
    photometry._saved(camera, guide, logical, preview_underlay)
    # Global underlay stays in the native bank. The named SD codec omits
    # default value/stock fields; do not invent a redundant stock2 field.
    expected = [dict(setting='photometry', value='raw_highlight')]
    _wait_stored(camera, expected)
    _open_q(camera)
    with guide.step('RAW HIGHLIGHT after reopening Q'):
        assert photometry.photometry_value(camera) == logical
        assert photometry.q_photometry(camera) == logical
        assert camera.menu()['selected_item']['child_pointer'] == checked['q_picker']
    camera.press('q', navigation=True)
    camera.return_to_shooting()
    camera.wait_for_menu_session_cleanup()
    guide.report['native_q_raw_owner'] = dict(accepted=True, prerequisite=parents[0],
        live_child=leaf, entry_native_underlay=native, raw_preview_underlay=preview_underlay, logical=logical,
        observed_named_sd_preference=_stored(camera), close_key=close_key,
        limits='Initialized native emulator input, Q rebuild, owner, clock and SD; no physical camera, cold boot, capture, sensor calibration or whole-region teardown claim')


def _quality(camera,guide):
    """Resume accepted RAW state; keep quality work in its own CPU budget."""
    native=photometry._underlay(camera)
    assert native==3
    assert photometry.photometry_value(camera)==4
    photometry._saved(camera,guide,4,native)
    expected=[dict(setting='photometry',value='raw_highlight')]
    quality=[]
    for selected in (0,2):
        photometry.select_quality(camera,guide,selected)
        effective=3 if selected==0 else 4
        assert photometry.photometry_value(camera)==effective
        photometry._saved(camera,guide,4,native)
        _wait_stored(camera,expected)
        _open_q(camera)
        with guide.step(f'Photometry in Q at {photometry.QUALITY_LABELS[selected]}'):
            assert photometry.q_photometry(camera) == effective
        camera.press('q', navigation=True)
        camera.return_to_shooting()
        camera.wait_for_menu_session_cleanup()
        quality.append(dict(quality=photometry.QUALITY_LABELS[selected],effective=effective,
                            logical=4,native_underlay=photometry._underlay(camera)))
    guide.report['native_q_raw_quality']=quality


# The two replaced isolated cases were explicitly X-E2 tests. Other bodies need
# their own initialized-input matrix; this does not alter their selection.
if firmware_id() == 'xe2-411':
    @walkthrough('Assign PHOTOMETRY to Q',
                 role='test', feature='highlight_metering')
    def prepared_q_owner(camera, guide):
        _prepare(camera, guide)

    @walkthrough('Apply RAW HIGHLIGHT with BACK',
                 start_from=prepared_q_owner, role='test', feature='highlight_metering')
    def q_back_applies_raw_owner(camera, guide):
        _exercise(camera, guide, 'back')

    @walkthrough('Apply RAW HIGHLIGHT in Q',
                 start_from=prepared_q_owner, role='test', feature='highlight_metering')
    def q_accept_raw_owner(camera, guide):
        _exercise(camera, guide, 'q')

    @walkthrough('Retain Q RAW HIGHLIGHT across image quality changes',
                 start_from=q_accept_raw_owner, role='test', feature='highlight_metering')
    def q_raw_owner_quality(camera,guide):
        _quality(camera,guide)
