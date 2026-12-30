"""USB WEBCAM is the one switch: with it ON the cable is the webcam, whatever CONNECTION MODE is saved as.

The emulated camera starts with stock's default PC connection mode, USB CARD READER, and no fixture stands in for
the setting (other webcam guides read it as a tether mode through one). What makes the tether connection a webcam
needs is the row alone; the setting changes only where a guide chooses another mode in stock's own list.

Three things say what the camera's saved connection mode is, and each is read at every stage:

- the stored value: the byte stock's own setter writes and its getter reads, in settings bank 0 (`stored`);
- the camera's CONNECTION MODE row and list under SET UP > CONNECTION SETTING: the caption stock's own tables
  give for the value stock's menu read returns (`setp_effective_get`). The usb-webcam mod has no table of the
  setting's values; the caption USB CARD READER is stock's text;
- what the cable is with the row OFF: stock's card reader connection, by stock's own function mode word and
  the descriptors the computer reads.

`one_switch`: row OFF is the card reader; row ON is the webcam, and frames flow; the row and the list go on showing
USB CARD READER, and the stored value does not change. With the cable in stock takes no other choice: it disables its
CONNECTION MODE row, which the page then draws dimmed and does not open. With the cable out and the row still ON the
user chooses USB TETHER SHOOTING AUTO in stock's own list: stock itself stores it (its one store instruction for the
setting is watched: it runs for that choice and at no other time), and the next plug is the webcam again, with frames.
Row OFF is then the new choice: shown, stored, and stock's tether device on the cable. The serial flash holds at the
end what it held at the start.

`card_reader_again`: the way back, from a start of its own. After USB TETHER SHOOTING AUTO was chosen with the row ON,
the same list with the row OFF stores USB CARD READER again, and the cable is the card reader it was, descriptor for
descriptor.

`settings_save`: the camera saves its settings itself, at power-off, with the row ON (AUTO POWER OFF switches it
off; the emulated X-S10 has no power switch). The settings it wrote hold USB CARD READER, and a camera started
from that flash, with the row OFF as after every start, shows USB CARD READER and is the card reader on the
cable."""
import hashlib

from fujimod.walkthroughs import walkthrough

from decomp.mods.focalized_ui.xs10.walkthroughs import _handoff as handoff
from emulator.viewer.xt3_511 import focal_nav as nav
from emulator.viewer.xt4_212.stock_menu import StockMenu
from . import _usb as usb
from .webcam import ROW, choose_row, frames, stock_tether, stopped, video_endpoint

GROUP, SETTING = 'CONNECTION SETTING', 'CONNECTION MODE'
CARD_READER, TETHER_AUTO = 'USB CARD READER', 'USB TETHER SHOOTING AUTO'
# The setting's byte in a settings bank: stock's setter case stores the value at bank + 0x1c5 (strb at
# 0x010ca3a8) and its getter case reads it there.
STORED_OFFSET = 0x1c5
STORED_CARD_READER, STORED_TETHER_AUTO = 0, 2
PROPERTY = 0x1a8                # the setting's id
STORE_SITE, STORE_WORD = 0x010ca3a8, 0xe5c341c5     # strb r4, [bank, #0x1c5], in stock's store routine


def bank(camera):
    """(address, size) of settings bank 0, the settings the camera runs with and saves."""
    declared = camera.target['audit']['persistent']['settings_bank0']
    return int(declared['address'], 16), int(declared['size'], 16)


def stored(camera):
    """The stored PC connection mode value."""
    return camera.read(bank(camera)[0] + STORED_OFFSET, 1)[0]


def wanted(camera):
    """lib/usb-function's own byte: 1 while the function wants the camera to set its kind of connection up."""
    return usb.mod_bytes(camera, 'function.c', 'connection_wanted')[0]


def dimmed(camera):
    """Whether the page draws the focused row dimmed: stock answers "disabled" for it."""
    state = nav.state(camera)
    return camera.read(nav.local_symbol(camera, 'xt3_row_dimmed') + state.row - state.top, 1) != b'\0'


