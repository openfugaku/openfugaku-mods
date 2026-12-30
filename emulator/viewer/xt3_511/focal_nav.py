"""Native navigation of the X-T3 Focal menu for walkthroughs: physical keys only, state read from RAM.

Every function takes the `XT3Camera`; it presses ADC ladder buttons and reads the page the Focalized UI
publishes (`Xt3FocalizedUIMenu`), so a guide never calls into the firmware. A picker applies through the
mod's own handler, exactly as the keypad does. Text is the UTF-8 the page drew, without the leading
private-use icon glyph of a row or choice."""
import struct

PRIVATE_USE = ''.join(chr(c) for c in range(0xe000, 0xf900))


def clean(text):
    """A drawn caption without its leading icon glyphs."""
    return text.lstrip(PRIVATE_USE).strip()


def _text(buffer):
    return bytes(buffer).split(b'\0')[0].decode('utf-8', 'replace')


def state(camera):
    return camera.focalized_ui_menu.state(camera.board)


def window(camera):
    """The listed rows as (caption, value) pairs, first listed row first."""
    current = state(camera)
    return [(clean(_text(current.labels[i])), clean(_text(current.values[i]))) for i in range(current.window_count)]


def focused(camera):
    """(caption, value) of the focused row."""
    current = state(camera)
    return window(camera)[current.row - current.top]


def choice_label(camera):
    """The caption of the focused picker choice."""
    current = state(camera)
    return clean(_text(current.picker_labels[current.choice - current.picker_top]))


def mod_int(camera, name):
    """A mod variable as a signed 32-bit integer."""
    return struct.unpack('<i', camera.read(camera.mod_address(name), 4))[0]


def local_symbol(camera, name):
    """The address of a file-local symbol of the mods' link (the build's mods.elf symbol table)."""
    from elftools.elf.elffile import ELFFile
    with open(camera.inventory.build / 'mods.elf', 'rb') as handle:
        for symbol in ELFFile(handle).get_section_by_name('.symtab').iter_symbols():
            if symbol.name == name:
                return symbol['st_value']
    raise KeyError(name)


def local_int(camera, name):
    return struct.unpack('<i', camera.read(local_symbol(camera, name), 4))[0]


# Page ownership

def page_open(camera):
    return camera.published_snapshot() is not None


def open_page(camera):
    """MENU/OK from the shooting screen opens the Focal page on its first tab. A guide starts on the shooting
    screen: MENU/OK on an open page would act on its focused row instead."""
    assert not page_open(camera), ('the Focal page is already open', camera.state())
    camera.press('menu_ok', until=lambda: page_open(camera) and state(camera).tabs > 0,
                 description='the Focal page to open')
    assert camera.page_kind() == 'rows', camera.state()
    _assert_rows_accepted(camera)


def _assert_rows_accepted(camera):
    """lib/menu's status: any refused declaration (a list longer than its declared capacity, a full pool) drops
    every FujiMod row and leaves a page that looks like stock's."""
    try:
        status = camera.word(camera.mod_address('xpp_menu_status'))
    except KeyError:
        return                              # a card without lib/menu's engine
    assert status == 0, f'lib/menu refused the card\'s rows: xpp_menu_status {status:#x}'


def close_page(camera):
    """BACK until the page is gone and the shooting screen returns. Each BACK waits for the page's own level to
    drop (picker closed, then one group up): leaving a picker or group changes no stock UI word, menu flag or
    cursor row, so the press's default wait does not see it on the camera."""
    def level():
        current = state(camera)
        return (current.picker, current.depth)
    while page_open(camera) and any(level()):
        before = level()
        camera.press('back', until=lambda before=before: not page_open(camera) or level() < before,
                     description='BACK out of the picker or group')
    if page_open(camera):
        camera.press('back', until=lambda: not page_open(camera), description='the page to close')
    assert camera.menu_open() == 0, camera.state()


# Rows and groups

