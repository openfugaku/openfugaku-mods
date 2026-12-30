"""Host facade over one native-prepared run configuration."""

from __future__ import annotations

from collections.abc import Callable, Sequence
from dataclasses import dataclass
from typing import TYPE_CHECKING, Self, cast

from emulator.boards.profile import ResolvedProfile

# FujiMod's default battery-backed clock, used by host tools that record it.
DEFAULT_CLOCK_SECONDS_2000 = 845_000_000


@dataclass(frozen=True)
class Preparation:
    """The native preparation of one run configuration and its host file roots."""

    configuration_id: str
    body_id: str
    firmware_id: str
    overlays: tuple[str, ...]
    prepared: dict
    resolved: dict
    root: object

    @classmethod
    def resolve(cls, *, configuration_id: str, overlays: Sequence[str] = (), root=None) -> Self:
        """Prepare one run configuration exactly as the camera builder does."""
        import json

        from fujimod._native import emulator as native
        from tools import firmware_registry

        prepared = json.loads(native.prepare_configuration(configuration_id, list(overlays)))
        return cls(configuration_id=prepared["configuration_id"],
                   body_id=prepared["body_id"], firmware_id=prepared["firmware_id"],
                   overlays=tuple(prepared["overlays"]), prepared=prepared,
                   resolved=prepared["resolved"],
                   root=firmware_registry.ROOT if root is None else root)

    @property
    def quantum(self):
        return self.prepared["quantum"]

    @property
    def execution(self):
        return self.prepared["execution"]

    @property
    def devices(self):
        return self.prepared["devices"]

    @property
    def scene(self):
        return self.prepared["scene"]

    @property
    def ram_size(self):
        return self.resolved["reference"]["body"]["dram_bytes"]

    @property
    def board(self):
        return {"id": self.body_id}

    @property
    def soc(self):
        return self.resolved["reference"]["soc"]

    @property
    def firmware(self):
        return self.resolved["reference"]["firmware"]

    @property
    def manifest(self):
        from tools import firmware_registry
        return firmware_registry.mapped_manifest(firmware_registry.load(self.firmware_id))

if TYPE_CHECKING:
    from fujimod.emulator.board import Board, ExecutionPolicy, Session

    from fujimod import _native