def shown(camera, guide, title, caption):
    """The card's page, SET UP > CONNECTION SETTING > CONNECTION MODE, from the shooting screen and back: the row, not
    dimmed, says `caption`. Where the page has a list of its own for the row, that list opens on `caption` too; it is
    left with BACK, since it takes no choice of this setting today, whatever the USB WEBCAM row is (see
    `choose_in_stock_list`). A page that hands the row to stock's list has none (its `opens` flag is 0): what stock's
    list opens on is checked where a guide chooses in it. `title` names the guide step that shows the page; None for
    a camera that is not the guide's own (its screen is not the one a step records)."""
    nav.open_page(camera)
    titles = nav.tab_titles(camera)
    assert titles.count('SET UP') == 1, titles
    nav.rail_to(camera, titles.index('SET UP'))
    nav.enter_group(camera, GROUP)
    state = nav.goto_row(camera, SETTING)
    row, listed, choices = nav.focused(camera)[1], None, None
    assert row == caption and not dimmed(camera), (row, caption, dimmed(camera))
    own_list = bool(state.opens[state.row - state.top])
    if own_list:
        opened = nav.open_picker(camera, SETTING)
        assert nav.state(camera).choice == opened.picker_current, (nav.state(camera).choice, opened.picker_current)
        listed, choices = nav.choice_label(camera), opened.choices
        assert listed == caption, (listed, caption)
    if title is not None:
        with guide.step(title):
            pass
    if own_list:
        camera.press('back', until=lambda: nav.state(camera).picker == 0, description='the list to close')
    after = nav.focused(camera)[1]
    assert after == caption, (after, caption)
    nav.close_page(camera)
    assert camera.focal_health().error == 0
    return dict(row=row, page_has_a_list=own_list, list_opens_on=listed, choices=choices, row_after=after)


