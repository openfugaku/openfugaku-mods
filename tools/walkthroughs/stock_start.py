"""What a mod leaves in the camera's own settings for a start without FujiMod.

Stock saves its settings bank to flash at POWER off and copies it back at the
next start without checking any value, so a value only a mod knows stays there.
A guide keeps the bank from before the feature is used as its control. The
control is taken with the mods running, so a setting changed at their start or by
the guide before the control does not show:

    control = settings_bank(camera)
    ...  # choose the mod's option by native input
    assert left_for_stock(camera, guide, control) == {'UI_SETP_...': Left(...)}

Only the settings bank is compared: not the settings the power chip keeps, the
names of C1-C7, other flash areas or files on the SD card. Text in the bank, such
as the file name prefix, has no number to report; a change fails.

Stock's own code reads the settings, so the check works on every body with a
checked settings bank (`framing.review_state.contract`) and a row below.
"""
from functools import cache
from typing import NamedTuple

from tools.walkthroughs.framing.review_state import StockInputs, contract

# Where C1's settings start in the bank, and the bytes each of C1-C7 takes.
CUSTOM_SETTINGS = {'x70-110': (0xf04, 0x100), 'xe2-411': (0x210, 0x40), 'xe2s-111': (0xf04, 0x100)}
BASIC = 7  # the index stock's reader takes for the settings outside C1-C7
ROW, STORED, LIVE = 0, 1, 3  # ui_setting_lookup_code columns


class Left(NamedTuple):
    control: int  # stored when the feature was not used
    stored: int   # stored after it was
    stock: int | None    # what stock makes of `stored`; None: its list has no value to shoot with
    listed: bool | None  # whether stock's list has `stored`; None: no list, stock uses the value as it is


class StockSettings:
    """Stock's settings reader and value lookup, run on a copy of a settings bank."""

    def __init__(self, firmware):
        from emulator.boards.boot_profile import resolve_boot
        from tools.bringup.emulator_target import RECIPES
        from tools.emulator.prepare.harness import FirmwareHarness
        from tools.emulator.prepare.routine_profile import prepare
        from tools.walkthroughs.target import stock_setting_ids
        place, stock, recipe = contract(firmware), StockInputs(firmware), RECIPES[firmware]
        self.reader, self.bank, self.size = place['profile_reader'], place['profile_bank'], place['profile_stride']
        self.lookup = stock.symbol('ui_setting_lookup_code')
        self.status = stock.symbol('ui_setting_get_code_lookup_status')
        self.custom, self.custom_bytes = CUSTOM_SETTINGS[firmware]
        self.ids = stock_setting_ids(firmware)
        profile = resolve_boot(firmware, configuration_id=recipe.configuration_id, overlays=recipe.overlays)
        section, = (row['name'] for row in prepare(profile).sections
                    if row['address'] <= self.reader < row['address'] + row['size'])
        self.harness = FirmwareHarness(profile=profile, sections=(section,),
                                       ram_fixture=[(self.bank, bytes(self.size))])

    def _call(self, function, *arguments):
        return self.harness.call(function, arguments)['return_value']

    def values(self, bank, index=BASIC):
        self.harness.write(self.bank, bank)
        return {name: self._read(name, index) for name in self.ids}

    def _read(self, name, index):
        return self._call(self.reader, self.ids[name], 0, 0, index)

    def only_custom(self, bank, index):
        """The bank with nothing but C(index + 1), so other settings read 0."""
        first = self.custom + index * self.custom_bytes
        return bytes(first) + bank[first:first + self.custom_bytes] + bytes(self.size - first - self.custom_bytes)

    def used(self, setting, stored):
        if not self._call(self.status, setting, 0, ROW, ROW):
            return stored, None
        listed = bool(self._call(self.status, setting, stored, STORED, ROW))
        # A value stock does not list becomes 0, but only where the list has live values at all.
        key, column = (stored, STORED) if listed else (0, ROW)
        if not self._call(self.status, setting, key, column, LIVE):
            return None, listed
        return self._call(self.lookup, setting, stored, STORED, LIVE), listed

    def unread(self, control, stored, changed):
        """Bank bytes with a changed bit that no changed setting reads; `changed` is {index: names}."""
        self.harness.write(self.bank, control)
        before = {index: {name: self._read(name, index) for name in names} for index, names in changed.items()}
        found = []
        for at in changed_bytes(control, stored):
            index = (at - self.custom) // self.custom_bytes
            index = index if index in range(BASIC) else BASIC
            for bit in (1 << n for n in range(8) if (control[at] ^ stored[at]) >> n & 1):
                self.harness.write(self.bank + at, bytes([control[at] ^ bit]))
                if all(self._read(name, index) == value for name, value in before.get(index, {}).items()):
                    found.append(at)
                    break
            self.harness.write(self.bank + at, control[at:at + 1])
        return found

    def differences(self, control, stored):
        """{setting: Left} for every setting that differs; those in C1-C7 as 'C1 UI_SETP_...'.

        A changed bit that none of them reads is an error, so no change goes unreported."""
        found, changed = {}, {}
        for index in (BASIC, *range(BASIC)):
            banks, prefix = (control, stored), ''
            if index != BASIC:
                banks, prefix = [self.only_custom(bank, index) for bank in banks], f'C{index + 1} '
            if banks[0] == banks[1]:
                continue
            before, after = (self.values(bank, index) for bank in banks)
            changed[index] = [name for name in self.ids if before[name] != after[name]]
            found.update({prefix + name: Left(before[name], after[name], *self.used(self.ids[name], after[name]))
                          for name in changed[index]})
        if unread := self.unread(control, stored, changed):
            raise ValueError(f'No numeric setting reads the changed bank bytes {[hex(at) for at in unread]}; '
                             f'the other changes are {found}')
        return found


stock_settings = cache(StockSettings)


def changed_bytes(control, stored):
    return [at for at, pair in enumerate(zip(control, stored)) if pair[0] != pair[1]]


def settings_bank(camera):
    """The settings bank, which stock saves at POWER off."""
    return _bank(camera.board, camera.catalog.firmware_id)


def _bank(board, firmware):
    place = contract(firmware)
    return bytes(board.read_memory(place['profile_bank'], place['profile_stride'], 0))


def start_stock(camera):
    """Start stock firmware on a copy of the camera's flash and return its settings bank in REC."""
    from emulator.viewer.camera_builder import open_camera
    firmware = camera.catalog.firmware_id
    board = open_camera(firmware, 'stock', {}, {}, nand=camera.board.nand.medium().to_bytes(), boot_cache=False)
    try:
        boot = board.boot_to_rec()  # the builder already ran it there; this only reads the result
        if boot['status'] != 'rec':
            raise RuntimeError(f'Stock firmware did not reach REC with this flash: {boot}')
        return _bank(board, firmware)
    finally:
        board.close()


def left_for_stock(camera, guide, control):
    """Turn POWER off, then start stock firmware on that flash: {setting: Left} against `control`.

    The camera has also started with its mods again when this returns."""
    with guide.fixture('Turn POWER off and on; start the same flash without FujiMod too'):
        camera.power_cycle()
        stored = start_stock(camera)
    left = stock_settings(camera.catalog.firmware_id).differences(control, stored)
    guide.report.setdefault('left_for_stock', []).append(dict(
        settings={name: row._asdict() for name, row in left.items()},
        bank_bytes=changed_bytes(control, stored)))
    return left
