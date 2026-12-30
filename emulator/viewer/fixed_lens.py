"""Stock lens checks of EXR II fixed-lens bodies, read from the emulated lens unit's own state.

The body's board fits its built-in lens from the catalog: a lens unit on an SPI controller channel
(two step motors, with a focus axis when the catalog declares one). The iris is the unit's second motor
(X70) or an I2C motor bridge (X100T). Positions come from that device state (`device_state_values`,
`device_states`). The aperture check pairs the iris with the stock iris task's own request and step count,
read at the addresses in `<firmware>/lens.json`; where that file also locates stock's focus position, the
focus check pairs the motor with it. Nothing writes guest state. A body whose board fits no such lens unit,
or whose iris task is not located, refuses with the reason.
"""
import json
from pathlib import Path

FOCUS_AXIS, IRIS_AXIS = 0, 1  # The motors the lens unit's calibrations read (fujimod LensUnit::publish_optics).
SETTLE_SECONDS = 1
IDENTIFY_SECONDS = 3  # A full iris move takes about 0.05 s on the X70.
IRIS_REST_SECONDS = .05  # Stock copies a request about 0.1 ms before it leaves the rest state for it.
# Iris bridge register 0, bit 6: out of reset. Stock initialization writes registers 40 00 00 10 (X100T 1.11
# 0xa150c4, bytes at 0xb4dbfc), and an untouched bridge holds 0. Bit 7 enables the output and stock drops it at
# rest (0xa1c114, watchdog 0xa15774), so an idle bridge is not required to hold it.
BRIDGE_OUT_OF_RESET = 0x40


def lens_unit(board, body):
    """The one lens unit's state: the SPI controller channel endpoint that has step-motor mechanics."""
    units = [channel['part'] for controller in json.loads(board.native.device_state_values('spi-controller'))
             for channel in controller.get('channels', [])
             if isinstance(channel.get('part'), dict) and 'mechanics' in channel['part']]
    if len(units) != 1:
        raise ValueError(f'{body}: the board fits {len(units)} built-in lens units on its SPI controllers, '
                         'not one')
    return units[0]


def iris_bridges(board):
    return json.loads(board.native.device_states('i2c-motor-bridge'))


def axis_periods(unit):
    """Each motor axis's programmed step period in register units, 0 while the driver has not programmed it.

    Mixed width (fujimod LensUnit::mixed): stock initialization clears both periods (X100T 1.11 table 0xb4dbd0)
    and only the start of a move programs them (0xa13884, never below 0x80). Banked (fujimod BankedClock::profile):
    a move needs all five periods of its axis, so the smallest is reported. Registers power up at 0, so a
    nonzero period is the driver's own write."""
    kind, registers = unit['protocol']['kind'], unit['registers']
    if kind == 'mixed_width':
        return [registers[base + 8] & 0xff | (registers[base + 9] & 0xff) << 8 for base in (0, 0x40)]
    if kind == 'banked':
        return [min(registers[base + index] for index in (3, 6, 7, 8, 9)) for base in (0, 0x10)]
    raise ValueError(f'No known period registers for the {kind} lens unit protocol')


def moving(motor):
    return motor['pending'] is not None or bool(motor['queue'])


def motor_target(motor):
    """Where the motor's pending and queued motions take it, or None when it is idle."""
    motions = ([motor['pending']] if motor['pending'] is not None else []) + list(motor['queue'])
    if not motions:
        return None
    return motor['position'] + sum(motion['sign'] * motion['remaining'] for motion in motions)