def disabled_with_cable(camera, guide, title):
    """With the cable in stock's answer for its CONNECTION MODE row is "disabled" (`menucom_request`): the page draws the row dimmed, and MENU/OK on it opens nothing."""
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_titles(camera).index('SET UP'))
    nav.enter_group(camera, GROUP)
    nav.goto_row(camera, SETTING)
    assert dimmed(camera), nav.state(camera)
    with guide.step(title):
        camera.press('menu_ok', until=False, description=f'MENU/OK on the dimmed {SETTING} row')
    assert nav.page_open(camera) and nav.state(camera).picker == 0, nav.state(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0


def table_property(camera, table):
    """The setting a stock menu table belongs to."""
    fields = {field['name']: field['offset'] for field in camera.target['menu_layout']['table_header']['fields']}
    return int.from_bytes(camera.read(table + fields['property'], 2), 'little')


def stop_in_connection_list(camera, menu, holds):
    """Hand the focused Focal row of SET UP > CONNECTION SETTING to stock and stop in stock's CONNECTION SETTING list, the
    one for which `holds()` is true. In SET UP, whose menu runs in another UI mode, stock takes the DISP/BACK that stops
    the hand-over too and goes one list up, to its SET UP list; MENU/OK on the row the cursor is on then opens the list
    again. `handoff.stop_in_stock` checks that the loading ring is gone and the Focal page shut. Returns the list."""
    found = []

    def rows_to_it():
        return [index for index, row in enumerate(camera.menu_table(menu.node())) if row['child'] == found[0]]

    def list_open():
        if not (camera.menu_open() and menu.node()):
            return False
        if holds():
            found[:] = [menu.node()]
        return bool(found) and (menu.node() == found[0] or len(rows_to_it()) == 1)

    handoff.stop_in_stock(camera, list_open)
    if menu.node() != found[0]:
        assert rows_to_it() == [menu.cursor()], (hex(menu.node()), rows_to_it(), menu.cursor())
        camera.press('menu_ok', until=lambda: menu.node() == found[0], description="stock's CONNECTION SETTING list again")
        handoff.run(camera, 1.5)
    assert camera.menu_open() and menu.node() == found[0] and holds(), camera.state()
    return found[0]


def choose_in_stock_list(camera, guide, value, title):
    """Choose stored value `value` in the camera's own CONNECTION MODE list, with keys, from the shooting screen and
    back to it. The card's page lists the setting too, but every choice there is refused: the page asks stock's
    setp_check_dependencies first, and for this setting that answers 0 for every entry, a constant that says no task
    has to be told and that stock's own list stores without asking for. So the guide enters stock's menu by a row of
    the same group that the page hands to stock (PC AUTO SAVE's first row, a screen stock draws itself), stops in
    stock's CONNECTION SETTING list with a key on the way, and opens the row whose list belongs to the setting."""
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_titles(camera).index('SET UP'))
    nav.enter_group(camera, GROUP)
    ways = [label for label in nav.row_labels(camera) if label.startswith('PC AUTO SAVE')]
    assert len(ways) == 1, ways
    nav.enter_group(camera, ways[0])
    nav.goto_index(camera, 0)
    menu = StockMenu(camera)

    def rows():
        return [index for index, row in enumerate(camera.menu_table(menu.node()))
                if row['child'] and table_property(camera, row['child']) == PROPERTY]

    page = stop_in_connection_list(camera, menu, lambda: len(rows()) == 1)
    found = rows()
    menu.move_to(found[0])
    assert table_property(camera, menu.open_highlighted()) == PROPERTY, hex(menu.node())
    opens_on = menu.keys()[menu.cursor()]
    menu.move_to(menu.keys().index(value))     # the list's row keys are the stored values for the two entries used
    with guide.step(title):
        pass
    menu.choose(page)
    menu.close()
    usb.wait(camera, lambda: camera.mode() == camera.catalog.modes['record'], 'the shooting screen')
    camera.settle(camera.catalog.data['execution']['quiet_instructions'])
    return dict(opens_on=opens_on, chosen=value, stored=stored(camera))


class Stores:
    """The values stock's one store instruction for the setting has written, since the last `taken`."""

    def __init__(self, camera, points):
        from fujimod.emulator import registers
        assert camera.u32(STORE_SITE) == STORE_WORD, hex(camera.u32(STORE_SITE))
        self.values = []
        points.add({STORE_SITE: lambda cpu, core, pc: self.values.append(cpu.reg_read(registers.R4) & 0xff)})

    def taken(self):
        values, self.values[:] = list(self.values), []
        return values


def card_reader(camera, seen):
    """Stock's card reader connection: stock's own function mode 2, Fujifilm's vendor ID, and not the function's.
    (The emulated card reader shows the computer the device descriptor of stock's tether device and a
    configuration that differs from it in the interrupt endpoint only; stock's mode word tells them apart.)"""
    assert seen['function_mode'] == usb.MODE_CARD_READER, seen
    assert seen['vendor_product'].startswith('04cb:') and seen['vendor_product'] != '04cb:ff80', seen
    assert not usb.mod_state(camera)['claimed']


def webcam(camera, seen):
    assert seen['vendor_product'] == '1209:0001' and seen['function_mode'] == usb.MODE_TETHER, seen
    assert tuple(bytes.fromhex(seen['device'])[4:7]) == (0xef, 2, 1) and usb.mod_state(camera)['claimed']


def connection(camera, guide, title, check):
    """Plug the cable in: the host and the connection's identity, which `check` accepts."""
    with guide.step(title):
        host = usb.plug(camera)
        seen = usb.identity(camera, host)
    check(camera, seen)
    return host, seen


def stream(camera, host, seen, log, count=2):
    """The computer opens the camera, reads `count` frames and closes it."""
    usb.commit(host, 2)
    frames(camera, host, video_endpoint(bytes.fromhex(seen['configuration'])), 2, count, log)
    usb.stop(host)
    stopped(camera, host)


