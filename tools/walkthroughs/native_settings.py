"""Passive observation of compiler-declared native menu settings."""
from tools.walkthroughs.card_json import card_json
from functools import cache

from tools import stock_facts


@cache
def _field_offsets(firmware):
    """Map each X70 ui_input_settings field offset to this body's own offset.

    NATIVE_SETTING declares `&ui_input_settings.<field>`, which the linker
    places at the X70 struct offset. Bodies whose layout diverges (X100T shifts
    every field after focus_mode down four bytes) store that field elsewhere."""
    path = stock_facts.ledger_file(firmware, 'ui-input-settings-layout.generated.json')
    try:
        document = card_json(path.read_text())
    except (FileNotFoundError, OSError, ValueError):
        return {}
    if (document.get('schema') != 1 or document.get('firmware') != firmware
            or document.get('base_symbol') != 'ui_input_settings'):
        return {}
    result = {}
    for row in document['fields'].values():
        x70 = row.get('x70_offset')
        offset = row.get('offset')
        if isinstance(x70, str) and isinstance(offset, str):
            result[int(x70, 16)] = int(offset, 16)
    return result


@cache
def _accessor_offsets(firmware):
    """Body offsets of the fields mods read through FM_UI_INPUT
    (lib/stock-settings/exr2/input-fields): their declared addresses are
    already in body space. On the X100T, ea_pixel's +0x54 is also the X70
    offset of focus_mode; no mod publishes focus_mode's address."""
    FIELDS = ('aspect', 'ea_pixel', 'iso', 'noise_reduction')  # input-fields generate.py FIELDS
    path = stock_facts.ledger_file(firmware, 'ui-input-settings-layout.generated.json')
    try:
        rows = card_json(path.read_text())['fields']
    except (FileNotFoundError, OSError, ValueError, KeyError):
        return frozenset()
    return frozenset(int(rows[name]['offset'], 16) for name in FIELDS
                     if isinstance(rows.get(name, {}).get('offset'), str)
                     and rows[name]['offset'] != rows[name].get('x70_offset'))


@cache
def _body_space_settings(firmware_id):
    """Setting ids whose declared value_address is already in body space.

    lib/films derives its picker address from the body's own setter
    (store_fields), so the value is the body offset; the C mods declare
    ``&ui_input_settings.<field>`` at the X70 struct offset. The film-sim
    setting family is the one body-space source."""
    try:
        from tools.walkthroughs.target import stock_setting_ids
        names = stock_setting_ids(firmware_id)
    except (ImportError, ValueError, TypeError, KeyError, FileNotFoundError, OSError):
        return frozenset()
    if not isinstance(names, dict):
        return frozenset()
    return frozenset(value for name, value in names.items()
                     if isinstance(name, str) and name.startswith('UI_SETP_FILM_SIM'))


def native_value_address(camera, address, setting_id=None):
    """The target's own live address of a compiled ui_input_settings field.

    X70-space offsets translate to the body's own layout; lib/films pickers
    and fields read through FM_UI_INPUT already declare the body offset, so
    their address is as-is."""
    if setting_id is not None:
        firmware_id = getattr(getattr(camera, 'catalog', None), 'firmware_id', None)
        if firmware_id is not None and setting_id in _body_space_settings(firmware_id):
            return address
    base = getattr(camera, 'symbols', {}).get('ui_input_settings')
    if base is None:
        return address
    if address - base in _accessor_offsets(camera.catalog.firmware_id):
        return address
    target = _field_offsets(camera.catalog.firmware_id).get(address - base)
    return base + target if target is not None else address


def fn_picker(camera, menu):
    """Read the active Fn transaction through the linked Q/Fn observation ABI.

    Stock presents it in its Fn view, or Focalized UI in its FUNCTION picker
    (tools/focalized_ui/fn_picker.py); either way lib/resources qfn owns the
    session, its binding and the final setting write."""
    from tools.focalized_ui.fn_picker import FOCAL_FN_PICKER, fn_picker as focal_fn_picker
    inventory = camera.inventory
    layout = inventory.qfn
    observation = camera.catalog.data['observation']
    focal = focal_fn_picker(menu) == FOCAL_FN_PICKER
    if (not layout or menu['pointer'] != inventory.symbols.get('x70_qfn_fn_view')
            or not focal and (menu['menu_id'] != observation['fn_popup_menu']
                              or menu['type_code'] != 4
                              or not camera.word(camera.symbols['menu_cursor']
                                                 + inventory.menu['cursor_active']))):
        raise ValueError('Native Fn picker is not active')
    session = camera.word(layout['session'])
    if session != observation['fn_assignment_session']:
        raise ValueError('Native Fn picker has no active Fn session')
    used = camera.word(layout['used'])
    if used > layout['capacity']:
        raise ValueError('Native Fn binding count exceeds the linked capacity')
    active = []
    for index in range(used):
        status = camera.board.read_memory(layout['active'] + index, 1, 0)
        if status not in (b'\0', b'\1'):
            raise ValueError('Invalid native Fn binding activity')
        if status == b'\1':
            active.append(camera.word(layout['bindings'] + 4 * index))
    if len(active) != 1 or not active[0]:
        raise ValueError('Native Fn picker lacks one active setting owner')
    binding, = active
    owner = camera.word(binding + layout['owner'])
    items = inventory.qfn_items(owner)
    if not items or any(not item.get('choice_count') for item in items):
        raise ValueError('Native Fn picker has an unknown choice owner')
    if focal:
        # The FUNCTION picker lists the binding's own action, so the
        # session's binding names the setting.
        settings = {camera.qfn_setting_id(item) for item in items}
        if len(settings) != 1:
            raise ValueError('Native Fn binding names more than one setting')
        setting, = settings
        return dict(qfn_binding=binding, qfn_owner=owner, qfn_session=session,
                    setting_id=setting, picker_action=menu['picker_action'])
    if any(camera.qfn_setting_id(item) != menu['setting_id'] for item in items):
        raise ValueError('Native Fn binding does not match the picker setting')
    return dict(qfn_binding=binding, qfn_owner=owner, qfn_session=session,
                setting_id=menu['setting_id'], menu_id=menu['menu_id'],
                type_code=menu['type_code'])


def option(row, key, *, persisted=False):
    choices = row['values'] if persisted else row['keys']
    try:
        return choices.index(key)
    except ValueError:
        raise ValueError(f'Native stock value {key:#x} is outside {row["identity"]}') from None


def q_values(camera):
    """Read staged native values only for visible stock tiles in active Q.

    Stock's cursor is active in its own Q; Focalized UI's Q leaves it idle."""
    if not camera.inventory.native_settings:
        return {}
    ui = getattr(camera, 'focalized_ui_menu', None)
    if not (camera.word(camera.symbols['menu_cursor']+camera.inventory.menu['cursor_active'])
            or (ui is not None and ui.native_q(camera.board))):
        return {}
    menu = camera.menu()
    if menu['menu_id'] != camera.catalog.grid['menu_code']:
        return {}
    children = {item['child_pointer'] for item in menu['raw_items']}
    return {row['canonical']: option(row, camera.word(native_value_address(camera, row['value_address'], row.get('setting'))), persisted=True)
            for row in camera.inventory.native_settings.values()
            if row['surface_name'] == 'q' and row['node'] in children}
