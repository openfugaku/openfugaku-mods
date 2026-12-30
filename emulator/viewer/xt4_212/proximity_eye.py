"""An eye at the proximity eye sensor of an X-Processor 4 body, for EYE SENSOR DELAY guides.

The sensor is a register chip at 0x39 on byte I2C that takes a command byte; the body record declares it. A guide moves
an eye by setting the chip's 16-bit sample (registers 0x18-0x19) and its interrupt status bit, the bit the chip's 0xe5
special function clears. The stock eye task polls the chip on a 100 ms timer and publishes the approach or departure key
through eye_sensor_publish_key. `Eye` watches that call and the poll, and counts time in stock polls.

Stock also restarts the sensor every 3 s (30 polls): it stops polling for about two polls, configures the chip again and
clears the interrupt bit. A chip whose sample is still past its threshold would raise the bit again; the modeled chip does
not, so an eye that moves during a restart is lost here. A guide step takes camera time of its own (its picture), so a
guide checks that no restart is near before it moves the eye (`Eye.clear_of_restart`).

Bodies: X-S10 3.11 and X-T30 2.01. Each guide passes
its own body's sensor configuration routine, the end of a restart.
"""
import json

SAMPLE = 0x18                   # 16-bit proximity sample, low byte first
NEAR, AWAY = 1000, 100          # above the stock near threshold, below its away threshold
POLL_TICKS = 5_400_000          # guest ticks of the 100 ms poll timer
RESTART_POLLS = 30              # polls from a configuration to the next restart
SETTLED_POLLS = 14              # polls `settle` leaves before the next restart: the 0.6 SEC check runs ten
POLL_STEP_INSTRUCTIONS = 5_000_000   # an eye-task poll is about 50 million instructions of all cores
NEAR_STATE, AWAY_STATE = 1, 2


def _native(camera):
    return camera.board.native


def watch_every_entry(camera, addresses):
    """Record every entry of `addresses`, not only the first."""
    _native(camera).watch_pcs(sorted(addresses), every_entry=True)


def _target(camera):
    from tools import firmware_registry as registry
    path = registry.ROOT / 'decomp/mods/targets' / f'{camera.catalog.firmware_id}.json'
    return {name: int(value, 16) for name, value in json.loads(path.read_text())['symbols'].items()}


def proximity_chip(camera):
    """(bus node, address, status register, status bit) of the body's command-byte register chip.

    The board names its byte I2C nodes by kind: `byte-i2c` for a body's only bus, `byte-i2c#n` for the nth
    of several in bus order."""
    from tools import catalog_records
    buses = catalog_records.body(camera.catalog.data['body_id'])['hardware']['reset_inputs']['byte_i2c_inputs']
    order = sorted(buses, key=int)
    found = [(bus, chip) for bus in order for chip in buses[bus].get('register_chips') or ()
             if chip.get('command_byte')]
    assert len(found) == 1, (f'The {camera.catalog.data["body_id"]} body record must declare one eye sensor chip',
                             found)
    (bus, chip), = found
    (_, status, bit), = chip['command_byte']['clears']
    node = 'byte-i2c' if len(order) == 1 else f'byte-i2c#{order.index(bus)}'
    return node, chip['address'], status, bit


def set_eye(camera, near):
    """The eye at the sensor (`near`) or away: a new sample with the interrupt status bit set."""
    node, address, status, bit = proximity_chip(camera)
    sample = NEAR if near else AWAY
    board = _native(camera)
    board.byte_i2c_register_input(node, address, SAMPLE, sample & 0xff)
    board.byte_i2c_register_input(node, address, SAMPLE + 1, sample >> 8)
    board.byte_i2c_register_input(node, address, status, bit)


