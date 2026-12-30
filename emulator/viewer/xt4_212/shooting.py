"""Still shooting for the X-T4 2.12 stock walkthroughs: the physical shutter, the focus selector and the card's photos.

Everything here drives GPIO contacts the catalog's control IDs name and reads the card and RAM. The shutter timing
follows the board-level capture of `tools/emulator/snapshot_tests/xt4_film.py` (manual focus, S1 held, S2 held, both
released, then the JPEG appears on the card); nothing writes guest memory.
"""
import os

from tools.emulator.prepare.card import CardBusy, CardFiles, CardUnavailable, InvalidFile

STILL_CAPTURE = {'inputs': 'still-capture'}
MILLION = 1_000_000
# Held instructions: S1 after the focus selector settles, S2 after S1 (xt4_film.capture's 50M and 50M).
FOCUS_SETTLE = 40 * MILLION
HALF_HOLD = 50 * MILLION
FULL_HOLD = 50 * MILLION
# The card is read at this spacing while a capture saves (a read copies the medium).
POLL_SPACING = 100 * MILLION
# A full press saves its JPEG within this many instructions of release.
SAVE_LIMIT = 8_000 * MILLION
# Debug key of each focus selector position (control IDs MF_AF_A, MF_AF_C, MF_AF_M).
FOCUS_KEYS = {'afs': 'MF_AF_A', 'afc': 'MF_AF_C', 'mf': 'MF_AF_M'}


def focus_contacts(firmware_id):
    """{debug key: [(port, pin, level), ...]} of the focus selector, from the catalog control IDs and connection."""
    import json
    from tools import catalog_records
    directory, firmware = catalog_records.firmware_records()[firmware_id]
    rows = json.loads((directory / 'control-ids.generated.json').read_text())['inputs']
    connections = {c['id']: c for c in catalog_records.body(firmware['body_id']).get('connections', [])}
    found = {}
    for row in rows:
        electrical = row.get('electrical') or {}
        if electrical.get('kind') != 'gpio_contacts' or row.get('debug_key') not in FOCUS_KEYS.values():
            continue
        signals = connections[electrical['connection_id']]['signals']
        levels = electrical['expected_levels']
        if len(signals) != len(levels) or any(signal['kind'] != 'gpio' for signal in signals):
            raise ValueError(f"{row['debug_key']} contacts do not match their connection")
        found[row['debug_key']] = [(signal['port'], signal['pin'], bool(level))
                                   for signal, level in zip(signals, levels)]
    if set(found) != set(FOCUS_KEYS.values()):
        raise ValueError('The catalog declares no contacts for the manual focus position')
    return found


def request_still_path(board_profile):
    """Select the modelled still path for a still-capture run, before the first board of the process."""
    if not isinstance(board_profile, dict) or board_profile.get('inputs') != STILL_CAPTURE['inputs']:
        return False
    os.environ['XT5_STILL_PATH'] = 'real'
    return True