def rail_to(camera, tab):
    """Move the rail to tab index `tab` and focus its rows. A rail that has not reached it after a lap and a few
    presses fails, naming the tabs it passed, instead of pressing on: a press that moves the rail two tabs can step
    over `tab` on every lap."""
    if not state(camera).rail:
        camera.press('left', until=lambda: state(camera).rail == 1, description='the rail focus')
    passed = [state(camera).tab]
    while passed[-1] != tab:
        if len(passed) > state(camera).tabs + 3:
            raise AssertionError(f'the rail never reached tab {tab}; it went {passed}')
        before = passed[-1]
        camera.press('down' if tab > before else 'up', until=lambda before=before: state(camera).tab != before,
                     description='the next tab')
        passed.append(state(camera).tab)
    camera.press('right', until=lambda: state(camera).rail == 0, description='the row focus')


def tab_titles(camera):
    current = state(camera)
    return [clean(_text(current.tab_titles[i])) for i in range(current.tabs)]


def tab_index(camera, title):
    """The rail position of the tab captioned `title`, from the page's own tab titles: the bodies' stock menus are
    different trees, so a tab's position is not carried from one to another."""
    titles = tab_titles(camera)
    if titles.count(title) != 1:
        raise AssertionError(f'the {camera.BODY} Focal rail shows {title!r} {titles.count(title)} times: {titles}')
    return titles.index(title)


def goto_index(camera, index):
    for _ in range(state(camera).rows + 2):
        row = state(camera).row
        if row == index:
            return
        camera.press('down' if index > row else 'up', until=lambda row=row: state(camera).row != row,
                     description='the row')
    raise AssertionError(f'row {index} unreachable')


def goto_row(camera, label):
    """Move the focus to the row captioned `label` of the list shown."""
    for _ in range(state(camera).rows + 2):
        current = state(camera)
        names = [name for name, _ in window(camera)]
        assert 0 <= current.row - current.top < len(names), (label, current.tab, current.depth, current.row, current.top,
                                                            current.rows, names)
        if names[current.row - current.top] == label:
            return current
        if label in names:
            wanted = current.top + names.index(label)
        elif current.row + 1 < current.rows:
            wanted = current.row + 1
        else:
            goto_index(camera, 0)
            continue
        before = current.row
        camera.press('up' if wanted < current.row else 'down',
                     until=lambda before=before: state(camera).row != before, description=f'the row {label}')
    raise AssertionError(f'no row {label} in {window(camera)}')


def row_labels(camera):
    """Every row caption of the list shown, in order, walking DOWN from the first row."""
    goto_index(camera, 0)
    count = state(camera).rows
    labels = [None] * count
    for index in range(count):
        goto_index(camera, index)
        current = state(camera)
        for offset, (name, _) in enumerate(window(camera)):
            if current.top + offset < count:
                labels[current.top + offset] = name
    return labels


def enter_group(camera, label):
    goto_row(camera, label)
    depth = state(camera).depth
    camera.press('menu_ok', until=lambda: state(camera).depth == depth + 1, description=f'the group {label}')


def leave_group(camera):
    depth = state(camera).depth
    camera.press('back', until=lambda: state(camera).depth == depth - 1, description='the list above')


def enter_custom_page(camera, slot):
    """The CUSTOM `slot` + 1 page of EDIT/SAVE CUSTOM SETTING, from the list that has that row. While it is
    open the slot's values are the live settings."""
    enter_group(camera, 'EDIT/SAVE CUSTOM SETTING')
    assert all(name.startswith('CUSTOM') for name, _ in window(camera)[:7]), window(camera)
    goto_index(camera, slot)
    depth = state(camera).depth
    camera.press('menu_ok', until=lambda: state(camera).depth == depth + 1, description=f'the CUSTOM {slot + 1} page')


def leave_custom_page(camera, *, save):
    """BACK on a CUSTOM page asks SET OK?: OK keeps the edits in the slot, CANCEL drops them. Both bring the
    camera's own settings back and end on the list of slots."""
    depth = state(camera).depth
    camera.press('back', until=lambda: state(camera).picker == 1, description='the SET OK? question')
    assert picker_choices(camera) == ['OK', 'CANCEL'], picker_choices(camera)
    move_choice(camera, 0 if save else 1)
    camera.press('menu_ok', until=lambda: state(camera).depth == depth - 1 and not state(camera).picker,
                 description='the list of custom settings')


# Pickers

def open_picker(camera, label):
    """OK on the row `label`: its picker opens on the current choice."""
    goto_row(camera, label)
    camera.press('menu_ok', until=lambda: state(camera).picker == 1, description=f'the picker of {label}')
    current = state(camera)
    assert camera.page_kind() == 'picker' and current.choices >= 1, current.choices
    return current


