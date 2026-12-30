"""GFX100S 2.13 strict XP4 emulator board runner, passive state observer, and catalog controls.

Boots the bundled `gfx100s-213-cpu-entry` catalog configuration directly through
`resolve_boot('gfx100s-213')` with no Python board overlay. Every physical input
(buttons, focus stick, shutter stages, and Slot 1 SD card detect) comes from the
resolved catalog control IDs (`control-ids.generated.json` joined with
`control-links.json`), `body.json` connections, `controls.json`, and the live
configuration calibration block (`generated_facts.cfgdata_location`).
"""
from __future__ import annotations

from typing import Any

from emulator.boards.boot_profile import resolve_boot
from emulator.viewer.xt4_212.controls import ControlIds
from tools.emulator.prepare.armv7a import RustApplicationBoard

FIRMWARE_ID = 'gfx100s-213'

# Located GFX100S 2.13 RAM addresses (firmware/gfx100s/2.13/facts.json & corpus).
GFX100S_ADDRESSES = {
    'ui_mode': 0x01CBFC98,        # 30145688, byte: 3=REC, 4=PLAY, 5=SETUP_REC, 6=SETUP_PLAY
    'system_mode': 0x01CC647C,    # u32: 1=REC (profile boot), 3=REC (after first-start setup)
    'menu_node': 0x01B07E7C,      # 28343932, u32: current menu table pointer
    'menu_cursor': 0x01B07E84,    # 28343940, u32: highlighted row index
    'menu_active': 0x01B08A24,    # 28346916, u32: 1 while menu is open
    'bis_state': 0x02D6A898,      # u16: 6 when stabilizer idle in REC
    'warn_bis_flag': 0x01CC280C,  # u8: non-zero on stabilizer error
    'warn_code': 0x01CBFCA3,      # u8: non-zero when camera warning banner active
    'warn_mask': 0x01CBFCA8,      # u32: bit 28 set on stabilizer warning banner
}

# Verified menu table pointers in GFX100S 2.13 (stream-00260274).
MENU_NODES = {
    'iq': 0x0153BA48,
    'af_mf': 0x01537B58,
    'shooting': 0x015537B8,
    'flash': 0x015373B0,
    'tab_rail': 0x01555040,
    'setup': 0x017DFC64,
    'button_dial': 0x017DCDCC,
    'shoot_without_lens': 0x01585DB0,
    'q_menu': 0x017DB4C4,
    'drive': 0x01500AB0,
}


class Gfx100sControlIds(ControlIds):
    """Catalog control IDs for GFX100S 2.13 (generated rows joined with `control-links.json`)."""

    def __init__(self, firmware_id: str = FIRMWARE_ID):
        from fujimod.emulator.catalog import resolve_firmware
        selection = resolve_firmware(firmware_id)
        self.selection = selection
        self.document = selection['control_ids']
        self.connections = {c['id']: c for c in selection['body'].get('connections', [])}
        self.physical_controls = selection['physical_controls']['controls']
        self.analog_rest = selection['physical_controls']['analog_levels'] - 1
        self.cfgdata_location = selection['firmware']['generated_facts']['cfgdata_location']
        reader = self.document['input_readers']['scanner']
        scanner = self.document['scanner']
        self.base, self.stride = scanner['base'], scanner['stride']
        self.stable_offset = reader['stable_offset']
        self.pressed, self.released = reader['pressed_value'], reader['released_value']
        self.rows = self.document['inputs']

    def adc_channel(self, connection_id: str) -> int:
        signals = self.connections[connection_id]['signals']
        if len(signals) != 1 or signals[0]['kind'] != 'adc':
            raise ValueError(f'Connection {connection_id} does not resolve to one ADC channel')
        return int(signals[0]['channel'])

    def gpio_contact(self, connection_id: str, expected_level: bool) -> tuple[int, int, bool]:
        signals = self.connections[connection_id]['signals']
        if len(signals) != 1 or signals[0]['kind'] != 'gpio':
            raise ValueError(f'Connection {connection_id} does not resolve to one GPIO contact')
        return int(signals[0]['port']), int(signals[0]['pin']), bool(expected_level)


def open_gfx100s_board(*, card_files=None) -> RustApplicationBoard:
    """Construct a strict GFX100S 2.13 RustApplicationBoard directly from the catalog."""
    return RustApplicationBoard(firmware_profile=resolve_boot(FIRMWARE_ID), card_files=card_files)


def _read_int(board: RustApplicationBoard, address: int, size: int) -> int:
    return int.from_bytes(board.read_memory(address, size), 'little')


