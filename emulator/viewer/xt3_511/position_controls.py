"""Catalog positions of the X-T3's positional controls, read from stock's key bitmap.

Shared by the emulated camera and the physical camera over USB: both hold `catalog`, `_observation`, `BODY`
and a `read(address, size)` of guest memory.
"""


class PositionControls:
    def _catalog_selection(self):
        from tools.bringup.reference_inputs import _catalog_controls
        selected = _catalog_controls(self.catalog.entry, root=self.catalog.root)
        if selected is None:
            raise NotImplementedError(f'The {self.BODY} has no catalog control documents')
        return selected

    def _position_keys(self, selected, control):
        """{position id: debug key name, or None for an unbound position} of a positional control or a switch."""
        declared = selected['physical_controls']['controls'].get(control) or {}
        behavior = declared.get('behavior') or {}
        if behavior.get('kind') == 'switch':
            rows = behavior['positions']
        else:
            motion = behavior.get('motion') or {}
            if motion.get('kind') != 'positions':
                raise ValueError(f'{control} is not a positional {self.BODY} control')
            rows = motion['positions']
        return {row['id']: (row.get('key') or {}).get('name') for row in rows}

    def key_set(self, key):
        """Whether stock's key bitmap shows key number `key` (walkthrough.json observation.key_bitmap)."""
        located = self._observation.get('key_bitmap')
        if located is None:
            raise NotImplementedError(f'No {self.BODY} key bitmap declaration')
        bit = 1
        for low, high in located['ranges']:
            if low <= key < high:
                bit += key - low
                return bool(self.read(located['address'] + (bit >> 3), 1)[0] >> (bit & 7) & 1)
            bit += high - low
        raise ValueError(f'Key {key:#x} is outside the {self.BODY} key bitmap ranges')

    def control_positions(self, control):
        """The body catalog's positions of a positional control, in order, each with its debug key name (None for a
        position the catalog leaves without one, which set_position refuses)."""
        selected = self._catalog_selection()
        declared = selected['physical_controls']['controls'][control]
        keys = self._position_keys(selected, control)
        return [dict(id=item['id'], label=item.get('label') or item['id'], key=keys.get(item['id']))
                for item in declared['positions']]

    def _held_position(self, control):
        """The position whose catalog key stock's key bitmap shows set now; None when no keyed position is."""
        selected = self._catalog_selection()
        events = {row['name']: row['event'] for row in selected['control_ids']['debug_keys']}
        held = [position for position, key in self._position_keys(selected, control).items()
                if key is not None and self.key_set(events[key])]
        if len(held) > 1:
            raise AssertionError(f'{control} shows several positions in stock key bitmap: {held}')
        return held[0] if held else None