def not_the_function(camera, points, asked=0):
    """The calls since the last look: the connection was stock's, and none of the function's routines ran. A tether
    connection asks the function once whether it takes it (`asked`: stock's protocol lookup, which it does not make
    for the card reader); with the row OFF the answer is no, and stock goes on with its own protocol."""
    calls = points.taken()
    ran = {f'{source}:{name}': calls[f'{source}:{name}'] for source, name in usb.FUNCTION}
    assert ran == dict.fromkeys(ran, 0) | {'webcam.c:claim': asked}, calls
    assert calls['function.c:protocol_get'] == asked and not usb.mod_state(camera)['claimed'], calls
    return calls


def row_off_as_started(camera, guide, points):
    """The camera as it starts, the row OFF and USB CARD READER stored: the cable is stock's card reader, and none of
    the function's routines runs. Returns the card reader's identity and the calls, with the cable out again."""
    assert usb.mod_state(camera)['row'] == 0 and wanted(camera) == 0 and stored(camera) == STORED_CARD_READER
    _, reader = connection(camera, guide, f'{ROW} off, plug the USB cable in: the camera is the card reader',
                           card_reader)
    calls = not_the_function(camera, points)
    usb.unplug(camera)
    return reader, calls


def unchanged_flash(camera, flash, report):
    """Nothing persistent: the serial flash holds what it held when the guide started."""
    assert camera.board.nor_medium() == flash, 'the serial flash changed'
    report['flash'] = dict(bytes=len(flash), sha256=hashlib.sha256(flash).hexdigest(), changed=False)


def choose_tether_with_row_on(camera, guide, stores):
    """The cable out, the row ON: the user chooses another mode in stock's own list. Stock stores it, as it does
    without the mod."""
    chosen = choose_in_stock_list(camera, guide, STORED_TETHER_AUTO,
                                  f'The camera\'s own {SETTING} list with {ROW} on: choose {TETHER_AUTO}')
    written = stores.taken()
    assert chosen['opens_on'] == STORED_CARD_READER and chosen['stored'] == STORED_TETHER_AUTO, chosen
    assert written and set(written) == {STORED_TETHER_AUTO}, written
    assert wanted(camera) == 1
    return dict(list=chosen, stock_stores=written)


@walkthrough('USB WEBCAM alone makes the cable a webcam; CONNECTION MODE is stored and shown as the user chose it',
             role='test')
def one_switch(camera, guide):
    report = usb.Evidence(camera)
    points = usb.Points(camera)
    points.count(usb.HOOKS + usb.FUNCTION)
    stores = Stores(camera, points)
    flash = camera.board.nor_medium()

    # Row OFF, as the camera starts: the card reader.
    reader, calls = row_off_as_started(camera, guide, points)
    report['row_off'] = dict(identity=reader, calls=calls, stored=stored(camera))

    # Row ON, and nothing else: the cable is the webcam and frames flow. The stored value is the user's.
    choose_row(camera, guide, 'ON')
    assert wanted(camera) == 1 and stored(camera) == STORED_CARD_READER
    kept = shown(camera, guide, f'{SETTING} with {ROW} on: still {CARD_READER}', CARD_READER)
    host, video = connection(camera, guide, f'{ROW} on, plug the USB cable in: the camera is a USB video device',
                             webcam)
    log = report['frames'] = []
    stream(camera, host, video, log)
    assert stored(camera) == STORED_CARD_READER and not stores.taken()
    report['row_on'] = dict(identity=video, calls=points.taken(), stored=stored(camera), connection_mode=kept)

    # With the cable in stock takes no choice of this setting; the connection goes on working.
    disabled_with_cable(camera, guide, f'{SETTING} with the cable in: dimmed, MENU/OK opens nothing')
    assert stored(camera) == STORED_CARD_READER and not stores.taken()
    stream(camera, host, video, log, 1)
    usb.unplug(camera)

    # Another mode chosen with the row ON and the cable out: the next plug is the webcam again, and it streams.
    choice = choose_tether_with_row_on(camera, guide, stores)
    host, again = connection(camera, guide, f'{ROW} on, plug the cable in again: still the USB video device', webcam)
    assert again == video, (again, video)
    stream(camera, host, again, log, 1)
    usb.unplug(camera)
    points.taken()
    report['choice_with_row_on'] = dict(choice, identity_after_replug=again)

    # Row OFF: the new choice, not the one from before the row was ON. Shown, stored and on the cable.
    choose_row(camera, guide, 'OFF')
    assert wanted(camera) == 0 and stored(camera) == STORED_TETHER_AUTO
    new = shown(camera, guide, f'{SETTING} with {ROW} off: {TETHER_AUTO}, as chosen', TETHER_AUTO)
    _, tether = connection(camera, guide,
                           f'{ROW} off, plug the cable in: the camera is its own tether device, as chosen',
                           lambda _, seen: stock_tether(seen))
    report['row_off_new_choice'] = dict(identity=tether, calls=not_the_function(camera, points, asked=1),
                                        stored=stored(camera), connection_mode=new)
    usb.unplug(camera)
    assert not stores.taken()
    unchanged_flash(camera, flash, report)
    report['calls'] = dict(points.totals)


