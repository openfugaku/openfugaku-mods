"""Remote transports for emulated menu keys on GPIO pins or an XPP ADC ladder.

The keys a stock menu workflow presses (`remote_menu` key names and DISP_B, LEFT, RIGHT) are rows of
the firmware's key scanner. When the catalog's control IDs give each such row one GPIO contact, the
transport presses the key by driving that contact on the board, as the button does on the camera;
reads are passive board reads. No USB device is involved.

A row's contact comes from its electrical input (the body connection a claimed control's row is wired
to), taken from the firmware's control links when it publishes one for the row (a one-contact
`gpio_contacts` conjunction, as for the X-T3 dial presses) and from the control IDs otherwise. A row without one is resolved from its scanner witness when the witness is a direct GPIO compare
(input kind 2: the source is `port << 16 | bit` and the row reads pressed while the pin equals
`upper`); any other row has no contact and the transport refuses it.
"""
import json


class GpioKeyError(ValueError):
    pass


def key_contacts(firmware_id, names):
    """{debug key name: (port, pin, pressed level)} for `names`; refuses a name without one GPIO contact."""
    from tools import catalog_records
    directory, firmware = catalog_records.firmware_records()[firmware_id]
    path = directory / 'control-ids.generated.json'
    if not path.is_file():
        raise GpioKeyError(f'{firmware_id} publishes no control IDs')
    inputs = json.loads(path.read_text())['inputs']
    links = directory / 'control-links.json'
    if links.is_file():
        linked = {link['id']: link['electrical'] for link in json.loads(links.read_text())['inputs']
                  if 'electrical' in link}
        inputs = [{**row, 'electrical': linked.get(row['id'], row.get('electrical'))} for row in inputs]
    connections = {connection['id']: connection
                   for connection in catalog_records.body(firmware['body_id']).get('connections', [])}
    contacts = {}
    for name in names:
        rows = [row for row in inputs if row.get('debug_key') == name and row.get('scanner')]
        found = set()
        for row in rows:
            electrical = row.get('electrical') or {}
            if electrical.get('kind') == 'gpio_contacts':
                signals = [signal for signal in connections.get(electrical['connection_id'], {}).get('signals', [])
                           if signal['kind'] == 'gpio']
                if len(signals) == 1 and electrical['expected_levels'] == [signals[0]['active_level']]:
                    found.add((signals[0]['port'], signals[0]['pin'], signals[0]['active_level']))
                continue
            if electrical.get('kind') == 'gpio':
                signals = [signal for signal in connections.get(electrical['connection_id'], {}).get('signals', [])
                           if signal['kind'] == 'gpio']
                if len(signals) == 1 and signals[0]['active_level'] == electrical['expected_level']:
                    found.add((signals[0]['port'], signals[0]['pin'], signals[0]['active_level']))
                continue
            witness = row['scanner']['witness']
            if witness['input_kind'] == 'kind_2' and witness['upper'] in (0, 1):
                found.add((witness['source'] >> 16, witness['source'] & 0xFFFF, bool(witness['upper'])))
        if len(found) != 1:
            raise GpioKeyError(f'{firmware_id} key {name} has {len(found)} GPIO contacts')
        contacts[name] = found.pop()
    return contacts


def xpp_key_controls(selection, names):
    """Resolve each requested key to one calibrated physical control or pad member."""
    rows = selection['control_ids']['inputs']
    controls = {}
    for name in names:
        matches = [row for row in rows if row.get('debug_key') == name and row.get('scanner')]
        if (len(matches) != 1 or matches[0]['target']['kind'] != 'control'
                or matches[0]['scanner']['witness']['input_kind'] != 'kind_1'
                or (matches[0].get('electrical') or {}).get('kind') != 'adc'):
            raise GpioKeyError(f'Key {name} needs one calibrated ADC control')
        controls[name] = matches[0]['target']['control_id']
    return controls


def xpp_inputs(board, selection, cfgdata_location):
    from emulator.viewer.xpp.inputs import XppAdcInputs
    body = selection['body']
    ids = selection['control_ids']
    return XppAdcInputs(board, selection['physical_controls'], ids, cfgdata_location,
                        board.native.adc_samples('adc'), firmware_id=selection['firmware']['id'],
                        body_id=body['id'], connections=body['connections'])


class _BoardKeyTransport:
    """Passive board reads and the guest clock."""

    def __init__(self, board, contacts, *, advance, ticks_per_second):
        self.board, self.contacts, self.advance = board, contacts, advance
        self.ticks_per_second = ticks_per_second

    async def read(self, address, size):
        return bytes(self.board.read_memory(address, size))

    async def sleep(self, seconds):
        self.advance(seconds)

    def monotonic(self):
        return self.board.virtual_ticks / self.ticks_per_second


class GpioKeyTransport(_BoardKeyTransport):
    async def key(self, name, pressed):
        if name not in self.contacts:
            raise GpioKeyError(f'Key {name} has no GPIO contact')
        port, pin, active = self.contacts[name]
        self.board.set_gpio_input(port, pin, active if pressed else not active)


class XppAdcKeyTransport(_BoardKeyTransport):
    """Use the camera's live calibration and restore the channel on release."""

    def __init__(self, board, contacts, inputs, *, advance, ticks_per_second):
        super().__init__(board, contacts, advance=advance, ticks_per_second=ticks_per_second)
        self.inputs = inputs
        self.held = None

    async def read(self, address, size):
        # Remote requests the firmware's uncached alias. Translate it through
        # core 0's live page tables, just as the stock firmware does.
        return bytes(self.board.read_memory(address, size, 0))

    async def key(self, name, pressed):
        if name not in self.contacts:
            raise GpioKeyError(f'Key {name} has no ADC control')
        if pressed:
            event = self.inputs.press(self.contacts[name])
            self.held = name
        else:
            if name != self.held:
                raise GpioKeyError(f'Key {name} is not held')
            event = self.inputs.release()
            self.held = None
        self.board._external_inputs.append(dict(kind='adc', channel=event['channel'],
            sample=event['sample' if pressed else 'previous'], tick=self.board.virtual_ticks,
            instructions=self.board.instructions))