class Shooting:
    """Mixin of `XT4Camera`: the still-capture guide contract on the strict XP4 board."""

    def _photo_inventory(self):
        from tools.walkthroughs.photo_evidence import PhotoStore
        from tools.walkthroughs.photos import PhotoInventory
        if getattr(self, '_photo_inventory_value', None) is None:
            self._photo_inventory_value = PhotoInventory(self.board, PhotoStore())
        return self._photo_inventory_value

    def prepare_still_capture(self):
        """Confirm the run selected the still-capture board profile (the modelled still path)."""
        if not self._still_capture or os.environ.get('XT5_STILL_PATH') != 'real':
            raise ValueError('Still capture requires the still-capture board profile')

    def start_scene(self):
        """Name the scene the sensor read-out develops: the host's picture, or the native colour bars."""
        scene = os.environ.get('XT5_SCENE')
        fixtures = self.fixtures if self.guide is None else self.guide.report['fixtures']
        fixtures.append(dict(
            description='Declared still-capture sensor scene', scene=scene or 'colour bars',
            limits='The still read-out writes this picture as the sensor frame and the camera\'s own colour pages '
                   'develop it (the declared xp4_still_develop path); it is not a photograph of a subject.'))

    def set_focus_mode(self, mode):
        """Move the focus selector to a position by driving the two contacts its control ID names."""
        if mode not in FOCUS_KEYS:
            raise ValueError('Unknown or unsupported focus mode: ' + str(mode))
        for port, pin, level in focus_contacts(self.catalog.firmware_id)[FOCUS_KEYS[mode]]:
            self.board.set_gpio_input(port, pin, level)
        self._run_for(FOCUS_SETTLE)

    def _run_for(self, instructions):
        end = self.board.instructions + instructions
        while self.board.instructions < end:
            self._run(min(self._execution['step_instructions'], end - self.board.instructions))

    def _hold(self, control, instructions):
        pad = self.gpio.press(self.catalog.data['inputs']['bindings'][control])
        index = None
        if self.guide is not None and not self._closed:
            index = self.guide.input(self.catalog.data['inputs']['bindings'][control], True, self._seconds())
        self.board.set_gpio_input(pad['port'], pad['pin'], pad['active'])
        self._run_for(instructions)
        return pad, index

    def _release(self, control, pad):
        self.board.set_gpio_input(pad['port'], pad['pin'], pad['idle'])
        if self.guide is not None and not self._closed:
            self.guide.input(self.catalog.data['inputs']['bindings'][control], False, self._seconds())

    def half_press_shutter(self, *, instructions=HALF_HOLD):
        """Hold S1 (the shutter's half press) until the stock AF posts a result (when observation.focus_result is
        declared), or for `instructions`, then release it."""
        located = self.catalog.data.get('observation', {}).get('focus_result')
        half, index = self._hold('shutter_half', instructions)
        try:
            if located is not None:
                addr, width = located['address'], located['width']
                def settled():
                    val = int.from_bytes(self.board.read_memory(addr, width, 0), 'little')
                    return val != 0
                try:
                    self.wait_until(settled, 'the stock AF result', seconds=5)
                except TimeoutError:
                    pass
        finally:
            self._release('shutter_half', half)
        return index

    def take_photo(self, *, expected_count=1, hold_seconds=None, hold_frames=None):
        """A full press (S1, then S2) to `expected_count` new JPEGs on the card, then REC again. More than one is a
        single release the firmware develops several times (FILM SIMULATION BKT saves three); they come in file-name
        order."""
        if (type(expected_count) is not int or expected_count < 1 or hold_seconds is not None
                or hold_frames is not None):
            raise ValueError('X-T4 walkthroughs take one full press without a hold')
        inventory = self._photo_inventory()
        before = {}

        def baseline():
            nonlocal before
            try:
                before = dict(inventory.poll(strict=True))
            except (CardBusy, CardUnavailable, InvalidFile):
                return False
            return self.mode() == self.catalog.modes['record'] and self._drawn()
        self.wait_until(baseline, 'REC with a complete card inventory', seconds=10)
        half, half_index = self._hold('shutter_half', HALF_HOLD)
        full = None
        try:
            full, full_index = self._hold('shutter_full', FULL_HOLD)
        finally:
            if full is not None:
                self._release('shutter_full', full)
            self._release('shutter_half', half)
        found = {}
        polled = [self.board.instructions]

        def saved():
            nonlocal found
            if self.board.instructions - polled[0] < POLL_SPACING:
                return False
            polled[0] = self.board.instructions
            try:
                now = inventory.poll(strict=True)
            except (CardBusy, CardUnavailable, InvalidFile):
                return False
            found = {path: value for path, value in now.items() if path not in before}
            if len(found) > expected_count:
                raise RuntimeError(f'One full press saved more than {expected_count} photos: {sorted(found)}')
            return len(found) == expected_count and self.mode() == self.catalog.modes['record']
        what = 'a new JPEG' if expected_count == 1 else f'{expected_count} new JPEGs'
        self.wait_until(saved, what + ' on the card', instruction_limit=SAVE_LIMIT * expected_count)
        self._settle(self._execution['quiet_instructions'])
        photos = [found[path] for path in sorted(found)]
        self._last_photo = photos[-1]
        if self.guide is not None:
            self.guide.report.setdefault('photos', []).append(dict(
                input_index=full_index, instructions=self.board.instructions, files=photos))
        return dict(photos[0], photos=photos)