@walkthrough('USB CARD READER chosen again with USB WEBCAM off: the cable is the card reader it was', role='test')
def card_reader_again(camera, guide):
    report = usb.Evidence(camera)
    points = usb.Points(camera)
    points.count(usb.HOOKS + usb.FUNCTION)
    stores = Stores(camera, points)
    flash = camera.board.nor_medium()
    reader, calls = row_off_as_started(camera, guide, points)
    report['row_off'] = dict(identity=reader, calls=calls, stored=stored(camera))
    choose_row(camera, guide, 'ON')
    report['choice_with_row_on'] = choose_tether_with_row_on(camera, guide, stores)
    choose_row(camera, guide, 'OFF')
    assert wanted(camera) == 0 and stored(camera) == STORED_TETHER_AUTO
    points.taken()

    # With the row OFF the same list stores the first mode again: the card reader, descriptor for descriptor.
    assert not stores.taken()
    chosen = choose_in_stock_list(camera, guide, STORED_CARD_READER,
                                  f'The camera\'s own {SETTING} list with {ROW} off: choose {CARD_READER}')
    written = stores.taken()
    assert chosen['opens_on'] == STORED_TETHER_AUTO and chosen['stored'] == STORED_CARD_READER, chosen
    assert written and set(written) == {STORED_CARD_READER}, written
    _, after = connection(camera, guide, f'{ROW} off, plug the cable in: the camera is the card reader it was',
                          card_reader)
    assert after == reader, (after, reader)
    report['choice_with_row_off'] = dict(list=chosen, stock_stores=written, identity=after,
                                         calls=not_the_function(camera, points))
    usb.unplug(camera)
    unchanged_flash(camera, flash, report)
    report['calls'] = dict(points.totals)


POWER_GROUP, POWER_ROW = 'POWER MANAGEMENT', 'AUTO POWER OFF'
# The fourth of the six times, 30 SEC (the list draws its digits as glyphs, so the choice is taken by place and
# checked by its unit): soon, and long enough for the guide's steps after the restart.
POWER_OFF_CHOICE, POWER_OFF_UNIT, POWER_OFF_SECONDS = 3, 'SEC', 30
POWER_OFF_OFFSET = 0x1a8        # AUTO POWER OFF's byte in a settings bank: the place of the choice
# The lowest serial flash sector stock's settings save has been seen to write (0x3d80000 and 0x3fa0000 from the
# emulated camera's own flash, 0x3da0000 and 0x3fd0000 from a camera's backup): the firmware image and the
# configuration store (0x3500000 to 0x3980000) are below it.
SETTINGS_STORE_START = 0x3d80000
# Stock's one-shot timer routine (r0: milliseconds, r2: the callback) and the callback of the switch-off's wait for the
# sensor cleaning (`shorten_the_cleaning_wait`).
TIMER_START, CLEANING_LIMIT_OVER, CLEANING_LIMIT_MS = 0x01286ce4, 0x0248f918, 300
SECOND = 330_000_000            # guest instructions in about one camera second at the declared execution clock


