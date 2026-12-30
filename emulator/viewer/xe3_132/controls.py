"""Build the shared XPP input driver's fixture from a checked X-E3 FFBOOT."""

from hashlib import sha256
from struct import iter_unpack

from emulator.viewer.xpp.inputs import XppAdcInputs
from tools.bringup.control_ids import Located, document
from tools.bringup.locators.control_inputs import records


SCANNER_ADDRESS = 0x00fe53c8
SCANNER_COUNT = 73
SCANNER_STRIDE = 32
SCANNER_SHA256 = "28007eba5caa06e8945cf82d90d89168b8765aaf7475b58e89bf1bdb33e9e81a"
TRANSLATION_ADDRESS = 0x00f1ccb8
TRANSLATION_STRIDE = 6
TRANSLATION_SHA256 = "53d07f6dfc8eec7e58302916178891527278671795657fd9e191c86628cf098d"
ADC_BUTTON_ROWS = {"menu_ok_button": 15, "disp_back_button": 16, "playback_button": 17}
GPIO_BUTTON_ROWS = {"quick_menu_button": 5, "fn1_button": 19}
STICK_ROWS = {"up": 6, "right": 7, "left": 9, "down": 11}


class FlatImage:
    def __init__(self, ffboot):
        self.ffboot = ffboot

    def read(self, address, size):
        if not 0 <= address <= address + size <= len(self.ffboot):
            raise ValueError(f"Stock control data at {address:#x} is outside FFBOOT")
        return self.ffboot[address:address + size]

    def checked(self, address, size, expected):
        data = self.read(address, size)
        if sha256(data).hexdigest() != expected:
            raise ValueError(f"Stock control data at {address:#x} differs from the verified payloads")
        return data


def wiring(ffboot):
    image = FlatImage(ffboot)
    image.checked(SCANNER_ADDRESS, SCANNER_COUNT * SCANNER_STRIDE, SCANNER_SHA256)
    rows = records(image, SCANNER_ADDRESS, SCANNER_COUNT, SCANNER_STRIDE)
    raw_translation = image.checked(TRANSLATION_ADDRESS, 168 * TRANSLATION_STRIDE, TRANSLATION_SHA256)
    events = {physical: event for physical, event, _ in iter_unpack("<HHH", raw_translation) if physical}
    signals_by_event = {}
    for row in rows:
        event = events.get(row["physical"])
        if row["kind"] == 1 and row["source"] in (1, 3) and event is not None:
            signals_by_event.setdefault(event, []).append(dict(
                kind="adc", channel=row["source"], scanner_record=dict(address=row["address"]),
                interval=dict(kind="configuration_u16", lower=row["lower"], upper=row["upper"])))
    connections = [dict(id=f"controls-adc-{channel}", kind="control",
                        signals=[dict(kind="adc", channel=channel)]) for channel in (1, 3)]
    for index in GPIO_BUTTON_ROWS.values():
        row = rows[index]
        if row["kind"] != 2 or (row["lower"], row["upper"]) != (1, 0):
            raise ValueError("Expected an active-low X-E3 GPIO button")
        port, pin = divmod(row["source"], 0x10000)
        event = events[row["physical"]]
        signal = dict(kind="gpio", port=port, pin=pin, active_level=False)
        connections.append(dict(id=f"controls-gpio-{port}-{pin}", kind="control", signals=[signal]))
        signals_by_event.setdefault(event, []).append(dict(**signal, scanner_record=dict(address=row["address"])))
    scanner = dict(base=SCANNER_ADDRESS, stride=SCANNER_STRIDE, count=SCANNER_COUNT, lookup=0x00c98d84,
                   sha256=SCANNER_SHA256)
    translation = dict(rows=events, address=TRANSLATION_ADDRESS, stride=TRANSLATION_STRIDE,
                       sha256=TRANSLATION_SHA256)
    located = Located("xe3-132", "X-Processor Pro", "arm32", [], None, rows, signals_by_event, {}, scanner,
                      translation=translation)

    def binding(index):
        return dict(kind="scanner_row", row=f"row-{index}")

    controls = {name: dict(behavior=dict(kind="button", press=binding(index)))
                for name, index in {**ADC_BUTTON_ROWS, **GPIO_BUTTON_ROWS}.items()}
    controls["focus_stick"] = dict(behavior=dict(kind="pad", directions={
        direction: binding(index) for direction, index in STICK_ROWS.items()}))
    physical = dict(body_id="xe3", controls=controls)
    ids = document(dict(id="xe3-132"), dict(connections=connections), physical, located)
    return physical, ids, connections


def driver(board, ffboot, adc, config_pointer):
    physical, ids, connections = wiring(ffboot)
    return XppAdcInputs(board, physical, ids, dict(kind="pointer", address=config_pointer),
                        board.session.adc_samples(adc), firmware_id="xe3-132", body_id="xe3",
                        connections=connections)
