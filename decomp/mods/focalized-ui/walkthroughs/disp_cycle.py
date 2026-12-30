"""DISP/BACK cycles the stock shooting display modes with every press.

Stock applies the display mode (ui_apply_setting), then ignores DISP/BACK
until its display change completes (event 0x41 of record_transition_state's
+0x38 machine in state 3). Under FujiMod the hidden FUJIMOD menu's layout ran
inside that window and kept it open for 90-350 ms (stock: 1-150 ms), so the
X-E2S swallowed presses after a display change."""
from fujimod.walkthroughs import walkthrough
from emulator.viewer.probe_table import ProbeTable

DISP_MODE = 0xf0          # ui_input_settings.disp_mode
LOCKOUT_LIMIT_MS = 200
TICKS_PER_MS = 12_000


def _disp_mode(camera):
    return camera.word(camera.symbols['ui_input_settings'] + DISP_MODE)


class _Lockouts:
    """Virtual time from each display-mode apply to the end of its change."""

    def __init__(self, camera):
        self.camera, self.applied, self.lockouts = camera, None, []
        self.routines = {camera.symbols['ui_apply_setting'] & ~1: self._apply,
                         camera.symbols['ui_state_0038_event_41_state_3_00f95648'] & ~1: self._done}

    def _apply(self, cpu):
        self.applied = self.camera.board.virtual_ticks

    def _done(self, cpu):
        if self.applied is not None:
            self.lockouts.append((self.camera.board.virtual_ticks - self.applied) // TICKS_PER_MS)
            self.applied = None

    def __enter__(self):
        camera = self.camera
        observation = camera.__dict__.setdefault('_observation_probes', ProbeTable())
        for address, callback in self.routines.items():
            camera._probes.setdefault(address, [])
            observation.setdefault(address, []).append(callback)
        if camera.board.instruction_observer is None:
            camera.board.instruction_observer = camera._breakpoint
        self._refresh()
        return self

    def __exit__(self, *exc):
        camera = self.camera
        for address, callback in self.routines.items():
            callbacks = camera._observation_probes.get(address, [])
            if callback in callbacks:
                callbacks.remove(callback)
            if not callbacks:
                camera._observation_probes.pop(address, None)
                if not camera._probes.get(address):
                    camera._probes.pop(address, None)
        self._refresh()
        return False

    def _refresh(self):
        for core in (0, 1):
            self.camera.board.native.instruction_points(core, sorted(self.camera._probes))


@walkthrough('DISP/BACK changes the shooting display with every press')
def disp_cycle(camera, guide):
    camera.return_to_shooting()
    start = _disp_mode(camera)
    modes = [start]
    with _Lockouts(camera) as trace:
        while True:
            with guide.step('Press DISP/BACK'):
                before = _disp_mode(camera)
                camera.press('back')
                mode = _disp_mode(camera)
                assert mode != before, ('DISP/BACK did not change the display mode', mode)
                assert trace.lockouts and trace.lockouts[-1] <= LOCKOUT_LIMIT_MS, \
                    ('stock ignored DISP/BACK for too long', before, mode, trace.lockouts)
            if mode == start:
                break
            assert mode not in modes, ('display mode repeated before the cycle closed', modes, mode)
            modes.append(mode)
    assert len(modes) >= 2, modes