class MotorTravel:
    """Start, commanded and reached positions of one lens motor's moves, from samples of its state.

    Each move runs from idle to idle. It starts where its first motion began (the position less the steps
    that motion had made when first seen). Its commanded position is the target of the motions the motor
    last held (every target seen is kept in `targets`), and its observed position is where the motor rests
    once idle. The two are only as independent as the lens unit's answer to a stop: a silent stop leaves the
    motor short of its target, but the X70's banked unit answers one with a motion of zero steps, whose target
    is the resting position. `require_ring_followed` refuses such a move by its earlier targets. A move
    absorbed by an end stop still counts its steps down, so it converges on the clamped position and is not
    told apart."""

    def __init__(self, axis):
        self.axis, self.moves, self.rest, self._start, self._targets = axis, [], None, None, []

    def sample(self, unit):
        motor = unit['mechanics']['motors'][self.axis]
        target = motor_target(motor)
        if target is not None:
            if not self._targets:
                motion = motor['pending'] or motor['queue'][0]
                self._start = motor['position'] - motion['sign'] * motion['elapsed']
            if not self._targets or self._targets[-1] != target:
                self._targets.append(target)
            return False
        if self._targets:
            self.moves.append(dict(start=self._start, commanded=self._targets[-1], observed=motor['position'],
                                   targets=self._targets))
            self._targets = []
        self.rest = motor['position']
        return True

    @property
    def commanded(self):
        return [move['commanded'] for move in self.moves]

    @property
    def observed(self):
        return [move['observed'] for move in self.moves]


def require_ring_followed(start, turns, rest):
    """Require the motor's moves to form one unbroken path from `start` to `rest` that follows the ring.

    `turns` holds each ring turn's signed `steps` and the `moves` sampled for it. Every move must begin
    where the last one ended and reach the furthest target it was seen to have, every move of one turn must
    go the same way, and opposite ring directions must drive the motor in opposite directions."""
    position, ratio = start, None
    for turn in turns:
        steps, moves = turn['steps'], turn['moves']
        if not moves:
            raise RuntimeError(f'The focus motor did not move when the ring turned {steps:+} steps: {turns}')
        for move in moves:
            if move['start'] != position:
                raise RuntimeError(f"The focus motor left {position} unobserved: its next move began at "
                                   f"{move['start']}: {turns}")
            position = move['observed']
            travel = (position - move['start']) * steps
            direction = (travel > 0) - (travel < 0)
            if not direction:
                raise RuntimeError(f'A focus move ended where it began: {move}')
            if any((target - position) * (position - move['start']) > 0 for target in move['targets']):
                raise RuntimeError(f'A focus move stopped short of its target: {move}')
            if direction != (ratio := ratio or direction):
                raise RuntimeError(f'The focus motor moved the wrong way when the ring turned {steps:+} steps: '
                                   f'{move} in {turns}')
    if rest != position:
        raise RuntimeError(f'The focus motor left {position} unobserved and rests at {rest}: {turns}')


