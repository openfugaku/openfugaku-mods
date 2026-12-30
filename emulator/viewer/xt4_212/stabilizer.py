"""The stock IS MODE walkthrough on X-Processor 4 bodies: what the main CPU commands its in-body stabilizer.

An XP4 body's stabilizer is a separate controller on an SPI link (FujiMod `stabilizer_link`). The emulator
models that link's frames and replies, not the controller's servo or a sensor stage, so there is no stage
position to measure as the XP5 adapter does (`emulator.viewer.xp5.walkthrough`: companion core plus the
input-capture stage). What the emulator shows is the camera's side: the value the stock menu stored and the
stabilizer mode the camera sent over the link, which the link model logs per command id (device state
`input.commands` of the SPI controller: frames, latest data and tick, recent data changes).

`observation.ibis` in walkthrough.json declares, per body:

- `setting`: the settings-store byte of UI_SETP_BLURRING_CORRECT_MODE; each mode's stored `value`;
- `menu_setting`: the `observation.menu.settings` row that sets it; each mode's `option` there;
- `link`: the SPI controller device, the mode command id and the data bits that carry the mode, the RAM
  byte where the camera keeps the mode it last commanded (`sent`), and the periodic status command ids
  whose frames show the controller is still polled; each mode's `link_mode`;
- `settle_seconds` on the REC screen with no input, and `half_press_seconds` with S1 held.

`exercise_ibis_mode` reports `native_commit` when the store holds the mode's value, the camera sent the
mode command after the menu change, the latest one carries the mode's link mode and the camera's own
sent-mode byte agrees. It reports `actuator_matches` when the commanded servo state follows the mode on
the REC screen: over the idle settle time and while S1 is held (the firmware's scanner shows the half
press), the camera sent no other mode, the latest mode command still carries the mode's link mode, and
the periodic status frames went on. The commanded state per mode is CONTINUOUS: correct always (link
mode 1); SHOOTING ONLY: correct while shooting (link mode 2: the camera sends no S1 command, the mode
itself names when to correct); OFF: never (link mode 0). This is the commanded state, not a measured
correction: the emulator has no stabilizer servo or stage, and the X-S10 declaration's replies are data 0.
"""
import json

SERVO = {0: 'off', 1: 'correct always', 2: 'correct while shooting'}


class StabilizerLinkIbis:
    """`stock_ibis_modes` and `exercise_ibis_mode` from `observation.ibis` (module documentation).

    A body supplies `_set_ibis_option(option)`, its stock menu walk; the S1 press uses the shared XP4
    shutter pads and scanner rows."""

    def _ibis(self):
        located = self._observation.get('ibis')
        if located is None:
            raise ValueError(f'{self.catalog.data["body_id"]} has no stock IBIS capability')
        return located

    def stock_ibis_modes(self):
        """The stock IS MODE values, in the order that makes each one a change of the stored value."""
        located = self._observation.get('ibis')
        if located is None:
            return []
        return [dict(id=mode['id'], label=mode['label']) for mode in located['modes']]

    def _set_ibis_option(self, option):
        raise NotImplementedError(f'{self.catalog.data["body_id"]} declares no stock IS MODE menu walk')

    def _link_commands(self, link):
        """The stabilizer link's command log, {command id: log} (FujiMod stabilizer_link)."""
        states = json.loads(self.board._native.device_states(link['device']))
        if len(states) != 1 or 'commands' not in (states[0].get('input') or {}):
            raise RuntimeError(f'Expected one stabilizer link with a command log on {link["device"]}')
        return {int(key): value for key, value in states[0]['input']['commands'].items()}

    @staticmethod
    def _mode_command(link, commands):
        """(latest link mode, its tick, mode command frames); the mode is None before the first one."""
        log = commands.get(link['mode_command'])
        if log is None:
            return None, None, 0
        return log['data'] & link['mode_mask'], log['tick'], log['count']

    @staticmethod
    def _status_frames(link, commands):
        return sum(commands.get(command, {}).get('count', 0) for command in link['status_commands'])

    def _window(self, link, seconds, hold=None):
        """Run `seconds` of presentation time (inside `hold`'s press and release when given) and report the
        mode commands and status frames the link logged over it."""
        before = self._link_commands(link)
        if hold is not None:
            hold(True)
        self._run_for(round(seconds * 1e9))
        if hold is not None:
            hold(False)
        after = self._link_commands(link)
        mode, _, frames = self._mode_command(link, after)
        return dict(seconds=seconds, link_mode=mode, mode_commands=frames - self._mode_command(link, before)[2],
                    status_frames=self._status_frames(link, after) - self._status_frames(link, before))

    def _half_press(self, held):
        """S1 on the shutter's half-press pad, until the firmware's scanner row for that pad shows it."""
        ids = self._ids()
        half, _ = self._shutter_pads()
        row = next((item for item in ids.rows if item.get('debug_key') == 'S1'
                    and (item.get('scanner') or {}).get('witness', {}).get('source') == half[0] << 16 | half[1]),
                   None)
        if row is None:
            raise NotImplementedError(f'{self.BODY} has no scanner row for the S1 pad {half[0]}.{half[1]}')
        if self.guide is not None and not self._closed:
            self.guide.input('shutter_button', held, self._seconds())
        self.board.set_gpio_input(half[0], half[1], half[2] if held else not half[2])
        self._wait_scanner(row, ids.pressed if held else ids.released, 'S1 ' + ('pressed' if held else 'released'))

    def exercise_ibis_mode(self, mode):
        """Set IS MODE through the stock menu and observe the stabilizer commands on the REC screen
        (module documentation)."""
        located = self._ibis()
        row = next((entry for entry in located['modes'] if entry['id'] == mode.get('id')), None)
        if row is None:
            raise ValueError(f'No stock IS MODE {mode.get("id")!r}')
        setting, link = located['setting'], located['link']

        def read(declared):
            return int.from_bytes(self.read(declared['address'], declared['width']), 'little')
        before = read(setting)
        start = self._mode_command(link, self._link_commands(link))
        self._set_ibis_option(row['option'])
        commanded, tick, frames = self._mode_command(link, self._link_commands(link))
        stored, sent = read(setting), read(link['sent'])
        commit = (stored == row['value'] and frames > start[2] and commanded == row['link_mode']
                  and sent == row['link_mode'])
        idle = self._window(link, located['settle_seconds'])
        shooting = self._window(link, located['half_press_seconds'], self._half_press)
        follows = all(window['link_mode'] == row['link_mode'] and window['mode_commands'] == 0
                      and window['status_frames'] > 0 for window in (idle, shooting))
        shown = dict(mode=row['id'], native_commit=commit, actuator_matches=commit and follows,
                     setting=dict(before=before, stored=stored, expected=row['value'], option=row['option']),
                     link=dict(device=link['device'], mode_command=link['mode_command'], mode_before=start[0],
                               mode=commanded, expected_mode=row['link_mode'], sent=sent,
                               mode_commands=frames - start[2], tick=tick, servo=SERVO.get(commanded)),
                     rec_idle=idle, half_press=shooting,
                     observed='the stabilizer mode the camera commands over the link; no stage is modeled')
        if self.guide is not None:
            self.guide.report.setdefault('ibis', []).append(dict(
                shown, instructions=self.board.instructions, virtual_ticks=self.board.virtual_ticks))
        return shown