def serial_flash(camera):
    """The serial flash as the camera has left it, or None while a flash command is in flight. The emulated
    X-S10's flash image ends below stock's settings store, so pages written past its end extend it."""
    from tools.sd_boot.xp4_settings_diff import read_board_nor
    try:
        return read_board_nor(camera.board)
    except RuntimeError:
        return None


def changed(before, after):
    """Offsets at which two flash images differ; the shorter one continues erased."""
    size = max(len(before), len(after))
    a, b = before.ljust(size, b'\xff'), after.ljust(size, b'\xff')
    out, step = [], 1 << 16
    for start in range(0, size, step):
        if a[start:start + step] != b[start:start + step]:
            out += [start + i for i in range(min(step, size - start)) if a[start + i] != b[start + i]]
    return out


def choose_auto_power_off(camera, guide):
    """SET UP > POWER MANAGEMENT > AUTO POWER OFF > 30 SEC: the guide's way to a power-off, since the emulated
    X-S10 has no power switch. It is a setting change of the guide's own, which the camera then saves."""
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_titles(camera).index('SET UP'))
    nav.enter_group(camera, POWER_GROUP)
    opened = nav.open_picker(camera, POWER_ROW)
    assert opened.choices == 6, opened.choices
    nav.move_choice(camera, POWER_OFF_CHOICE)
    assert nav.choice_label(camera) == POWER_OFF_UNIT, nav.choice_label(camera)
    with guide.step(f'Choose {POWER_ROW} > {POWER_OFF_SECONDS} {POWER_OFF_UNIT}, so the camera switches itself off'):
        nav.apply_choice(camera, POWER_OFF_CHOICE)
    nav.leave_group(camera)
    nav.close_page(camera)
    assert camera.read(bank(camera)[0] + POWER_OFF_OFFSET, 1)[0] == POWER_OFF_CHOICE


def shorten_the_cleaning_wait(camera):
    """Stock's switch-off waits for the sensor cleaning, 20 s at most. The emulator never answers, so the whole limit
    runs out (stock's code expects an answer; how long a camera takes was not measured). Stock's timer posts a redraw
    every 125 ms meanwhile, one draw takes about 0.3 s here, and uilib's mailbox (48 messages) is full at the end: at
    some moments the UI's next message is lost, and the switch-off stands still before it saves. The limit is
    CLEANING_LIMIT_MS here: long enough for stock's own steps, too short to fill the mailbox."""
    from fujimod.emulator import registers

    def timer(cpu, core, pc):
        if cpu.reg_read(registers.R2) & ~1 == CLEANING_LIMIT_OVER:
            cpu.reg_write(registers.R0, CLEANING_LIMIT_MS)
    usb.Points(camera).add({TIMER_START: timer})


def wait_for_save(camera, before):
    """Nobody touches the camera: run until it has written its serial flash and the flash then holds for five
    camera seconds. Returns the flash, or None when nothing was written in three times the power-off time."""
    flash, quiet = before, 0
    for _ in range(3 * POWER_OFF_SECONDS):
        usb.run_for(camera, SECOND)
        now = serial_flash(camera)
        if now is None:
            quiet = 0
            continue
        quiet = quiet + 1 if now != before and now == flash else 0
        flash = now
        if quiet >= 5:
            return flash
    return None


@walkthrough('The camera saves its settings with USB WEBCAM on: what it saved is CONNECTION MODE USB CARD READER',
             role='test')