class Eye:
    """Stock polls and published keys since the guide started watching. One watch per board: `Eye.of`."""

    @classmethod
    def of(cls, camera, configure):
        native = _native(camera)
        eye = getattr(camera, '_eye_sensor_watch', None)
        if eye is None or eye.native is not native:
            eye = cls(camera, configure)
            camera._eye_sensor_watch = eye
        return eye

    def __init__(self, camera, configure):
        self.configure = configure
        self.native = _native(camera)
        self.camera = camera
        symbols = _target(camera)
        self.poll, self.publish = symbols['eye_sensor_poll'], symbols['eye_sensor_publish_key']
        watch_every_entry(camera, [self.poll, self.publish, configure])
        # The poll's state byte (0 unknown, 1 eye near, 2 eye away) sits two bytes before the away threshold
        # (0x018223a6 and 0x018223a8 on the X-S10 3.11; 0x0150bf4e and 0x0150bf50 on the
        # X-T30 2.01).
        self.state_address = symbols['eye_sensor_away_threshold'] - 2

    def stock_state(self):
        return self.camera.read(self.state_address, 1)[0]

    def events(self, since):
        """[(kind, tick)] after guest tick `since`: kind 'poll' for a stock poll, else the published key."""
        rows = sorted((row['tick'], row['pc'], row['arguments'][0])
                      for row in json.loads(_native(self.camera).pc_entries())
                      if row['pc'] in (self.poll, self.publish) and row['tick'] > since)
        return [('poll' if pc == self.poll else key, tick) for tick, pc, key in rows]

    def run_polls(self, count, label):
        """Run until the eye task has polled `count` more times (one 100 ms timer poll each). The camera runs in
        steps far shorter than a poll so that a glance lasts one poll."""
        since = self.camera.board.virtual_ticks
        for _ in range(count * 40):
            if sum(1 for kind, _ in self.events(since) if kind == 'poll') >= count:
                return
            self.camera._run(POLL_STEP_INSTRUCTIONS)
        raise TimeoutError(f'{label}: the eye task polled fewer than {count} times')

    def _configured(self):
        """Guest tick of the last sensor configuration since the watch started, or None."""
        ticks = [row['tick'] for row in json.loads(_native(self.camera).pc_entries()) if row['pc'] == self.configure]
        return max(ticks, default=None)

    def clear_of_restart(self, polls):
        """Return with at least `polls` stock polls left before the next sensor restart: at once, or after the next
        restart and the poll that follows it."""
        last = self._configured()
        if last is not None and self.camera.board.virtual_ticks - last < (RESTART_POLLS - 1 - polls) * POLL_TICKS:
            return
        for _ in range(2 * RESTART_POLLS):
            self.run_polls(1, 'the eye task to restart the sensor')
            if self._configured() != last:
                return
        raise TimeoutError(f'the eye task did not restart the sensor within {2 * RESTART_POLLS} polls')

    def keys(self, since):
        """[(key, polls from tick `since` up to and including the one that published it, ticks)]."""
        result, polls = [], 0
        for kind, tick in self.events(since):
            if kind == 'poll':
                polls += 1
            else:
                result.append((kind, polls, tick - since))
        return result


def settle(eye):
    """Start from an eye away from the sensor, stock in its away state, with SETTLED_POLLS to the next restart."""
    set_eye(eye.camera, False)
    eye.run_polls(4, 'the eye task to see no eye')
    eye.clear_of_restart(SETTLED_POLLS)
    assert eye.stock_state() == AWAY_STATE, eye.stock_state()


def glance_at(eye):
    """An eye for one poll: stock sees it (its state turns near), then it leaves."""
    set_eye(eye.camera, True)
    eye.run_polls(1, 'the eye task to see the eye')
    # A poll counts from its first instruction, and it writes the state a little later: let this one end.
    since = eye.camera.board.virtual_ticks
    while eye.stock_state() != NEAR_STATE and all(kind != 'poll' for kind, _ in eye.events(since)):
        eye.camera._run(POLL_STEP_INSTRUCTIONS)
    assert eye.stock_state() == NEAR_STATE, eye.stock_state()
    set_eye(eye.camera, False)