class RuntimeBoard:
    """Keep the inspected profile and public board owner together.

    All execution, inputs, memory access, checkpoints, and state observations
    delegate to the high-level native board. The wrapper adds the private
    firmware/profile identity used by host tools without compiling a second
    graph or device plan in Python.
    """

    def __init__(self, profile: ResolvedProfile, *, clock_seconds_2000: int | None = None) -> None:
        if not isinstance(profile, ResolvedProfile):
            raise TypeError("profile must be a native-prepared ResolvedProfile")
        self._bind(profile, profile.open_board(clock_seconds_2000=clock_seconds_2000))

    @classmethod
    def adopt(cls, owner: "Board", *, profile, quantum: int | None = None) -> Self:
        """Wrap a board another builder already opened and stopped.

        The camera builder opens a prepared run at REC; a host tool that reads
        the same preparation facts keeps the facade's execution, observation and
        checkpoint API without resolving or compiling a second graph.
        """
        instance = cls.__new__(cls)
        instance._bind(profile, owner)
        if quantum is not None:
            if type(quantum) is not int or quantum < 1:
                raise ValueError("adopted board quantum must be a positive integer")
            instance.quantum = quantum
        return instance

    def _bind(self, profile, owner: "Board") -> None:
        self.profile = profile
        self.configuration_id = profile.configuration_id
        self.body_id = profile.body_id
        self.firmware_id = profile.firmware_id
        self.overlays = profile.overlays
        self.quantum = profile.quantum
        self.prepared = profile.prepared

        self.entry = profile.resolved["start"]["kind"]
        nodes = self.prepared["devices"]["nodes"]
        from tools.emulator.prepare.card import storage_nodes

        self.native_storage_nodes = storage_nodes((node["name"], node.get("model") or {}) for node in nodes)
        self._sensor_inputs = tuple(sorted((self.prepared.get("scene") or {}).get("sensors") or ()))
        from tools.emulator.prepare.nand import Nand

        self.nand = (None if "nand" not in self.native_storage_nodes
                     else Nand(self, self.native_storage_nodes["nand"]))
        self._owner: Board = owner
        self.cpus = self._owner.cpus
        self._instruction_observer: Callable[[object, int, int], object | None] | None = None
        # Called at each completed run boundary; host memory watches re-arm through it.
        self._run_observers: list[Callable[[], None]] = []
        self._run_observer_store_watches: dict[Callable[[], None], tuple[tuple[int, int], ...]] = {}
        self._restore_observers: list[Callable[[], None]] = []
        self._running = False
        self.event_log: list[dict[str, object]] = []
        # Host-owned total budget across runs; None leaves each run's limit as given.
        self.instruction_ceiling: int | None = None

    def record(self, name, **fields):
        """Append one host observation at the current paused tick."""
        self.event_log.append(dict(tick=self.virtual_ticks, name=name, **fields))
        if len(self.event_log) > 20000:
            del self.event_log[:10000]

    @property
    def ram(self) -> range:
        """Body DRAM extent; host memory checks use its length."""
        return range(self.profile.ram_size)

    @property
    def tick_ratio(self) -> tuple[int, int]:
        rate = self.profile.execution.get("instructions_per_tick")
        if (not isinstance(rate, (list, tuple)) or len(rate) != 2
                or any(type(value) is not int or value < 1 for value in rate)):
            raise ValueError("Prepared execution has an invalid instructions_per_tick ratio")
        return cast(tuple[int, int], (rate[0], rate[1]))

    @property
    def native(self) -> _native.emulator.Board:
        return self._owner.native

    @property
    def _native(self) -> _native.emulator.Board:
        """The owned native board; host probes address it directly."""
        return self._owner.native

    @property
    def session(self) -> Session:
        return self._owner.session

    @property
    def instructions(self) -> int:
        return self._owner.instructions

    @property
    def virtual_ticks(self) -> int:
        return self._owner.virtual_ticks

    @property
    def quiescent(self) -> bool:
        return self._owner.quiescent

    @property
    def failure(self) -> dict[str, object] | None:
        return self._owner.failure

    @failure.setter
    def failure(self, value: dict[str, object] | None) -> None:
        # A restored successful checkpoint carries no failure. The native
        # builder owns its failure record and does not accept a host value.
        if value is not None:
            raise ValueError("A native builder board cannot record a host failure")

    def complete_state_json(self) -> dict[str, object]:
        """Return the complete native modeled state as direct JSON."""
        return self._owner.complete_state_json()

    def state_comparison(self) -> dict[str, object]:
        """Return the complete modeled state with host observations excluded."""
        from tools.emulator.prepare.state import runtime_state
        return runtime_state(self)

    @property
    def execution_policy(self) -> ExecutionPolicy:
        return self._owner.execution_policy

    def set_execution_policy(self, policy: ExecutionPolicy) -> None:
        self._owner.set_execution_policy(policy)

    @property
    def instruction_observer(self) -> Callable[[object, int, int], object | None] | None:
        return self._instruction_observer

    @instruction_observer.setter
    def instruction_observer(
        self, observer: Callable[[object, int, int], object | None] | None
    ) -> None:
        if observer is not None and not callable(observer):
            raise TypeError("instruction_observer must be callable or None")
        self._instruction_observer = observer

    def instruction_points(self, core: int, addresses: Sequence[int]) -> None:
        """Stop before selected aligned instruction addresses on one core."""
        if type(core) is not int or not 0 <= core < len(self.cpus):
            raise ValueError("core must identify a processor on this board")
        if isinstance(addresses, (str, bytes, bytearray)) or not isinstance(
            addresses, Sequence
        ):
            raise TypeError("instruction addresses must be a sequence of integers")
        if any(type(address) is not int for address in addresses):
            raise TypeError("instruction addresses must be integers")
        self.native.instruction_points(core, list(addresses))

    def watch_pcs(self, addresses: Sequence[int]) -> None:
        """Record entry into selected instruction addresses without pausing."""
        if isinstance(addresses, (str, bytes, bytearray)) or not isinstance(
            addresses, Sequence
        ):
            raise TypeError("PC watches must be a sequence of integers")
        if any(type(address) is not int for address in addresses):
            raise TypeError("PC watches must contain integers")
        self.native.watch_pcs(list(addresses))

    def _bounded_by_ceiling(self, limit: int) -> int:
        ceiling = self.instruction_ceiling
        if ceiling is None:
            return limit
        if type(ceiling) is not int or ceiling <= 0:
            raise ValueError("instruction_ceiling must be a positive instruction count")
        remaining = ceiling - self.instructions
        if remaining <= 0:
            raise RuntimeError(f"Total instruction ceiling reached ({ceiling:,})")
        return min(limit, remaining)

    def run(self, limit: int = 100000, *, pause_after: int | None = None,
            pause_at_tick: int | None = None,
            store_watches: list[tuple[int, int]] | None = None,
            device_watches: list[str] | None = None,
            contact_watch: bool = False) -> bool:
        limit = self._bounded_by_ceiling(limit)
        observer = self._instruction_observer
        observer_stores = [span for spans in self._run_observer_store_watches.values() for span in spans]
        if observer is None and not observer_stores:
            published = self._owner.run(limit, pause_after=pause_after,
                                        pause_at_tick=pause_at_tick,
                                        store_watches=store_watches,
                                        device_watches=device_watches,
                                        contact_watch=contact_watch)
            if self.native.instruction_event() is not None:
                raise RuntimeError("Instruction points require an instruction_observer")
            self._notify_run_observers()
            return published

        if type(limit) is not int or not 0 <= limit < 1 << 64:
            raise ValueError("limit must be an unsigned 64-bit instruction count")
        for name, value in (("pause_after", pause_after), ("pause_at_tick", pause_at_tick)):
            if value is not None and (type(value) is not int or not 0 <= value < 1 << 64):
                raise ValueError(f"{name} must be an unsigned 64-bit integer")
        start = self.instructions
        end = start + limit
        if end >= 1 << 64:
            raise ValueError("board instruction limit overflow")
        if pause_after is not None and pause_after <= start:
            pause_after = start + min(self.quantum, limit)
        watched_stores = [*(store_watches or ()), *observer_stores]
        published = False
        try:
            while self.instructions < end:
                self._running = True
                stopped = self.native.run_window(end, self.quantum, pause_after, pause_at_tick,
                                                 watched_stores or None, device_watches, contact_watch)
                stop = self.native.continuation_stop() if stopped and observer_stores else None
                address = stop.get('address') if stop and stop.get('kind') == 'store' else None
                observer_stop = (isinstance(address, int) and
                                 any(lo <= address < hi for lo, hi in observer_stores) and
                                 not any(lo <= address < hi for lo, hi in store_watches or ()))
                published |= stopped and not observer_stop
                self._running = False
                self._notify_run_observers()
                event = self.native.instruction_event()
                if event is None:
                    if observer_stop:
                        continue
                    break
                core, pc = event
                from fujimod.emulator.processor import InstructionAction

                current_observer = self._instruction_observer
                if current_observer is None:
                    raise RuntimeError("Instruction points require an instruction_observer")
                if current_observer(self.cpus[core], core, pc) is InstructionAction.PAUSE:
                    break
                self.native.instruction_resume(core, pc)
                # The next native window clears the previous publication's
                # stop record. Return this boundary to the passive wait first.
                if published:
                    break
        finally:
            self._running = False
        return published

    def _notify_run_observers(self) -> None:
        for observe in tuple(self._run_observers):
            observe()

    def execution_boundary(self):
        """Observe paused CPU, IRQ and scheduler state without running the board."""
        from fujimod.emulator.processor import rprofile_boundary
        return rprofile_boundary(self._owner)

    def run_until(self, tick: int) -> None:
        try:
            self._owner.run_until(tick)
        finally:
            self._notify_run_observers()

    def retain_persistent_media(self, fresh):
        """Carry this board's NAND contents into the board a power cycle boots next."""
        if (self.nand is None) != (fresh.nand is None):
            raise ValueError('Power cycle changed NAND topology')
        if self.nand is not None:
            fresh.nand.retain(self.nand.medium())

    def power_on(self, *, hold_controls: bool = False, fresh_card: bool = False,
                 run_to_rec: bool = True) -> None:
        """Power the built camera on with the media it last had."""
        self._owner.power_on(hold_controls=hold_controls, fresh_card=fresh_card,
                             run_to_rec=run_to_rec)
        self.quantum = self._owner.quantum

    def boot_to_rec(self, instruction_limit: int = 2_000_000_000, *,
                    on_progress: Callable[[Self], None] | None = None) -> dict[str, object]:
        """Run the camera until its observation is REC or stopped.

        on_progress(board) runs before each step of about a million
        instructions, the first before the first instruction, so an observer
        can apply external inputs at guest times during the boot.

        Every status reads FujiMod's whole catalog (0.13 CPU-seconds, longer
        than most steps take). REC needs graphics on a display output, so the
        steps before an output shows any ask for no status.
        """
        if type(instruction_limit) is not int or instruction_limit < 1:
            raise ValueError("instruction_limit must be a positive integer")
        start = self.instructions
        report = self._owner.status()
        while report["status"] == "running" and self.instructions - start < instruction_limit:
            if on_progress is not None:
                on_progress(self)
            before = self.instructions
            self.run(min(1_000_000, instruction_limit - before + start))
            # A step without progress is a stopped or powered-off camera.
            if (self.instructions == before or self._shows_graphics()
                    or self.instructions - start >= instruction_limit):
                report = self._owner.status()
        return report

    def _shows_graphics(self) -> bool:
        """Whether any display output has an enabled, configured graphics window."""
        return any(channel["enabled"] and channel["configured"]
                   for output in self.scanout_state()["instances"]
                   for layer in output["graphics"] for channel in layer["channels"])

    def release_holds(self) -> None:
        """Release the catalog's boot controls after a stopped open."""
        self._owner.release_holds()

    def read_memory(self, address: int, size: int, cpu_id: int = 0) -> bytes:
        if type(cpu_id) is not int or cpu_id not in (0, 1):
            raise ValueError("EXR II requester must be core 0 or core 1")
        return self._owner.read_physical(address, size)

    def inspect_memory(self, address: int, size: int, cpu_id: int = 0) -> bytes:
        """Read memory a wait observes without ending the wait on its stores."""
        if type(cpu_id) is not int or cpu_id not in (0, 1):
            raise ValueError("EXR II requester must be core 0 or core 1")
        return self._owner.inspect_physical(address, size)

    def write_memory(self, address: int, data: bytes, cpu_id: int = 0) -> None:
        if type(cpu_id) is not int or cpu_id not in (0, 1):
            raise ValueError("EXR II requester must be core 0 or core 1")
        self._owner.write_physical(address, data)

    def read_physical(self, address: int, size: int) -> bytes:
        """Read physical memory, as the native board does."""
        return self._owner.read_physical(address, size)

    def write_physical(self, address: int, data: bytes) -> None:
        """Write physical memory, as the native board does."""
        self._owner.write_physical(address, data)

    def read_memory_many(
        self, ranges: Sequence[tuple[int, int]], cpu_id: int = 0
    ) -> tuple[bytes, ...]:
        if type(cpu_id) is not int or cpu_id not in (0, 1):
            raise ValueError("EXR II requester must be core 0 or core 1")
        # The native board bounds the ranges itself; Board.read_physical_many
        # checks each one again in Python, which costs more than reading it.
        return tuple(self.native.physical_read_many(list(ranges)))

    def live_preview_state(self) -> dict[str, object]:
        """The live-view frame source's counters, as the native frame input keeps them."""
        import json

        return json.loads(self.native.frame_state("live_frames"))

    def set_live_rgb(self, width: int, height: int, rgb: bytes) -> dict[str, object]:
        self.session.set_image_rgb("live_image", width, height, rgb)
        return {"scene": "external-rgb", "width": width, "height": height}

    @property
    def imaging_hardware(self):
        """Imaging facts for the body selected by this prepared run."""
        board = ((self.profile.resolved["reference"].get("body") or {})
                 .get("hardware") or {}).get("board") or {}
        return board.get("imaging") or {}

    def set_scene_rgb(self, width: int, height: int, rgb: bytes,
                      *, white_luminance: float | None = None) -> dict[str, object]:
        """Publish one RGB radiance image to every declared sensor input.

        A run without a sensor input takes the image as its live image, unless
        the body declares physical radiometry, which needs a sensor."""
        radiometry = (self.imaging_hardware.get("capture_color") or {}).get("radiometry")
        if radiometry is not None and not self._sensor_inputs:
            raise ValueError("Physical RGB scene requires a connected sensor input")
        if white_luminance is None:
            white_luminance = 10000. if radiometry is None else radiometry["white_luminance"]
        for name in self._sensor_inputs:
            self.native.sensor_rgb(name, width, height, bytes(rgb), white_luminance)
        if radiometry is None:
            self.set_live_rgb(width, height, rgb)
        else:
            self.native.image_sensor("live_image")
        return {"scene": "external-rgb", "width": width, "height": height,
                "white_luminance": white_luminance, "luminance_unit": "cd/m²"}

    def set_scene_raf(self, raf: bytes) -> dict[str, object]:
        """Publish one RAF to every declared sensor input."""
        if not self._sensor_inputs:
            raise ValueError("The selected run declares no sensor input")
        for name in self._sensor_inputs:
            self.native.sensor_raf(name, bytes(raf))
        self.native.image_sensor("live_image")
        return {"scene": "external-raf"}

    def set_scene_raw16(self, width: int, height: int, raw: bytes) -> dict[str, object]:
        """Publish a little-endian U16 raster as is to every sensor input."""
        if not self._sensor_inputs:
            raise ValueError("The selected run declares no sensor input")
        if type(width) is not int or type(height) is not int or len(raw) != width * height * 2:
            raise ValueError("RAW scene requires width x height U16 samples")
        for name in self._sensor_inputs:
            self.native.sensor_raw16(name, width, height, bytes(raw))
        self.native.image_sensor("live_image")
        return {"scene": "external-raw16", "width": width, "height": height}

    def state(self) -> dict[str, object]:
        return self._owner.state()

    def checkpoint(
        self, previous: _native.emulator.Checkpoint | None = None
    ) -> _native.emulator.Checkpoint:
        return self._owner.checkpoint(previous)

    def restore_checkpoint(self, saved: _native.emulator.Checkpoint) -> None:
        self._owner.restore_checkpoint(saved)
        for observe in tuple(self._restore_observers):
            observe()

    def scanout(self, instance: int = 0, *, pixels: bool = True,
                diagnostics: bool = False, png: bool = False,
                main_video: bool = False):
        from emulator.scanout import observe

        return observe(self._owner.native, instance, pixels=pixels,
                       diagnostics=diagnostics, png=png,
                       main_video=main_video)

    def scanout_main(self, instance: int = 0, *, pixels: bool = True,
                     diagnostics: bool = False, png: bool = False):
        return self.scanout(instance, pixels=pixels, diagnostics=diagnostics, png=png,
                            main_video=True)

    def begin_mmio_watch(self, windows, *, limit):
        """Record native bus transactions in half-open address windows."""
        from .exr2 import BusRecordLimit, MmioWindow

        if self._running:
            raise RuntimeError('MMIO observation requires a paused board')
        if (not isinstance(windows, tuple) or not windows
                or any(not isinstance(window, MmioWindow) for window in windows)
                or type(limit) is not int or limit <= 0):
            raise ValueError('MMIO observation requires typed windows and a positive record limit')
        self._owner.native.transaction_watch_begin(
            [(window.begin, window.end) for window in windows], limit)

    def end_mmio_watch(self):
        from .exr2 import BusTransaction

        if self._running:
            raise RuntimeError('MMIO observation requires a paused board')
        import json

        batch = json.loads(self._owner.native.transaction_watch_end())
        if (not isinstance(batch, dict) or set(batch) != {'transactions', 'omitted'}
                or type(batch['omitted']) is not int or batch['omitted'] != 0
                or not isinstance(batch['transactions'], list)):
            raise ValueError('Native MMIO observation is incomplete')
        return tuple(BusTransaction.from_wire(row) for row in batch['transactions'])

    def scanout_state(self, node: str = "scanout") -> dict[str, object]:
        return self._owner.session.scanout_state(node)

    def snapshot(self) -> dict[str, object]:
        return self._owner.state()

    def close(self) -> None:
        self._owner.close()

    def __enter__(self) -> Self:
        self._owner.__enter__()
        return self

    def __exit__(self, *exc: object) -> None:
        self._owner.__exit__(*exc)