def settings_save(camera, guide):
    report = usb.Evidence(camera)
    start = serial_flash(camera)
    assert stored(camera) == STORED_CARD_READER and usb.mod_state(camera)['row'] == 0

    # Row ON and one video connection: the state the camera is in when it saves.
    choose_row(camera, guide, 'ON')
    with guide.step(f'{ROW} on, plug the USB cable in: the camera is a USB video device'):
        host = usb.plug(camera)
        video = usb.identity(camera, host)
    webcam(camera, video)
    usb.unplug(camera)
    choose_auto_power_off(camera, guide)
    before = serial_flash(camera)
    assert before == start, 'the serial flash changed before the camera saved'
    assert stored(camera) == STORED_CARD_READER and wanted(camera) == 1 and usb.mod_state(camera)['row'] == 1
    address, size = bank(camera)
    running = camera.read(address, size)
    report['before_power_off'] = dict(stored=stored(camera), row=1, wanted=1, identity=video,
                                      flash=dict(bytes=len(before), sha256=hashlib.sha256(before).hexdigest()))

    # Stock switches the camera off and saves its settings, with the row ON all the while.
    shorten_the_cleaning_wait(camera)
    saved = wait_for_save(camera, before)
    assert saved is not None, f'no settings save was seen in the serial flash; the camera is at {camera.state()}'
    with guide.step(f'The camera switched itself off with {ROW} on, and saved its settings'):
        pass
    offsets = changed(before, saved)
    # Where the flash holds the bank's bytes around the two settings as the camera ran with them (the chosen
    # AUTO POWER OFF and the connection mode): recorded as found. The restart below is the check.
    piece = running[POWER_OFF_OFFSET - 0x28:STORED_OFFSET + 0x3b]
    copies = []
    at = saved.find(piece)
    while at >= 0 and len(copies) < 8:
        copies.append(at)
        at = saved.find(piece, at + 1)
    report['power_off'] = dict(
        bytes_changed=len(offsets), sectors=sorted({hex(offset & ~0xffff) for offset in offsets}),
        flash=dict(bytes=len(saved), sha256=hashlib.sha256(saved).hexdigest()),
        bank_piece_in_flash=[dict(offset=hex(at), written_now=before.ljust(len(saved), b'\xff')[at:at + len(piece)] != piece,
                                  connection_mode=saved[at + STORED_OFFSET - POWER_OFF_OFFSET + 0x28])
                             for at in copies])
    assert offsets and min(offsets) >= SETTINGS_STORE_START, report['power_off']

    # The camera switched on again, from the flash that power-off left: the same image and card, a new start.
    class Restarted(type(camera)):
        def rom_start(self, catalog, card_files):
            options, limits = super().rom_start(catalog, card_files)
            options['storage_image'] = saved
            return options, limits

    with guide.fixture('The camera switched on again: a new start of the same card image on the serial flash the '
                       'power-off left'):
        again = Restarted(camera.inventory, camera.output / 'restarted', catalog=camera.catalog)
        from fujimod import perf
        perf.attach_board(again.board)
    # It runs with the saved settings (the guide's AUTO POWER OFF choice is there), the row is OFF as after
    # every start, and the connection mode is the user's: stored, on the cable and shown.
    state = usb.mod_state(again)
    assert again.read(bank(again)[0] + POWER_OFF_OFFSET, 1)[0] == POWER_OFF_CHOICE, 'the saved settings were not loaded'
    assert stored(again) == STORED_CARD_READER and state['row'] == 0 and wanted(again) == 0, (stored(again), state)
    host = usb.plug(again)
    reader = usb.identity(again, host)
    card_reader(again, reader)
    usb.unplug(again)
    after = shown(again, guide, None, CARD_READER)
    assert stored(again) == STORED_CARD_READER
    report['after_restart'] = dict(stored=stored(again), auto_power_off=POWER_OFF_CHOICE, row=state['row'],
                                   identity=reader, connection_mode=after)
