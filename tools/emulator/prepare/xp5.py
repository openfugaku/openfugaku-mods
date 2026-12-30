"""Open checked AArch64 inputs in the current Python process."""
from __future__ import annotations

import json
import hashlib
from pathlib import Path
import weakref

from tools import firmware_registry
from tools.emulator.prepare import run_configuration


class Xp5Core:
    def __init__(self, board, core):
        self._board, self.core = weakref.ref(board), core

    def reg_read(self, name):
        from fujimod._native.emulator import arm64_register
        return self._board()._native.reg_read(self.core, arm64_register(name))

    def reg_write(self, name, value):
        from fujimod._native.emulator import arm64_register
        self._board()._native.reg_write(self.core, arm64_register(name), value)


class Xp5Board:
    """In-process XP5 session for offline rehearsals and discovery.

    `update` replaces the registry's update file with a caller-verified copy of it.
    `camera_settings` (name -> value, such as setup=done and language=en) boots the loader
    start from the user profile the firmware's catalog settings layout locates.
    `card_files` (SD card name -> host path) inserts a card holding those files in slot 1
    and `card_image` inserts a card image there; `second_card_files` and `second_card_image`
    do the same for slot 2 of a body with two slots. `scene` is the board's scene document.
    `boot_rom` is the mask ROM file of a ROM or SD card start that begins in the ROM.
    """

    # The SD host of slot 1 (the processor catalog sd-host block), named by its base address.
    SD_SLOT_NODE = '0xff9b0000'
    # The SD host of slot 2, on bodies with two slots.
    SD_SLOT_2_NODE = '0xff9b4000'
    # Stage code that runs PC callbacks on other boards reads this; XP5 offers
    # instruction_points/instruction_event instead and never calls it.
    instruction_observer = None

    def __init__(self, *, configuration_id, overlays=(), quantum=1000, discovery=False,
                 engine=None, instructions_per_tick=None, manifest=None, update=None,
                 camera_settings=None, card_files=None, card_image=None, scene=None, boot_rom=None,
                 second_card_files=None, second_card_image=None, flash_seeds=(),
                 execution_policy=None):
        from fujimod import _native
        from fujimod.emulator.board import Board
        from fujimod.emulator.timing import normalize_instructions_per_tick

        selection = run_configuration.resolve(configuration_id, overlays=overlays)
        entry = firmware_registry.load(selection.firmware_id)
        rate = None if instructions_per_tick is None else normalize_instructions_per_tick(instructions_per_tick)
        self.console_lines = []
        self._failure = None
        with Path(_native.__file__).open('rb') as extension:
            digest = hashlib.file_digest(extension, 'sha256').hexdigest()
        selected_engine = engine if engine is not None else selection.configuration['execution']['engine']
        self._backend = dict(name='native', engine=selected_engine, extension_sha256=digest)
        try:
            self.session = Board.from_inputs(
                configuration_id=configuration_id, overlays=overlays,
                update=firmware_registry.source_path(entry) if update is None else update, engine=engine,
                discovery=discovery, quantum=quantum, instruction_rate=rate, manifest=manifest,
                camera_settings=dict(camera_settings or {}),
                card_files=None if card_files is None else dict(card_files),
                card_image=card_image, scene=scene, boot_rom=boot_rom,
                execution_policy=execution_policy,
                # Saved internal-flash contents replace the update-derived image at these offsets.
                **({'flash_seeds': [(offset, str(path)) for offset, path in flash_seeds]}
                   if flash_seeds else {}),
                # Passed only when given, so a body with one slot calls the binding as before.
                **({} if not second_card_files and second_card_image is None else dict(
                    second_card_files=None if second_card_files is None else dict(second_card_files),
                    second_card_image=second_card_image)),
            )
        except _native.emulator.NativeError as error:
            if selected_engine == 'hypervisor' and 'create VM' in str(error):
                error.add_note('Launch this command with native/python_hvf.py --')
            raise
        self.quantum, self.discovery = self.session.quantum, discovery
        # Low DRAM bank at 0 (catalog manifest.toml); board ticks are nanoseconds.
        from types import SimpleNamespace
        self.profile = SimpleNamespace(ram_size=0x40000000, soc={'id': 'xp5'}, board={})
        # USB cable and bus inputs given to this session, in order.
        self._external_inputs = []
        self._native = self.session.native
        self.cpus = [Xp5Core(self, core) for core in range(len(self.instruction_counts))]
        # CardFiles and saved_photos read the firmware-written card through this node.
        self.native_storage_nodes = ({'sd-host': self.SD_SLOT_NODE}
                                     if card_files or card_image is not None else {})
        if second_card_files or second_card_image is not None:
            self.native_storage_nodes['sd-host-2'] = self.SD_SLOT_2_NODE

    @property
    def native(self):
        """The native board, for observers that read its counters (fujimod.perf)."""
        return self._native

    @property
    def virtual_ticks(self):
        return self._native.now

    @property
    def instruction_counts(self):
        return self._native.instructions

    @property
    def instructions(self):
        return sum(self.instruction_counts)

    @property
    def failure(self):
        return self._failure

    @property
    def quiescent(self):
        return self._native.quiescent

    def _execute(self, execute):
        from fujimod._native.emulator import NativeError
        failure = None
        try:
            execute()
        except NativeError as error:
            failure = str(error)
        console = self._native.take_console()
        self.console_lines.extend(console)
        self._failure = None if failure is None else dict(message=failure)
        return dict(now=self.virtual_ticks, instructions=self.instruction_counts, failure=failure, console=console)

    def run_until(self, tick):
        return self._execute(lambda: self._native.run_until(tick, self.quantum))

    def run(self, limit, *, until=None):
        return self._execute(lambda: self._native.run(limit, self.quantum, pause_at_tick=until))

    def read_memory(self, address, size, cpu_id=0, *, virtual=False):
        read = self._native.read_virtual if virtual else self._native.mem_read
        return read(cpu_id, address, size)

    def memory_digest(self, address, size):
        return json.loads(self._native.range_digest(address, size))

    def write_memory(self, address, data, *, cpu_id=0):
        self._native.mem_write(cpu_id, address, bytes(data))

    def translate(self, address, access='read', *, cpu_id=0):
        return self._native.translate(cpu_id, address, access)

    def input(self, key, pressed=True, *, at=None):
        now = self.virtual_ticks
        at = now if at is None else at
        if at < now:
            raise ValueError('Input edge precedes current guest time')
        self._native.xp5_key(at, key, pressed)
        return dict(at=at)

    def gpio_input(self, port, pin, high):
        self._native.xp5_gpio_input(port, pin, high)

    def install_mod(self, build, firmware_id, firmware_sha256):
        """Install an emulator mod build between run slices (FujiMod's loader); returns its report."""
        return json.loads(self._native.xp5_install_mod(str(build), firmware_id, firmware_sha256))

    def set_position(self, dial, position, *, at=None):
        """Queue a latched dial or switch position (the body's `--set` names) at guest time `at`."""
        now = self.virtual_ticks
        at = now if at is None else at
        if at < now:
            raise ValueError('Position change precedes current guest time')
        self._native.xp5_set_position(at, dial, position)
        return dict(at=at)

    def detach_lens(self):
        """Take the lens off the mount now, as a photographer does with the body on."""
        self._native.detach_lens()

    def attach_lens(self, part):
        """Fit an X-mount lens part (its catalog part record) on the empty mount now."""
        self._native.attach_lens(json.dumps(part))

    # USB cable and host bus inputs on the board's DWC3 device controller (processor
    # catalog block), with the reply JSON of prepare/xpp.py, so
    # tools/emulator/usb_host.UsbHost works unchanged.
    def set_usb_cable(self, connected):
        """Plug or unplug a cable from a data host: status word, supply bits and data lines."""
        self._native.xp5_usb_cable(bool(connected))
        self._external_inputs.append(dict(kind='usb cable', connected=bool(connected), at_ticks=self.virtual_ticks))

    def usb_bus_reset(self):
        self._native.xp5_usb_bus_reset()
        self._external_inputs.append(dict(kind='usb bus reset', at_ticks=self.virtual_ticks))

    def usb_transaction(self, endpoint, *, setup=False, out=None):
        return self._native.xp5_usb_transaction(endpoint, setup, None if out is None else bytes(out))

    def usb_reply(self, ident):
        reply = self._native.xp5_usb_reply(ident)
        return None if reply is None else json.loads(reply)

    def usb_consume_reply(self, ident):
        self._native.xp5_usb_consume(ident)

    def usb_state(self):
        return json.loads(self._native.xp5_usb_state())

    def usb_running(self):
        return self.usb_state()['state']['running']

    def power_supply(self):
        """The supply: "on", "off" (waiting for the wake alarm) or "wake"."""
        return self._native.xp5_power_supply()

    def power_controller_registers(self):
        """The power controller's registers by index, readable while the supply is off."""
        return self._native.xp5_power_controller_registers()

    def checkpoint(self):
        """An exact session keyframe; refused while host instrumentation is armed."""
        return self.session.checkpoint()

    def restore_checkpoint(self, saved):
        self.session.restore_checkpoint(saved)

    def scanout_frames(self):
        return [dict(output=output, sequence=sequence, width=width, height=height, rgba=rgba)
                for output, sequence, width, height, rgba in self._native.take_frames()]

    def latest_frames(self):
        """The newest frame of each display output seen so far (scanout_frames takes only new ones)."""
        latest = self.__dict__.setdefault('_latest_frames', {})
        for frame in self.scanout_frames():
            # Guest time at which the frame was taken from the board (frames are sparse).
            latest[frame['output']] = dict(frame, arrived_ticks=self.virtual_ticks)
        return list(latest.values())

    def instruction_points(self, core, addresses):
        self._native.instruction_points(core, addresses)

    def instruction_event(self):
        return self._native.instruction_event()

    def execution_boundary(self):
        import copy
        registers = [tuple(cpu.reg_read(name) for name in ('pc', 'sp', 'pstate')) for cpu in self.cpus[:-1]]
        companion = len(self.cpus) - 1
        registers.append((self.cpus[-1].reg_read('r15'), self.cpus[-1].reg_read('r13'),
                          self._native.reg_read(companion, json.dumps({'Arm32': 'Xpsr'}))))
        return (self.snapshot(), copy.deepcopy(self.failure), tuple(registers))

    def state(self):
        return json.loads(self._native.state())

    def discovery_report(self):
        state = self.state()
        return dict(execution_mode=state['execution_mode'], counts_as_boot=state['counts_as_boot'],
                    execution_backend=self._backend, unmodeled_mmio=state['bus']['unmodeled'],
                    intervention_frontier=state['bus']['frontier'], worklist=[])

    def snapshot(self):
        return dict(board=self.state(), backend=self._backend, unmodeled_devices=[])

    def close(self):
        self.session.close()

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.close()
