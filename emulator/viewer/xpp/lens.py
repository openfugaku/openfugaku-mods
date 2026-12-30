"""Lens checks of the X-Processor Pro stock walkthroughs: the fitted lens's record, its aperture and its focus.

A command is a target the lens received from the body over the lens link, read from the device state of the lens
port. Its read-back is the body's own cached position, read from RAM at `observation.lens`. The stock AE and AF
issue the commands during a half press; nothing here writes guest memory.
"""
import json

LENS_PORT = 'xpp-lens-port'
# Short against the lens's shortest declared drive, so that no target is replaced between two samples.
SAMPLE_INSTRUCTIONS = 500_000
# The body caches aperture code c, below its lens's code count, as c + 31 (X-Pro2 5.11 0xbcc9a8).
APERTURE_FORM = 31


def aperture_code(cached):
    """The lens's aperture code of the body's cached aperture byte."""
    return cached - APERTURE_FORM if cached >= APERTURE_FORM else cached


def commands(samples, target, read_back):
    """Each new `target` the lens received after the first sample, as (commanded, observed) lists.

    A command's observation is the body's last read-back while that command was in force: by the sample that shows
    the next command, the body can already have read a position on the way to it."""
    changes = [index for index in range(1, len(samples)) if samples[index][target] != samples[index - 1][target]]
    return ([samples[index][target] for index in changes],
            [samples[index][read_back] for index in [*(after - 1 for after in changes[1:]), len(samples) - 1]] if changes else [])


class Lens:
    """Mixin of `XppCamera`: the lens checks of the stock `lens` guide."""

    def _lens_facts(self):
        from tools.walkthroughs.stock.native import observation
        return observation(self, 'lens')

    def _lens_line(self):
        states = json.loads(self.board.native.device_states(LENS_PORT))
        if len(states) != 1:
            raise RuntimeError(f'Expected one {LENS_PORT}, found {len(states)}')
        return states[0]['line']

    def _lens_sample(self):
        """The lens's targets with the body's cached positions."""
        located, line = self._lens_facts(), self._lens_line()

        def cached(name, signed=False):
            field = located[name]
            return int.from_bytes(self.board.read_memory(field['address'], field['width'], 0), 'little',
                                  signed=signed)
        return dict(focus_target=line['focus_target'], aperture_target=line['iris_target'],
                    focus=cached('focus_position', signed=True), aperture=aperture_code(cached('aperture')))

    def _lens_report(self, name, value):
        if self.guide is not None:
            self.guide.report.setdefault(name, []).append(value)
        return value

    def observe_lens(self):
        """The information page the body read from the lens at startup, and whether the lens is ready.

        Present: the page holds a lens code and a registration that is neither blank nor erased. Initialized: the
        lens is powered, has finished its start-up, is not moving, and the body holds its focus position."""
        located = self._lens_facts()
        store, line = located['identification'], self._lens_line()
        page = bytes(self.board.read_memory(store['address'], store['bytes'], 0))

        def text(span):
            return page[slice(*span)].rstrip(b'\0 ').decode('ascii', 'replace')
        code, registration = text(store['code']), page[slice(*store['registration'])]
        body_position = self._lens_sample()['focus']
        return self._lens_report('lens', dict(
            present=bool(code) and any(byte not in (0, 0xff) for byte in registration),
            initialized=line['powered'] and line['released'] and line['drive_until'] is None
            and body_position == line['focus'],
            lens_code=code, model=text(store['model']), body_focus_position=body_position,
            lens_focus_position=line['focus'], basis=located['basis']))

    def _lens_half_press(self):
        """Hold S1 in AF-S and release it; the lens samples from before the press until the lens rests again."""
        located = self._lens_facts()
        self.set_focus_mode('afs')
        samples = [self._lens_sample()]

        def sample_for(seconds):
            end = self.board.virtual_ticks + round(seconds * self.ticks_per_second)
            while self.board.virtual_ticks < end:
                self._run(SAMPLE_INSTRUCTIONS)
                samples.append(self._lens_sample())
        inputs = []

        def shutter(pressed):
            if self.guide is not None:
                self.input_index = self.guide.input('shutter_button', pressed, self._seconds())
                inputs.append(dict(control='shutter_half', pressed=pressed, input_index=self.input_index))
            else:
                inputs.append(dict(control='shutter_half', pressed=pressed))
            self._gpio(self._lines['shutter_half'], not pressed)
        shutter(True)
        try:
            sample_for(located['hold_seconds'])
        finally:
            shutter(False)
        sample_for(located['settle_seconds'])
        if self._lens_line()['drive_until'] is not None:
            raise RuntimeError('The lens is still moving after the half press')
        return inputs, samples

    def _exercise_lens(self, name, unit):
        inputs, samples = self._lens_half_press()
        commanded, observed = commands(samples, f'{name}_target', name)
        if not commanded:
            raise RuntimeError(f'The half press commanded no lens {name} change')
        return self._lens_report(f'lens_{name}', dict(
            native_inputs=inputs, commanded_positions=commanded, observed_positions=observed,
            start_position=samples[0][name], unit=unit, basis=self._lens_facts()['basis'],
            limits='The stock AE and AF chose the targets; the lens is the emulator model (no optics)'))

    def exercise_lens_aperture(self):
        """The stock AE stops the lens down for the half press and opens it again after the release."""
        return self._exercise_lens('aperture', 'lens aperture code')

    def exercise_lens_focus(self):
        """The stock contrast AF drives the lens through its search and back to the peak it found."""
        return self._exercise_lens('focus', 'lens focus position units')