class FixedLens:
    """Mixin of the EXR II cameras: the stock `lens` stage for a body's built-in lens unit."""

    FOCUS_RING = 'focus_ring'  # The body's control that drives focus in M.

    def _lens_facts(self):
        """The firmware's located lens words, or None where none are located."""
        path = Path(__file__).parent / self.catalog.firmware_id.replace('-', '_') / 'lens.json'
        return json.loads(path.read_text()) if path.exists() else None

    def _lens_word(self, field):
        return int.from_bytes(self.board.read_memory(field['address'], field['width'], 0), 'little',
                              signed=field.get('signed', False))

    def _lens_report(self, key, shown):
        if self.guide is not None:
            self.guide.report.setdefault(key, []).append(shown)
        return shown

    def observe_lens(self):
        """Present: the board fits one lens unit. Initialized: once its motors rest (live view may still move
        the iris), the driver has programmed the step period of both motor axes and has taken every iris bridge
        out of reset. A lens that never comes to rest times out. Gives no input."""
        body = self.catalog.data['body_id']
        lens_unit(self.board, body)  # A board without one refuses before any wait.

        def rested():
            return (not any(moving(motor) for motor in lens_unit(self.board, body)['mechanics']['motors'])
                    and all(bridge['due'] is None for bridge in iris_bridges(self.board)))
        self.wait_until(rested, 'the lens motors rest', seconds=IDENTIFY_SECONDS)
        unit = lens_unit(self.board, body)
        motors = unit['mechanics']['motors']
        bridges = iris_bridges(self.board)
        periods = axis_periods(unit)
        controls = [(bridge['configuration'] or {}).get('control', 0) for bridge in bridges]
        return self._lens_report('lens', dict(
            present=True,
            initialized=all(periods) and all(control & BRIDGE_OUT_OF_RESET for control in controls),
            protocol=unit['protocol']['kind'], axis_periods=periods,
            motor_positions=[motor['position'] for motor in motors],
            focus_axis=unit['focus_calibration'] is not None,
            iris_bridges=[dict(position=bridge['position'], configuration=bridge['configuration'])
                          for bridge in bridges],
            limits='Emulated lens unit state; relative motor steps, no optical calibration claimed'))

    def _lens_wait(self, travels, seconds):
        """Sample the lens unit on every change for `seconds` of guest time, then until its motors rest."""
        from .shutter import TICKS_PER_SECOND
        end = self.board.virtual_ticks + round(seconds * TICKS_PER_SECOND)

        def rested():
            unit = lens_unit(self.board, self.catalog.data['body_id'])
            idle = all([travel.sample(unit) for travel in travels])
            return idle and self.board.virtual_ticks >= end
        self.wait_until(rested, 'the lens motors rest', seconds=seconds + 8)

    def exercise_lens_focus(self):
        """Select manual focus, turn the focus ring both ways, and pair each focus move the driver
        commands with the position the focus motor reaches. The motor is sampled from before the first
        turn until after the last. What carries the check: the motor rests without input, moves on every turn,
        reverses with the ring and leaves no gap between moves. Where stock's own focus position is located it
        must agree with the motor; stock counts it from the motor's own pulses, so it shows that stock followed
        the move, not an independent distance."""
        body = self.catalog.data['body_id']
        if lens_unit(self.board, body)['focus_calibration'] is None:
            raise ValueError(f'{body}: the fitted lens unit declares no focus axis')
        mode = self.control_position('focus_mode_selector')
        travel, inputs, turns = MotorTravel(FOCUS_AXIS), [], []
        located = (self._lens_facts() or {}).get('focus_position')
        self.set_focus_mode('mf')
        try:
            self._lens_wait([travel], SETTLE_SECONDS)
            travel.moves.clear()
            start = travel.rest
            self._lens_wait([travel], SETTLE_SECONDS)
            if travel.moves or travel.rest != start:
                raise RuntimeError(f'The focus motor moved without input from {start} to {travel.rest}: '
                                   f'{travel.moves}')
            stock = self._lens_word(located) if located else None
            # Turning the ring runs the guest until its last contact edge, and the motor follows meanwhile.
            with self.observe_input(lambda: travel.sample(lens_unit(self.board, body))):
                for steps in (5, -10):
                    first = len(travel.moves)
                    with self.guide.action(), self._input():
                        self.set_input(self.FOCUS_RING, 'turn', steps=steps, edge=True)
                        self._lens_wait([travel], SETTLE_SECONDS)
                    turns.append(dict(steps=steps, moves=travel.moves[first:], motor_position=travel.rest,
                                      stock_position=self._lens_word(located) if located else None))
                    inputs.append(dict(control=self.FOCUS_RING, steps=steps, instructions=self.board.instructions))
        finally:
            self._select_focus_position(mode)
        shown = self._lens_report('lens_focus', dict(
            native_inputs=inputs, start_position=start, stock_start_position=stock,
            commanded_positions=travel.commanded, observed_positions=travel.observed,
            turns=turns, unit='focus motor steps',
            limits='Relative unmeasured focus travel of the emulated lens unit; no diopter calibration claimed'))
        require_ring_followed(start, turns, travel.rest)
        if located and any(turn['stock_position'] - stock != turn['motor_position'] - start for turn in turns):
            raise RuntimeError(f"Stock's focus position left {stock} and the motor {start} by different travel: "
                               f'{turns}')
        return shown

    def _iris_task(self):
        """The stock iris task: whether it rests, the iris index last requested and the steps it has driven."""
        located = self._lens_facts()
        if located is None:
            raise ValueError(f'{self.catalog.firmware_id}: the stock iris task is not located')
        task = located['iris_task']
        state, index, steps = (self._lens_word(task[name]) for name in ('state', 'index', 'steps'))
        return dict(rests=state == task['rest_state'], index=index, steps=steps)

    def _iris(self):
        """The mechanism that moves the iris: its position, whether it moves and the sign of a closing step."""
        body = self.catalog.data['body_id']
        unit, bridges = lens_unit(self.board, body), iris_bridges(self.board)
        curve = unit['iris_calibration']
        if len(bridges) + (curve is not None) != 1:
            raise ValueError(f'{body}: expected one iris mechanism, found {len(bridges)} motor bridges and '
                             f'{"an" if curve else "no"} iris axis on the lens unit')
        if bridges:
            return dict(position=bridges[0]['position'], moves=bridges[0]['due'] is not None, closing=1)
        motor = unit['mechanics']['motors'][IRIS_AXIS]
        # The curve lists (position, f-number) by rising position: a falling f-number means a rising motor opens.
        return dict(position=motor['position'], moves=moving(motor), closing=1 if curve[-1][1] > curve[0][1] else -1)

    def _iris_at_rest(self, index):
        """Wait until stock has requested `index` and both its task and the iris have come to rest."""
        from .shutter import TICKS_PER_SECOND

        def rested():
            task, iris = self._iris_task(), self._iris()
            return task['index'] == index and task['rests'] and not iris['moves'] and dict(
                iris_index=index, commanded=task['steps'], iris=iris['position'])
        while True:
            rest = self.wait_until(rested, f'the stock iris task rests at iris index {index}', seconds=3)
            end = self.board.virtual_ticks + round(IRIS_REST_SECONDS * TICKS_PER_SECOND)
            self.wait_until(lambda: self.board.virtual_ticks >= end, 'the iris stays at rest', seconds=1,
                            until_tick=end)
            if rested() == rest:
                return rest

    def exercise_lens_aperture(self):
        """Hold S1 at three aperture ring stops in manual focus, where stock stops the iris down for S1 and
        opens it again on release, and pair the steps stock drove with the iris's travel.

        The iris index counts third stops from the widest one. The first hold, at the widest stop, gives the
        iris position of stock's step zero."""
        closing = self._iris()['closing']
        self._iris_task()  # An unlocated task refuses before any input.
        original, mode = self.control_position('aperture_ring'), self.control_position('focus_mode_selector')
        # Widest first; the catalog names a third stop F3.2 and lists the ring in its own direction.
        stops = sorted((row['id'] for row in self.control_positions('aperture_ring') if row['id'] != 'A'),
                       key=lambda stop: float(stop.removeprefix('F')))
        rests, inputs = [], []
        self.set_focus_mode('mf')
        try:
            for index in (0, len(stops) - 1, (len(stops) - 1) // 2):
                with self.guide.action(), self._input():
                    self.set_input('aperture_ring', 'position', position=stops[index], edge=True)
                    stage = self._shutter_stages()
                    stage('half_press')
                    try:
                        held = self._iris_at_rest(index)
                    finally:
                        stage('released')
                    rests += [dict(held, ring=stops[index], held=True),
                              dict(self._iris_at_rest(0), ring=stops[index], held=False)]
                inputs.append(dict(control='aperture_ring', position=stops[index],
                                   instructions=self.board.instructions))
        finally:
            with self.guide.action(), self._input():
                self.set_input('aperture_ring', 'position', position=original, edge=True)
            self._select_focus_position(mode)
        zero = closing * rests[0]['iris'] - rests[0]['commanded']
        commanded, observed = [rest['commanded'] for rest in rests], [closing * rest['iris'] - zero for rest in rests]
        shown = self._lens_report('lens_aperture', dict(
            native_inputs=inputs, commanded_positions=commanded, observed_positions=observed, rests=rests,
            unit='iris steps from the widest stop',
            limits='Relative steps of the emulated iris; no optical calibration claimed'))
        if commanded != observed:
            raise RuntimeError(f'Stock drove the iris to steps {commanded}, but the iris rests at {observed}')
        return shown

    def _select_focus_position(self, position):
        self.set_focus_mode(next(name for name, value in self.catalog.data['inputs']['focus_positions'].items()
                                 if value == position))