class LayerBoard(RuntimeBoard):
    """A camera FujiMod's builder opened, with the facts host tools read.

    The builder owns the native graph, so there is no host device list. The
    profile facts, media handles and run interface are the same facade a host
    factory board provides.
    """

    devices = ()

    def _bind(self, profile, owner: "Board") -> None:
        super()._bind(profile, owner)
        configuration = profile.resolved["configuration"]
        options = dict((configuration.get("preset") or {}).get("factory_options") or {})
        options.setdefault("clock_seconds_2000", DEFAULT_CLOCK_SECONDS_2000)
        options["camera_settings"] = dict(
            ((profile.resolved.get("inputs") or {}).get("settings") or {}).get("requested") or {})
        self._factory_options = options

    def set_hdmi_connected(self, connected: bool, *, source: str) -> None:
        """Plug or unplug the display on the body's HDMI cable: the cable
        contacts the body record declares and the display's hot-plug detect."""
        from tools import catalog_records

        if type(connected) is not bool or not isinstance(source, str) or not source:
            raise ValueError("HDMI connection input requires a boolean and source")
        cables = [row for row in catalog_records.body(self.body_id)["connections"]
                  if row["kind"] == "hdmi"]
        if len(cables) != 1:
            raise ValueError(f"body {self.body_id} declares no single HDMI connection")
        for signal in cables[0].get("signals", ()):
            if signal["kind"] == "gpio":
                level = signal["active_level"] if connected else not signal["active_level"]
                self.native.gpio_input("serial_gpio", signal["port"], signal["pin"], bool(level))
        self.native.hdmi_connection("hdmisink", "hdmi", connected)
        self.record("External HDMI display connection", connected=connected, source=source)

    @property
    def sd_card_geometry(self) -> dict:
        """The modeled card's FAT geometry."""
        import json

        from tools.emulator.prepare.card import CardFiles
        return json.loads(CardFiles.for_board(self).medium().geometry())