def picker_item(camera):
    """The symbol name of the lib/menu item whose picker is open, or None (a stock setting's picker, or a build
    the adapter observes no menu coverage of)."""
    coverage = getattr(camera, 'menu_coverage', None)
    return None if coverage is None else coverage.picker_item()


def move_choice(camera, index):
    """Focus choice `index` of the open picker; bounded as `rail_to` is."""
    passed = [state(camera).choice]
    while passed[-1] != index:
        if len(passed) > state(camera).choices + 3:
            raise AssertionError(f'the picker never reached choice {index}; it went {passed}')
        before = passed[-1]
        camera.press('down' if index > before else 'up', until=lambda before=before: state(camera).choice != before,
                     description='the choice')
        passed.append(state(camera).choice)


def picker_choices(camera):
    """Every choice caption of the open picker, in order; leaves the focus on the last choice."""
    labels = []
    for index in range(state(camera).choices):
        move_choice(camera, index)
        labels.append(choice_label(camera))
    return labels


def apply_choice(camera, index):
    """Focus choice `index` of the open picker and apply it with OK; returns the page state after it closes."""
    before = state(camera)
    count, refused = before.apply_count, before.apply_refused
    move_choice(camera, index)  # a live picker (film simulation) applies on the move itself
    camera.press('menu_ok', until=lambda: state(camera).picker == 0, description='the choice to apply')
    current = state(camera)
    # the film picker applies through stock and does not count: callers check the applied value. Both counters
    # only grow for the life of the page state (an earlier refusal stays counted), so compare with this apply's start.
    assert current.apply_count >= count and current.apply_refused == refused, (
        count, current.apply_count, refused, current.apply_refused)
    return current


def set_row(camera, label, choice):
    """Open the picker of row `label` and apply the choice captioned `choice`; asserts the row shows it."""
    open_picker(camera, label)
    labels = picker_choices(camera)
    apply_choice(camera, labels.index(choice))
    wait_row_shows(camera, label, choice)


def wait_row_shows(camera, label, text):
    """Run until the page has re-read its rows and row `label` shows `text`: the page redraws its list after the
    picker closes, which takes many instructions, so the window may still hold the old value at that moment."""
    camera.wait_until(lambda: dict(window(camera)).get(label) == text, f'the row {label} to show {text}')


def walk_picker(camera, guide, label, read=None, expected=lambda index: index, *, only=None, observe=None):
    """Select, apply and check every choice of the picker of row `label`, then restore the first value.

    `read()` is the mod's own state (a variable) and `expected` what it holds, a function of the choice index or a dict by choice caption. With no
    `read`, the state is the stock setting the page applied (`value`) and each choice's own key. After each apply
    the row shows the choice, the page counted one apply and none refused, and the state equals the expectation.
    The choice the picker opened on is applied last, so the setting ends as it began. Each picker is opened once per
    choice and moved one choice at a time, so a long list costs presses linear in its length.
    On a lib/menu item's picker each apply is that item's native commit, and the checks after it are its option's
    illustrated postconditions (`camera.verify_option`).
    `only` names the choice indices to apply before the first one, all by default. `observe(camera, guide)` reads the
    list in an illustrated step before the first move (heroes.py observe_options).
    Returns the captions of the choices it applied, in picker order."""
    opened = open_picker(camera, label)
    if observe is not None:
        with guide.step(f'Open the {label} choices'):
            observe(camera, guide)
    original, count = opened.picker_current, opened.choices
    assert count >= 2, (label, count)
    item = picker_item(camera)
    labels, keys = {}, {}
    others = [i for i in range(count) if i != original and (only is None or i in only)]
    # OK on the held choice applies nothing, so the first value alone is applied after its neighbour.
    order = (others or [(original + 1) % count]) + [original]
    for turn, index in enumerate(order):
        if turn:
            open_picker(camera, label)
        move_choice(camera, index)
        labels[index], keys[index] = choice_label(camera), state(camera).choice_key
        if turn == 0 and read is None:
            read, expected = (lambda: state(camera).value), (lambda i: keys[i])
        with guide.step(f'Choose {label} > {labels[index]}'):
            apply_choice(camera, index)
        want = expected[labels[index]] if isinstance(expected, dict) else expected(index)

        def applied(camera, guide, index=index, want=want):
            wait_row_shows(camera, label, labels[index])
            assert read() == want, (label, labels[index], read(), want)
        if item is None:
            applied(camera, guide)
        else:
            def verify(camera, guide, index=index):
                with guide.step(f'View {label} > {labels[index]}'):
                    applied(camera, guide)
            camera.verify_option(item, keys[index], verify)
    names = [labels[i] for i in sorted(labels)]
    assert len(set(names)) == len(order), (label, names)
    return names


