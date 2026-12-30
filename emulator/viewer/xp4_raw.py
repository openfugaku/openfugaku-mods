"""RAW capture and RAW CONVERSION on X-Processor 4 bodies, through native inputs.

A body's adapter selects RAW in its own stock menu (`prepare_raw_capture`); the exposure and the conversion are the same
keys on each. PLAY goes through `Playback.press_play`, which presses again when stock drops the key.
"""
from tools.emulator.prepare.card import CardBusy, CardUnavailable, InvalidFile


class RawDevelopment:
    """Mixin of an X-Processor 4 camera that has the `Playback` mixin of `emulator.viewer.xt4_212`."""

    def take_raw_photo(self):
        """Save exactly one RAW file through the shutter."""
        photo = self.take_photo()
        if not photo['path'].upper().endswith('.RAF'):
            raise RuntimeError(f'The {self.BODY} saved {photo["path"]}, not a RAW-only exposure')
        return photo

    def develop_raw_photo(self, raw):
        """RAW CONVERSION of the newest exposure from PLAY (Q opens it, Q again creates the JPEG); returns the new JPEG
        from the SD card and ends on REC."""
        inventory = self._photo_inventory()
        before = inventory.poll(strict=True)
        if not before or max(before) != raw['path']:
            raise ValueError(f'The {self.BODY} RAW CONVERSION requires the most recent exposure')
        self.press_play()
        self._run_for(200_000_000)
        self.press('quick', until=False)
        self.wait_until(self.menu_open, 'the RAW CONVERSION menu', seconds=5)
        self._run_for(300_000_000)
        self.press('quick', until=False)
        self.wait_until(lambda: not self.menu_open(), 'the RAW CONVERSION preview', seconds=5)
        self._run_for(500_000_000)
        self.press('menu_ok', until=False)
        next_poll = self.board.instructions + 300_000_000

        def saved():
            nonlocal next_poll
            if self.board.instructions < next_poll:
                return None
            next_poll = self.board.instructions + 100_000_000
            try:
                current = inventory.poll(strict=True)
            except (CardBusy, CardUnavailable, InvalidFile):
                return None
            added = current.keys() - before.keys()
            if not added:
                return None
            if len(added) != 1 or not (path := next(iter(added))).upper().endswith('.JPG'):
                raise RuntimeError(f'RAW CONVERSION saved unexpected files: {sorted(added)}')
            return current[path]

        photo = self.wait_until(saved, 'the converted JPEG on the SD card', instruction_limit=8_000_000_000)
        self.return_to_shooting()
        return photo