def open_layer_camera(firmware: str, *, boot: str = "stock", **request) -> LayerBoard:
    """Open a registry firmware's camera and wrap its own preparation."""
    from fujimod.emulator import Board
    from emulator.viewer.camera_builder import body_id, firmware_files

    owner = Board.open_camera(body=body_id(firmware), firmware=firmware, boot=boot,
                              firmware_files=firmware_files(firmware), **request)
    configuration_id = owner.native.configuration_id
    if configuration_id is None:
        owner.close()
        raise RuntimeError("The camera builder returned no run configuration")
    profile = Preparation.resolve(configuration_id=configuration_id,
                                  overlays=tuple(owner.native.overlays or ()))
    return LayerBoard.adopt(owner, profile=profile)


def open_layer_card(entry, files, *, hold_controls: bool = True,
                    card_present: bool = True,
                    nand: bytes | None = None,
                    card_layout: dict | None = None,
                    camera_settings: dict | None = None,
                    lens: str | None = None,
                    access_point: dict | None = None,
                    phone: dict | None = None,
                    movie_recording: bool = False) -> LayerBoard:
    """Open one registry firmware's SD card, before its first instruction.

    `hold_controls` holds the catalog's SD-boot combination, so the boot ROM
    starts from the card; without it the camera starts from its own internal
    flash with the card attached. `lens` names a FujiMod lens part file to
    mount; without it an interchangeable-lens body's mount is empty.
    `movie_recording` adds the shared movie inputs
    (`camera_builder.MOVIE_RECORDING_INPUTS`), as the X70 builder does.
    """
    import tempfile
    from pathlib import Path

    card = {'present': card_present}
    if files:
        card['files'] = {name: {'bytes': bytes(data)} for name, data in dict(files).items()}
    if card_layout is not None:
        card['layout'] = card_layout
    request = dict(boot='sd-card' if hold_controls else 'stock',
                   execution_policy='interactive', run_to_rec=False, boot_cache=False, sd_card=card)
    if camera_settings:
        request['settings'] = dict(camera_settings)
    if lens is not None:
        request['lens'] = str(Path(lens).resolve())
    if access_point is not None:
        request['access_point'] = dict(access_point)
    if phone is not None:
        request['phone'] = dict(phone)
    if movie_recording:
        from emulator.viewer.camera_builder import MOVIE_RECORDING_INPUTS
        request.update(MOVIE_RECORDING_INPUTS)
    with tempfile.TemporaryDirectory(prefix='layer-card-') as staging:
        if nand is not None:
            path = Path(staging) / 'nand.bin'
            path.write_bytes(bytes(nand))
            request['nand_image'] = str(path)
        return open_layer_camera(entry['id'], **request)