def _goto_table_row(camera, row):
    """Focus one row of `FocalMenuCoverage.route` in the list shown; returns its drawn caption. A declared row is
    found by its caption. A stock row has none to look for, so it is reached by its table index, which is its list
    index only while the page lists every row of the table (rows of the page's own come after them)."""
    index, label, count = row
    if label is not None:
        goto_row(camera, label)
    elif state(camera).rows < count:
        raise LookupError(f'The page lists {state(camera).rows} of the {count} table rows: row {index} is not located')
    else:
        goto_index(camera, index)
    return focused(camera)[0]


def reach_item(camera, item):
    """Focus the row of the declared lib/menu item `item` (a symbol name) on the open page, whichever tab and
    groups lead to it (`FocalMenuCoverage.route`); returns its drawn caption."""
    coverage = getattr(camera, 'menu_coverage', None)
    if coverage is None:
        raise LookupError('Declared menu items require a build with a catalog menu manifest')
    tab, hops, row = coverage.route(item)
    while state(camera).depth:
        leave_group(camera)
    rail_to(camera, tab)
    for hop in hops:
        enter_group(camera, _goto_table_row(camera, hop))
    return _goto_table_row(camera, row)


def apply_menu_choice(camera, guide, item, index, label, *, hold=1.5, observe=None, row_step=True, choice_step=True):
    """Choose option `index` (captioned `label`) of the declared value row `item` on the Focal page, as
    `tools.walkthroughs.framing.outcomes.apply_menu_choice` does on a decoded menu. Opens the page from the
    shooting screen and closes it again; a page the caller opened stays open on the row's list.

    The picker must be the item's own and its focused choice must have the key and caption asked for. The page
    re-reads the row after the apply, so the row showing the caption is the commit's illustrated postcondition
    (`camera.verify_option`). Confirming the choice the picker opened on commits nothing (the page applies only a
    different one), so then the row alone is checked."""
    from contextlib import nullcontext
    from tools.walkthroughs.framing.outcomes import guide_step
    opened = not page_open(camera)
    if opened:
        open_page(camera)
    with guide_step(guide, f'Choose {camera.menu_coverage.label(item)}', hold=hold) if row_step else nullcontext():
        row = reach_item(camera, item)
    with guide_step(guide, f'Choose {label}', hold=hold) if choice_step else nullcontext():
        current = open_picker(camera, row).picker_current
        assert picker_item(camera) == item, (item, picker_item(camera))
        if choice_step and observe is not None:
            observe(camera, guide)
        move_choice(camera, index)
        shown = state(camera).choice_key, choice_label(camera)
        assert shown == (index, label), (item, shown, (index, label))
    apply_choice(camera, index)

    def verify(camera, guide):
        with guide.step(f'{row} shows {label}'):
            wait_row_shows(camera, row, label)

    if current == index:
        verify(camera, guide)
    else:
        camera.verify_option(item, index, verify)
    if opened:
        close_page(camera)


def choose_label(camera, label, choice):
    """Open the picker of row `label` and apply the choice captioned `choice`, moving DOWN from the current one."""
    opened = open_picker(camera, label)
    for _ in range(opened.choices):
        if choice_label(camera) == choice:
            break
        before = state(camera).choice
        camera.press('down', until=lambda before=before: state(camera).choice != before, description='the next choice')
    else:
        raise AssertionError(f'no choice {choice} in the picker of {label}')
    return apply_choice(camera, state(camera).choice)


def row_values(camera, labels):
    """The value shown on each named row, read by moving the focus to it."""
    values = {}
    for label in labels:
        goto_row(camera, label)
        values[label] = focused(camera)[1]
    return values