def observe_state(board: RustApplicationBoard, ids: Gfx100sControlIds | None = None) -> dict[str, Any]:
    """Passively sample GFX100S 2.13 UI, stabilizer, warning, shutter, card-detect, and scanout state."""
    a = GFX100S_ADDRESSES
    control_ids = ids or Gfx100sControlIds(FIRMWARE_ID)
    frames = board.scanout_frames()
    frame_info = None
    if frames:
        st = frames[0].get('state', {})
        frame_info = {
            'output': frames[0].get('output'),
            'active': bool(st.get('active')),
            'width': st.get('width'),
            'height': st.get('height'),
            'layers': st.get('layers'),
            'sequence': st.get('sequence'),
        }
    return {
        'instructions': board.instructions,
        'virtual_ticks': board.virtual_ticks,
        'ui_mode': _read_int(board, a['ui_mode'], 1),
        'system_mode': _read_int(board, a['system_mode'], 4),
        'menu_active': _read_int(board, a['menu_active'], 4),
        'menu_node': _read_int(board, a['menu_node'], 4),
        'menu_cursor': _read_int(board, a['menu_cursor'], 4),
        'bis_state': _read_int(board, a['bis_state'], 2),
        'warn_bis_flag': _read_int(board, a['warn_bis_flag'], 1),
        'warn_code': _read_int(board, a['warn_code'], 1),
        'warn_mask': _read_int(board, a['warn_mask'], 4),
        'card': _read_int(board, control_ids.stable_address(control_ids.row_by_key('CARD')), 1),
        's1': _read_int(board, control_ids.stable_address(control_ids.row_for('shutter_button', 'S1')), 1),
        's2': _read_int(board, control_ids.stable_address(control_ids.row_for('shutter_button', 'S2')), 1),
        'frame': frame_info,
        'failure': board.failure,
    }


def capture_png(board: RustApplicationBoard) -> bytes:
    """Encode the current active rear-LCD scanout frame as PNG bytes."""
    import numpy as np
    from fujimod.recording import Frame

    frames = board.scanout_frames()
    if len(frames) != 1:
        raise ValueError(f'Expected 1 rear-LCD scanout frame, got {len(frames)}')
    frame = frames[0]
    state = frame.get('state', {})
    width, height = state['width'], state['height']
    rgb = np.frombuffer(bytes(frame['rgba']), np.uint8).reshape(height, width, 4)[..., :3]
    return Frame.rgb(width, height, rgb.tobytes()).png()


