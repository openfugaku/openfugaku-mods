"""Both SD card slots of the X-T4 2.12 for the stock walkthroughs.

SELECT SLOT is set through the stock menu (SET UP > SAVE DATA SET-UP), read back from the settings block, and each
SD card is read through its own SD host. The declaration (`card_slots.json`) is added to the catalog instance, as the
movie declaration is: walkthrough.json is an input hash of the stock records already recorded. Nothing here writes
guest memory.
"""
import json
from hashlib import sha256
from pathlib import Path

from .stock_menu import StockMenu

CARD_SLOTS = Path(__file__).with_name('card_slots.json')


class SlotBoard:
    """The board as one SD slot's reader. `CardFiles` reads an XP4 board's SD card through `card_medium(0)`, the first
    SD host; this answers with the slot's own host instead."""

    def __init__(self, board, host):
        self._board, self._host = board, host

    def card_medium(self, _host):
        return self._board.card_medium(self._host)

    def __getattr__(self, name):
        return getattr(self._board, name)


def install_card_slots(catalog):
    """Add the located SD slots and their stock settings to this catalog instance (`card_slots.json`)."""
    from emulator.boards.profile import freeze, thaw
    data = thaw(catalog.data)
    data['observation']['card_slots'] = json.loads(CARD_SLOTS.read_text())
    catalog.__dict__['data'] = freeze(data)


class CardSlots:
    """Mixin of `XT4Camera`, ahead of `Shooting` and `Playback`: the card-slots guide contract."""

    def _declared_slots(self):
        return self.catalog.data['observation'].get('card_slots')

    def _slots(self):
        located = self._declared_slots()
        if located is None:
            raise ValueError(f'{self.catalog.data["body_id"]} declares no SD slots')
        return located

    def _setting(self, field):
        return int.from_bytes(self.read(field['address'], field['width']), 'little')

    def _slot(self):
        """The slot stills record to: SELECT SLOT in the stock settings block (one slot: slot 1)."""
        located = self._declared_slots()
        if located is None:
            return 0
        select = located['selection']['select']
        value = self._setting(select)
        if value not in select['values']:
            raise RuntimeError(f'The stock SELECT SLOT setting holds {value}, not a slot')
        return select['values'].index(value)

    def _slot_index(self, index):
        """The declared slots, once `index` is checked to name one of them."""
        located = self._slots()
        if type(index) is not int or not 0 <= index < len(located['hosts']):
            raise ValueError(f'The X-T4 has SD slots 0 and 1, not {index!r}')
        return located

    def _card_reader_key(self):
        located = self._declared_slots()
        return super()._card_reader_key() if located is None else self._slot()

    def _card_reader(self):
        """The board as the reader of the SD card in the slot stills record to."""
        located = self._declared_slots()
        if located is None:
            return super()._card_reader()
        return SlotBoard(self.board, located['hosts'][self._slot()])

    def _photo_inventory(self):
        if self._declared_slots() is None:
            return super()._photo_inventory()
        from tools.walkthroughs.photo_evidence import PhotoStore
        from tools.walkthroughs.photos import PhotoInventory
        inventories = self.__dict__.setdefault('_slot_inventories', {})
        slot = self._slot()
        if slot not in inventories:
            inventories[slot] = PhotoInventory(self._card_reader(), PhotoStore())
        return inventories[slot]

    def select_card_slot(self, index):
        """Record stills to SD slot `index` (0 or 1): CARD SLOT SETTING stays SEQUENTIAL and SELECT SLOT is set through
        the stock menu (tab rail > SET UP > SAVE DATA SET-UP > SELECT SLOT, then its popup); a slot already selected
        needs no key. Ends on REC."""
        self._slot_photo_baseline = None
        located = self._slot_index(index)
        selection = located['selection']
        setting = self._setting(selection['setting'])
        if setting != selection['setting']['sequential']:
            raise RuntimeError(f'CARD SLOT SETTING is not SEQUENTIAL (store {setting})')
        target = selection['select']['values'][index]
        changed = self._setting(selection['select']) != target
        self.return_to_shooting()
        if changed:
            self._set_select_slot(selection['route'], target)
        select = self._setting(selection['select'])
        if select != target:
            raise RuntimeError(f'The stock store holds SELECT SLOT {select}, not {target}')
        self._slot_photo_baseline = index, self._slot_photo_inventory(located)
        result = dict(slot=index, host=located['hosts'][index], select=select, card_slot_setting=setting,
                      changed=changed)
        if self.guide is not None:
            self.guide.report.setdefault('stock_settings', []).append(dict(result, name=f'SELECT SLOT {index + 1}'))
        return result

    def _set_select_slot(self, route, target):
        """From REC: the tab rail, SET UP, SAVE DATA SET-UP, the SELECT SLOT popup and its `target` choice, then the
        menu is closed (also when a step fails) and REC holds again."""
        menu = StockMenu(self)
        menu.open()
        try:
            menu.reach_path((route['tab'], route['section'], route['item']), 'SELECT SLOT')
            page = menu.node()
            menu.open_highlighted()
            menu.highlight_choice(target)
            menu.choose(page)
        finally:
            if self.menu_open():
                menu.close()
        # The menu flag clears before the mode word returns to REC: a BACK pressed meanwhile would reach REC.
        self.wait_until(lambda: self.mode() == self.catalog.modes['record'], 'REC after the menu', seconds=3)
        self.return_to_shooting()

    def _slot_photo_inventory(self, located):
        """Read the contents of photographs on each SD card with no cache across snapshots."""
        from tools.walkthroughs.photos import PhotoInventory

        snapshots = []
        for host in located['hosts']:
            inventory = PhotoInventory(SlotBoard(self.board, host), include_paired_raw=True)
            photos = inventory.poll(strict=True)
            snapshots.append({path.upper(): (path, data['bytes'], sha256(inventory.store.get(path).payload).hexdigest())
                              for path, data in photos.items()})
        return snapshots

    def observe_card_slot_photo(self, index, photo):
        """Attribute the completed capture to the selected SD card using both pre-capture snapshots."""
        located = self._slot_index(index)
        baseline = getattr(self, '_slot_photo_baseline', None)
        if baseline is None or baseline[0] != index:
            raise RuntimeError('Select the SD slot before capturing a photo')
        before = baseline[1]
        after = self._slot_photo_inventory(located)
        key = photo['path'].upper()
        selected = after[index].get(key)
        if selected is None or selected == before[index].get(key):
            raise RuntimeError(f'{photo["path"]} was not written to the SD card in slot {index + 1}')
        for other, photos in enumerate(after):
            if other != index and photos != before[other]:
                raise RuntimeError(f'The photo inventory changed on the SD card in slot {other + 1}; '
                                   'SEQUENTIAL records to one SD card')
        self._slot_photo_baseline = None
        path, size, digest = selected
        saved = dict(kind=located['kinds'][index], slot=index, host=located['hosts'][index], path=path,
                     bytes=size, sha256=digest,
                     select=self._setting(located['selection']['select']),
                     card_slot_setting=self._setting(located['selection']['setting']),
                     other_cards=[sorted(record[0] for record in photos.values())
                                  for other, photos in enumerate(after) if other != index])
        if self.guide is not None:
            self.guide.report.setdefault('card_slots', []).append(dict(
                saved, instructions=self.board.instructions, virtual_ticks=self.board.virtual_ticks))
        return saved
