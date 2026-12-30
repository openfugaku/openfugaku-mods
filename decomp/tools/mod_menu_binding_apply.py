"""The accepted binding-choice callback and the menu record owners it commits for."""
FM_ID_MOD_FIRST = 0x3000
FUNCTION = 'bindings_function'
CALLBACK = 'FM_ControlBinding_setFunction'


def _function_action(inventory):
    """The number of the action every FUNCTION row applies, from the generated declaration table."""
    names = inventory.symbols
    required = ('FM_modActions', 'FM_modActionNames', 'FM_modActionCount', 'FM_actionDecl_' + FUNCTION)
    if any(name not in names for name in required):
        raise ValueError('Binding function action lacks its generated action catalog')
    count = int.from_bytes(inventory.read(names['FM_modActionCount'], 2), 'little')
    found = [index for index in range(count)
             if inventory.string(inventory.word(names['FM_modActionNames'] + index * 4)) == FUNCTION]
    if len(found) != 1:
        raise ValueError('Binding function action is outside the generated action catalog')
    if inventory.word(names['FM_modActions'] + found[0] * 4) != names['FM_actionDecl_' + FUNCTION]:
        raise ValueError('Binding function action points at another declaration')
    return FM_ID_MOD_FIRST + found[0]


def attach(inventory, choices):
    """Attach validated passive commit metadata to the compiled choice list."""
    rows = inventory.control_rows
    if rows is None:
        return
    function_owner = inventory.symbols['bindings_action_row']
    function_action = _function_action(inventory)
    choice_list = choices.get(function_owner)
    if choice_list is None or choice_list['count'] > inventory.items[function_owner]['choice_capacity']:
        raise ValueError('Binding apply metadata has no compiled function choice list')
    matches = inventory.elf.get_symbol_by_name(CALLBACK) or []
    # A Thumb function's address carries its mode in bit 0.
    if (len(matches) != 1 or matches[0]['st_info']['type'] != 'STT_FUNC'
            or matches[0]['st_value'] != rows.callback or matches[0]['st_shndx'] == 'SHN_UNDEF'):
        raise ValueError('Binding apply callback differs from its compiled function')
    if not inventory.elf.get_section(matches[0]['st_shndx'])['sh_flags'] & 4:
        raise ValueError('Binding apply callback is not in executable code')

    controls = []
    for control in rows.controls:
        row_owner = inventory.symbols[control.row]
        row = inventory.items.get(row_owner)
        if row is None or row['mod'] != 'controls' or bool(row['open_page']) != bool(control.positions):
            raise ValueError('Binding apply metadata disagrees with the control row layout')
        choice_owner = function_owner if control.positions else row_owner
        if inventory.items[choice_owner]['choice_capacity'] < choice_list['count']:
            raise ValueError('Binding apply owner cannot represent the compiled function choices')
        controls.append(dict(control=control.stored, row_owner=row_owner,
                             choice_owner=choice_owner, function_item=control.function_item))
    choice_list['accepted_apply'] = dict(callback=rows.callback, function_owner=function_owner,
                                         function_action=function_action, controls=controls)
    # Every FUNCTION row lists the one compiled catalog.
    inventory.action_choice_owners[function_action] = function_owner