class Gfx100sControls:
    """Catalog-driven physical GPIO and ADC control driver for an emulated GFX100S 2.13 board."""

    def __init__(self, board: RustApplicationBoard, ids: Gfx100sControlIds | None = None):
        self.board = board
        self.xp4 = board.native.xp4
        self.ids = ids or Gfx100sControlIds(FIRMWARE_ID)

    def _cfgdata_base(self) -> int:
        location = self.ids.cfgdata_location
        address = int(location['address'])
        if location['kind'] == 'pointer':
            return _read_int(self.board, address, 4)
        return address

    def _interval_bounds(self, interval: dict[str, Any]) -> tuple[int, int]:
        if interval['kind'] == 'configuration_u16':
            base = self._cfgdata_base()
            low = _read_int(self.board, base + int(interval['lower']), 2)
            high = _read_int(self.board, base + int(interval['upper']), 2)
        elif interval['kind'] == 'literal':
            low, high = int(interval['lower']), int(interval['upper'])
        else:
            raise ValueError(f"Unsupported ADC interval kind: {interval['kind']!r}")
        if not 0 <= low <= high <= self.ids.analog_rest:
            raise ValueError(f'Invalid ADC interval [{low}, {high}]')
        return low, high

    def _sample_for_interval(self, interval: dict[str, Any]) -> int:
        low, high = self._interval_bounds(interval)
        exclusions = interval.get('unless') or ()
        if not exclusions:
            return (low + high) // 2
        spans = [(low, high)]
        for excluded in exclusions:
            ex_lo, ex_hi = self._interval_bounds(excluded)
            next_spans: list[tuple[int, int]] = []
            for lo, hi in spans:
                if ex_hi < lo or ex_lo > hi:
                    next_spans.append((lo, hi))
                else:
                    if lo < ex_lo:
                        next_spans.append((lo, ex_lo - 1))
                    if ex_hi < hi:
                        next_spans.append((ex_hi + 1, hi))
            spans = next_spans
        if not spans:
            raise ValueError('ADC interval has no unexcluded samples')
        if any(lo <= self.ids.analog_rest <= hi for lo, hi in spans):
            return self.ids.analog_rest
        lo, hi = max(spans, key=lambda span: span[1] - span[0])
        return (lo + hi) // 2

    def _wait_scanner(self, row: dict[str, Any], expected: int, *, step: int = 4_000_000, max_steps: int = 25) -> None:
        addr = self.ids.stable_address(row)
        for _ in range(max_steps):
            self.board.run(step)
            if _read_int(self.board, addr, 1) == expected:
                return
        actual = _read_int(self.board, addr, 1)
        raise TimeoutError(
            f"Scanner row {row['id']} ({row.get('debug_key')}) at 0x{addr:08x} stayed {actual}, "
            f"expected {expected} after {step * max_steps} instructions"
        )

    def set_row(self, row: dict[str, Any], asserted: bool) -> None:
        electrical = row['electrical']
        kind = electrical['kind']
        if kind in ('gpio', 'gpio_contacts'):
            for port, pin, active_level in self.ids.contacts(row):
                self.xp4.set_gpio_input(port, pin, active_level if asserted else not active_level)
            return
        if kind == 'adc':
            channel = self.ids.adc_channel(electrical['connection_id'])
            sample = self._sample_for_interval(electrical['intervals'][0])
            self.xp4.set_adc_input(channel, sample if asserted else self.ids.analog_rest)
            return
        if kind == 'adc_conjunction':
            for term in electrical['terms']:
                if 'interval' in term:
                    channel = self.ids.adc_channel(term['connection_id'])
                    sample = self._sample_for_interval(term['interval'])
                    self.xp4.set_adc_input(channel, sample if asserted else self.ids.analog_rest)
                elif 'expected_level' in term:
                    port, pin, active_level = self.ids.gpio_contact(
                        term['connection_id'], term['expected_level']
                    )
                    self.xp4.set_gpio_input(port, pin, active_level if asserted else not active_level)
                else:
                    raise ValueError(f"Unsupported conjunction term {term!r} for row {row['id']}")
            return
        raise ValueError(f"Unsupported electrical kind {kind!r} for row {row['id']}")

    def press(
        self,
        control_id: str,
        *,
        debug_key: str | None = None,
        after: int = 120_000_000,
        step: int = 4_000_000,
    ) -> dict[str, Any]:
        """Assert a catalog control until the firmware's scanner debounces press and release."""
        row = self.ids.row_for(control_id, debug_key)
        self.set_row(row, True)
        self._wait_scanner(row, self.ids.pressed, step=step)
        self.set_row(row, False)
        self._wait_scanner(row, self.ids.released, step=step)
        if after:
            self.board.run(after)
        return observe_state(self.board, self.ids)

    def set_shutter(self, stage: str, asserted: bool, *, wait: bool = True, step: int = 4_000_000) -> dict[str, Any]:
        """Drive shutter stage `S1` or `S2` from its catalog scanner row."""
        row = self.ids.row_for('shutter_button', stage)
        self.set_row(row, asserted)
        if wait:
            self._wait_scanner(row, self.ids.pressed if asserted else self.ids.released, step=step)
        return observe_state(self.board, self.ids)

    def set_card_present(self, present: bool, *, wait: bool = True, step: int = 4_000_000) -> dict[str, Any]:
        """Drive Slot 1 SD card detect (`CARD`) from its catalog connection (`sd-card-detect`)."""
        row = self.ids.row_by_key('CARD')
        self.set_row(row, present)
        if wait:
            self._wait_scanner(row, self.ids.pressed if present else self.ids.released, step=step)
        return observe_state(self.board, self.ids)


def boot_to_rec(board: RustApplicationBoard, *, initial_instructions: int = 300_000_000) -> dict[str, Any]:
    """Boot a cold GFX100S 2.13 board past first-start setup to a settled 2-layer REC screen."""
    controls = Gfx100sControls(board)
    board.run(initial_instructions)
    for _ in range(4):
        if observe_state(board, controls.ids)['ui_mode'] == 3:
            break
        controls.press('disp_back_button', after=100_000_000)
    # Settle past the initial REC mode-entry OSD refresh (~705M, 1-layer frame) into steady 2-layer REC.
    board.run(120_000_000)
    for _ in range(8):
        st = observe_state(board, controls.ids)
        if st['ui_mode'] == 3 and st['frame'] and st['frame']['layers'] >= 2:
            return st
        board.run(25_000_000)
    return observe_state(board, controls.ids)
