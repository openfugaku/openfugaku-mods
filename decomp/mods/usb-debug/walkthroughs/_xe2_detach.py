"""Passive cable-edge receipts from existing native device inspection APIs.

PHY registers/write events: UsbController::save / UsbStartup. Endpoint event
register pairs are the three pairs consumed by Endpoint::signal; no event-bit
meaning is assigned here. No stock charge-cache address has been admitted.
"""
from tools.walkthroughs.card_json import card_json
from hashlib import sha256
from contextlib import contextmanager
from ._xe2_persistence import FIRMWARE_SHA256


def _bounded(value, depth=0):
    if depth >= 5:
        return '<depth bound>'
    if isinstance(value, dict):
        result = {str(k): _bounded(v, depth + 1) for k, v in list(value.items())[:32]}
        if len(value) > 32:
            result['_omitted_items'] = len(value) - 32
        return result
    if isinstance(value, (list, tuple)):
        result = [_bounded(v, depth + 1) for v in value[:32]]
        return result + ([dict(omitted_items=len(value) - 32)] if len(value) > 32 else [])
    if isinstance(value, str):
        return value[:240]
    if value is None or isinstance(value, (bool, int, float)):
        return value
    return str(value)[:240]


class Receipt:
    def __init__(self, camera, guide):
        self.camera = camera
        self.stock = None
        self.record = dict(firmware_sha256=FIRMWARE_SHA256, passive=True, snapshots=[],
            limits='Device-owned state only; raw endpoint event/mask pairs are uninterpreted. '
                   'Saved PHY registers exclude the cable-dependent read overlay. '
                   'No stock charging-cache fields, firmware writes, execution or acceptance changes.')
        guide.report.setdefault('usb_detach_diagnostics', []).append(self.record)

    def snapshot(self, role, error=None):
        # Observation must never replace the original detach error, even if an
        # inspection API or a device state becomes unavailable.
        row = dict(role=role, observations={}, errors={})
        self.record['snapshots'].append(row)
        def observe(name, read):
            try:
                row['observations'][name] = read()
            except Exception as failure:
                row['errors'][name] = type(failure).__name__ + ': ' + str(failure)[:160]
        board, camera = self.camera.board, self.camera
        if error is not None:
            row['failure'] = dict(type=type(error).__name__, message=str(error)[:240])
        observe('instructions', lambda: board.instructions)
        observe('virtual_ticks', lambda: board.virtual_ticks)
        observe('power_input', lambda: [dict(usb_connected=d.usb_connected)
            for d in board.devices if type(d).__name__ == 'PowerInputs'][:2])
        observe('ui', lambda: _bounded(camera.session.sample(False)['ui']))
        observe('system_mode', lambda: camera.word(camera.catalog.data['observation']['system_mode']))
        observe('usb_controller', self.controller)
        observe('endpoint', self.endpoint)
        observe('irq', lambda: [_bounded(row) for row in self.devices('exr2-interrupt-controller')[:2]])
        observe('secondary_bus', self.secondary)
        observe('execution_boundary', lambda: _bounded(board.execution_boundary()))
        observe('board_failure', lambda: _bounded(board.failure))
        if self.stock is not None:
            observe('stock', self.stock.fields)

    def devices(self, kind):
        return card_json(self.camera.board.native.device_states(kind))

    def controller(self):
        rows = []
        for device in self.devices('usb-controller')[:2]:
            startup = device.get('startup', {})
            rows.append(dict(cable=device.get('cable'), startup=_bounded({k:v for k,v in startup.items() if k != 'writes'}),
                write_events_tail=_bounded(startup.get('writes', [])[-8:]),
                write_events_total=len(startup.get('writes', []))))
        return rows

    def endpoint(self):
        from fujimod.emulator.usb import EndpointPort
        status = EndpointPort(self.camera.board.native, 'usb').status()
        endpoint = status['endpoint']
        registers = endpoint['registers']
        nonzero = [(hex(i * 4), value) for i, value in enumerate(registers) if value]
        return dict(connected=status['connected'], registers_nonzero=dict(nonzero[:128]),
            omitted_nonzero_registers=max(0, len(nonzero) - 128), register_words=len(registers),
            event_mask_pairs=[dict(event_offset=hex(e), event=registers[e // 4],
                mask_offset=hex(m), mask=registers[m // 4]) for e,m in [(0x2c,0x40),(0x30,0x44),(0x34,0x48)]],
            transport=_bounded({k:v for k,v in endpoint.items() if k != 'registers'}))

    def secondary(self):
        result = []
        for device in self.devices('i2c-controller')[:8]:
            engine = device.get('engine', {})
            if engine.get('channel') != 'Secondary':
                continue
            parts = engine.get('parts', {})
            result.append(_bounded(dict(cable=device.get('cable'), due=device.get('due'),
                engine={k:engine.get(k) for k in ('channel','profile','busy','regs','pending','post_irq')},
                parts={k:parts.get(k) for k in ('secondary_usb_connected','target_registers','pwic_registers')})))
        return result

# Current combined-index whole-body pins, not legacy ledger ranges.
STOCK_BODIES = {18897600: ([[18897600, 18898028]], '1f67edad0109c2e062a0d7a6518ffb9b21682de534401f20fb4d2d843d082b37'), 18897564: ([[18897564, 18897600]], 'ede621849a04d904f48af70b388c276957523d075fda7109cbbcfb50f84aacb7'), 10318904: ([[10318904, 10318932]], 'd40f5b80e47dbda1d304bdf29cf0784065be4c8ad539b8044c553be1a1fa3d6b'), 17565276: ([[17565276, 17568288]], '69da831ac12b9efba3ede3e63c5836def31b1eef687a3268caf31ee7f2774134'), 17582296: ([[17582296, 17582460]], '8ad11162e7453b572927b194669add60f41ac911ffb12892d1de964fade8aae0'), 17584360: ([[17584360, 17584676]], '475b9b4bcac88f3a7594ef9ce3366f0191f249641aeed397c66dbf828b01e6ec'), 18899336: ([[18899336, 18899412]], '21ede40cfa2723abfe9682a10d08ca078ffd30eb15016a6447ac2656422b4b8c'), 18887940: ([[18887940, 18888160]], '8e6d428045fe225b8d02aca961fa709aee682f01cbd6a2828132d45f02810dc3'), 17580476: ([[17580476, 17580668]], 'd9b5d70f8112234b9c2a0e503ef6fb7bd6ebda66ed277e1cff6941244d54b4d0'), 18889672: ([[18889672, 18890356]], '16b66a1faa64ff83bb7d0f12162d28b04dfafeb7cdb9a9cda212751d6d1e69f8'), 17594492: ([[17594492, 17594568]], '3b8963067925cc9156a921c7ac6af4b564882b989cb517c0f13f06350a7297fd')}
STOCK_PROBES = {18897600: ('status_change', 3912058880), 18897564: ('post_notification_8f', 3912058880), 10318904: ('dispatch_notification_8f', 3912058880), 17565700: ('irq14_branch', 3889067807), 17582296: ('update_completion', 3912058880), 17584360: ('poll_connection', 3912058928), 17584480: ('poll_changed_completion', 3959422428), 18899336: ('completion1714', 3912058880)}
STOCK_FIELDS = {'completion_handle': (23428872, 4), 'service_pending': (23428876, 4), 'connection_ticks': (23428888, 4), 'close_ticks': (23428892, 4), 'request_handle': (23428920, 4), 'completion_callback': (23428956, 4), 'phase': (23429112, 4), 'scan_table_phase': (25088072, 2), 'usb_machine1_state': (23422526, 2), 'usb_event_payload_pointer': (25123996, 4), 'usb_connected_cache': (25124460, 1), 'notification_callback': (12083992, 4), 'usb_machine1_operation': (24890766, 2)}


class StockTrace:
    def __init__(self, camera, record):
        self.camera = camera
        self.record = dict(source_validated=False, observer_installed=False, counts={}, events=[], errors=[],
            body_pins={hex(a): dict(ranges=r, sha256=h) for a,(r,h) in STOCK_BODIES.items()},
            field_layout={k: dict(address=hex(a), bytes=n) for k,(a,n) in STOCK_FIELDS.items()},
            limits='Native PC-filtered passive probes, no instruction stepping. First four hits per role only; counts retain all hits. No silicon trigger/timing claim.')
        record['stock_trace'] = self.record

    def error(self, error):
        if len(self.record['errors']) < 8:
            self.record['errors'].append(type(error).__name__ + ': ' + str(error)[:160])

    def verify(self):
        from tools.bringup.locators.firmware_image import FirmwareImage
        image = FirmwareImage('xe2-411')
        for address, (ranges, digest) in STOCK_BODIES.items():
            if (tuple(image.function_ranges(address)) != tuple(tuple(r) for r in ranges)
                    or sha256(b''.join(image.read(a,b-a) for a,b in ranges)).hexdigest() != digest):
                raise ValueError('X-E2 detach diagnostic indexed body pin differs')
        for address, (_, word) in STOCK_PROBES.items():
            if int.from_bytes(image.read(address,4), 'little') != word:
                raise ValueError('X-E2 detach diagnostic probe instruction differs')
        self.record['source_validated'] = True

    def fields(self):
        board = self.camera.board
        result = {name: int.from_bytes(board.read_memory(a,n,0), 'little')
                  for name,(a,n) in STOCK_FIELDS.items()}
        pointer = result['usb_event_payload_pointer']
        if pointer and (pointer & 0x3fffffff) + 8 <= 0x20000000:
            result['usb_event_payload_words'] = [int.from_bytes(board.read_memory(pointer+i*4,4,0),'little') for i in range(2)]
        return result

    def hit(self, board, cpu, core, address):
        from fujimod.emulator import registers
        role, word = STOCK_PROBES[address]
        try:
            if int.from_bytes(board.read_memory(address,4,core),'little') != word:
                raise ValueError('Running detach probe instruction differs')
            args = [cpu.reg_read(registers.R0), cpu.reg_read(registers.R1)]
            if role == 'post_notification_8f' and args[0] != 0x8f:
                return
            if role == 'dispatch_notification_8f':
                if not args[0] or (args[0] & 0x3fffffff) + 8 > 0x20000000:
                    return
                if int.from_bytes(board.read_memory(args[0],4,core),'little') != 0x8f:
                    return
            counts = self.record['counts']
            counts[role] = counts.get(role,0) + 1
            if counts[role] <= 4 and len(self.record['events']) < 32:
                self.record['events'].append(dict(role=role, core=core, pc=hex(address),
                    instructions=board.instructions, virtual_ticks=board.virtual_ticks,
                    r0_r1=args, stock=self.fields()))
        except Exception as error:
            self.error(error)

    @contextmanager
    def live(self):
        camera, board = self.camera, self.camera.board
        if getattr(board, 'instruction_observer', None) != getattr(camera, '_breakpoint', None) or not hasattr(camera, '_probes'):
            self.error(RuntimeError('Foreign or unavailable observer; stock counters unavailable'))
            yield
            return
        probes, callbacks = camera._probes, {}
        for address in STOCK_PROBES:
            callback = lambda cpu, address=address: self.hit(board, cpu,
                next(i for i, view in enumerate(board.cpus) if view is cpu), address)
            callbacks[address] = callback
            probes.setdefault(address,[]).append(callback)
        try:
            try:
                for core in (0,1):
                    board.native.instruction_points(core,sorted(probes))
                self.record['observer_installed'] = True
            except Exception as error:
                self.error(error)
            yield
        finally:
            for address,callback in callbacks.items():
                if callback in probes.get(address,[]):
                    probes[address].remove(callback)
                    if not probes[address]:
                        probes.pop(address)
            if camera.board is board and board.instruction_observer == camera._breakpoint:
                try:
                    for core in (0,1):
                        board.native.instruction_points(core,sorted(probes))
                except Exception as error:
                    self.error(error)


@contextmanager
def detach_trace(camera, guide):
    if (camera.catalog.firmware_id != 'xe2-411'
            or camera.document.get('firmware_sha256') != FIRMWARE_SHA256):
        yield lambda *args, **kwargs: None
        return
    receipt = Receipt(camera, guide)
    def snapshot(*args, **kwargs):
        try:
            receipt.snapshot(*args, **kwargs)
        except Exception as error:
            # Preserve detach even if an unexpected diagnostic-shape error occurs.
            receipt.record.setdefault('diagnostic_errors', []).append(type(error).__name__ + ': ' + str(error)[:160])
    stock = StockTrace(camera, receipt.record)
    try:
        stock.verify()
    except Exception as error:
        stock.error(error)
        yield snapshot
        return
    receipt.stock = stock
    with stock.live():
        yield snapshot
