"""Exact stock X-E3 application boot and camera actions."""

from contextlib import contextmanager
from dataclasses import dataclass, replace
from hashlib import sha256
import json

from .controls import driver as stock_control_driver
from .startup import CONFIG_POINTER, FIRMWARE, SETUP_BUTTONS, UI_MODE


BODY_VERSION = b"\x01\x82"
LENS_LIST = 0x3820000
STILL_CALIBRATION_OFFSETS = {0x3323a4c: 0x1a3a4c, 0x334c000: 0x1cc000}
COLOR_BARS = ((1, 1, 1), (1, 1, 0), (0, 1, 1), (0, 1, 0),
              (1, 0, 1), (1, 0, 0), (0, 0, 1), (0, 0, 0))
SETUP_CAPTURE = "osd-layers-over-black"
REC_CAPTURE = "osd-layers-over-video"
IMAGE_QUALITY_MENU = 0x00ed273c
MENU_STATE = 0x011b1940
MENU_ACTIVE = 0x011b21c8
IMAGE_QUALITY_ROWS = (
    "37713e1b95a5985b89d40aace78dad5649e6d3dc8c9074c37d245c851a15069b",
    "6a23bd0d03ac90f88a397e5f396e69c1d79001b160e46e04dc57e04d0af694e1",
)


@dataclass
class StockBoot:
    board: object
    adc: str
    config_pointer: int
    setup: dict
    rec: dict
    still_calibration: tuple
    register_bases: tuple[int, ...]
    rom_handoff: dict | None = None


def flash_for_stills(profile, storage, calibration):
    from tools.emulator.prepare.armv7a import lens_registration

    records = dict(lens_registration(profile))
    if set(records) != {0x3320000, 0x3330000, LENS_LIST}:
        raise ValueError("The X-T20 lens fixture has different flash regions")
    registration = bytearray(records[LENS_LIST])
    if registration[4:8] != b"\xf9\x23\xc1\xab" or registration[2] != 1:
        raise ValueError("The X-T20 lens fixture must contain one registered lens")
    # The eight-byte list header precedes the entry's body version at +0x48.
    registration[0x50:0x52] = BODY_VERSION
    records[LENS_LIST] = registration
    records.update(calibration)

    flash = bytearray(storage)
    for offset, record in sorted(records.items()):
        if offset < len(flash):
            raise ValueError("A virtual still fixture record overlaps the selected stock flash image")
        flash.extend(b"\xff" * (offset - len(flash)))
        flash.extend(record)
    return bytes(flash)


def verify_color_bars(image):
    """Verify the declared XPP scene in a camera-written JPEG."""
    picture = image.convert("RGB")
    width, height = picture.size
    bars = [picture.getpixel((width * (2 * i + 1) // 16, height // 10)) for i in range(8)]
    observed = tuple(tuple(int(channel > 127) for channel in pixel) for pixel in bars)
    if observed != COLOR_BARS:
        raise ValueError(f"The stock X-E3 JPEG did not render its declared color bars: {bars}")
    levels = [picture.getpixel((width * i // 4, height * 7 // 10)) for i in (1, 2, 3)]
    if not (levels[0][1] < levels[1][1] < levels[2][1]) or any(max(p) - min(p) >= 12 for p in levels):
        raise ValueError(f"The stock X-E3 JPEG did not render its neutral ramp: {levels}")
    return dict(bars=bars, gray_ramp=levels)


def run(board, instructions):
    before = board.instructions
    board.run(instructions)
    if board.failure or board.instructions <= before:
        raise RuntimeError(f"Strict execution stopped at {board.instructions}: {board.failure}")


def wait_for_lcd(board, mode, capture, *, budget, step, required=1, accepts=None,
                 overlays=True, after_sequence=None, accepts_pixels=None):
    end = board.instructions + budget
    consecutive = 0
    while board.instructions < end:
        run(board, min(step, end - board.instructions))
        frames = {frame[0]: frame for frame in board.native.take_frames()}
        frame = frames.get(0)
        status = json.loads(board.native.state())["outputs"].get("0", {})
        active = (frame is not None and tuple(frame[2:4]) == (720, 480)
                  and status.get("active") is True and status.get("sequence") == frame[1]
                  and (capture is None or status.get("capture") == capture)
                  and (overlays is None or (status.get("layers", 0) > 0) == overlays)
                  and (after_sequence is None or frame[1] > after_sequence)
                  and board.read_memory(UI_MODE, 1)[0] == mode)
        if active:
            pixels = bytes(frame[4])
            if mode == 4:
                active = any(any(pixels[channel::4]) for channel in range(3))
            else:
                active = any(pixels[channel::4].count(pixels[channel]) != 720 * 480
                             for channel in range(3))
        if active and accepts is not None:
            active = accepts(sha256(pixels).hexdigest())
        if active and accepts_pixels is not None:
            active = accepts_pixels(pixels)
        consecutive = consecutive + 1 if active else 0
        if consecutive == required:
            return (dict(mode=mode, instructions=board.instructions, tick=status["tick"],
                         sha256=sha256(pixels).hexdigest()), frame)
    raise TimeoutError(f"No active {capture} LCD frame in mode {mode} by {end} instructions")


def complete_setup(board, adc, config):
    released = board.session.adc_samples(adc)[3]
    for offsets in SETUP_BUTTONS:
        limits = [int.from_bytes(board.read_memory(config + offset, 2), "little") for offset in offsets]
        if not 0 <= min(limits) < max(limits) <= 1023:
            raise ValueError(f"Invalid setup ADC band {limits}")
        board.native.xpp_adc_input(adc, 3, sum(limits) // 2)
        run(board, 4_000_000)
        board.native.xpp_adc_input(adc, 3, released)
        run(board, 24_000_000)


def adc_midpoint(board, config, lower, upper):
    limits = [int.from_bytes(board.read_memory(config + offset, 2), "little")
              for offset in (lower, upper)]
    if not 0 <= limits[0] <= limits[1] <= 1023:
        raise ValueError(f"Invalid stock ADC band at {lower:#x}/{upper:#x}: {limits}")
    return sum(limits) // 2


def press(board, inputs, control, instructions, direction=None):
    receipt = inputs.press(control, direction=direction)
    try:
        run(board, instructions)
    finally:
        inputs.release()
    return receipt


def press_until_lcd(board, inputs, control, direction, accepts=None, *, accepts_pixels=None):
    """Measure from a physical input to the first matching LCD scanout."""
    board.native.take_frames()
    start_tick = board.virtual_ticks
    start_instructions = board.instructions
    hold = 15_000_000 if direction else 24_000_000
    key = inputs.press(control, direction=direction)
    frame = None
    try:
        frame, _ = wait_for_lcd(board, 3, REC_CAPTURE, budget=hold, step=320_000,
                                accepts=accepts, accepts_pixels=accepts_pixels)
    except TimeoutError:
        pass  # The stock menu may publish after the key is released.
    finally:
        try:
            remaining = start_instructions + hold - board.instructions
            if frame is not None and remaining > 0:
                run(board, remaining)
        finally:
            inputs.release()
    if frame is None:
        frame, _ = wait_for_lcd(board, 3, REC_CAPTURE, budget=600_000_000 - hold,
                                step=320_000, accepts=accepts, accepts_pixels=accepts_pixels)
    assert frame["tick"] >= start_tick
    return key, dict(frame, input_tick=start_tick, key_to_lcd_ticks=frame["tick"] - start_tick)


def check_stock_menu(board, inputs, *, measure_latency=False):
    def state():
        descriptor = int.from_bytes(board.read_memory(MENU_STATE, 4), "little")
        cursor = int.from_bytes(board.read_memory(MENU_STATE + 8, 4), "little")
        return descriptor, cursor, board.read_memory(MENU_ACTIVE, 1)[0]

    checkpoints = {}
    for label, control, direction, row in (
        ("open", "menu_ok_button", None, 0),
        ("down", "focus_stick", "down", 1),
        ("up", "focus_stick", "up", 0),
        ("back", "disp_back_button", None, None),
    ):
        def settled(lcd_sha256):
            menu, cursor, active = state()
            if row is None:
                return active == 0 and lcd_sha256 not in IMAGE_QUALITY_ROWS
            return ((menu, cursor, active) == (IMAGE_QUALITY_MENU, row, 1)
                    and lcd_sha256 == IMAGE_QUALITY_ROWS[row])

        try:
            if measure_latency:
                key, frame = press_until_lcd(board, inputs, control, direction, settled)
                run(board, 15_000_000)  # Let the physical release settle before the next key.
            else:
                key = press(board, inputs, control, 15_000_000 if direction else 24_000_000, direction)
                frame, _ = wait_for_lcd(board, 3, REC_CAPTURE, budget=600_000_000, step=6_000_000,
                                        accepts=settled)
        except TimeoutError as error:
            raise RuntimeError(f"Stock menu {label} did not settle at state {state()}") from error
        menu, cursor, active = state()
        checkpoints[label] = dict(frame, descriptor=menu, cursor=cursor, active=bool(active),
                                  scanner_index=key["scanner_index"], event=key["event"])
    return checkpoints


def capture_photo(board, *, on_shutter=None, budget=400_000_000, scene_check=verify_color_bars):
    from io import BytesIO
    from PIL import Image

    from tools.emulator.prepare.card import CardFiles
    from tools.walkthroughs.photos import PhotoInventory

    board.native_storage_nodes = {"sd-host": "sd"}
    inventory = PhotoInventory(board)
    known = set(inventory.poll(strict=True))
    medium = CardFiles.for_board(board)
    previous_revision = medium.state()["revision"]
    if on_shutter is not None:
        on_shutter(True)
    board.native.xpp_gpio_input("gpio", 0, 0, False)
    try:
        run(board, 20_000_000)
        board.native.xpp_gpio_input("gpio", 0, 1, False)
        for elapsed in range(0, budget, 8_000_000):
            run(board, min(8_000_000, budget - elapsed))
            photos = {path: metadata for path, metadata in inventory.poll().items()
                      if path not in known}
            if photos:
                break
        else:
            raise RuntimeError("The stock shutter press produced no new photo on the SD card")
    finally:
        board.native.xpp_gpio_input("gpio", 0, 1, True)
        board.native.xpp_gpio_input("gpio", 0, 0, True)
        if on_shutter is not None:
            on_shutter(False)
    if len(photos) != 1:
        raise ValueError(f"The single-shot fixture produced {len(photos)} files")
    path, metadata = next(iter(photos.items()))
    if not path.endswith(".JPG") or metadata["dimensions"] != (6000, 4000):
        raise ValueError(f"Unexpected stock picture format or dimensions for {path}")
    if medium.state()["revision"] <= previous_revision:
        raise ValueError("The stock shot did not advance the SD card revision")
    payload = inventory.store.get(path).payload
    with Image.open(BytesIO(payload)) as image:
        # The X-E3 stores its 320×240 preview in the FPXR APP2 stream for object 2.
        segment, = (data for marker, data in image.applist
                    if marker == "APP2" and data.startswith(b"FPXR\0\0\x02\0\x02"))
        # The preview stream follows the 60-byte FPXR header and NUL padding follows EOI.
        preview = segment[60:].rstrip(b"\0")
        image.draft("RGB", (750, 500))
        scene = scene_check(image)
    offset = payload.find(preview)
    if offset <= 0 or not preview.endswith(b"\xff\xd9"):
        raise ValueError("The stock X-E3 JPEG did not contain a complete FPXR preview")
    with Image.open(BytesIO(preview)) as image:
        if image.size != (320, 240):
            raise ValueError("The stock X-E3 FPXR preview was not 320 × 240")
        preview_scene = scene_check(image)
    receipt = dict(path=path, bytes=metadata["bytes"], width=metadata["width"], height=metadata["height"],
                   sha256=sha256(payload).hexdigest(), instructions=board.instructions, scene=scene,
                   preview=dict(offset=offset, bytes=len(preview), width=320, height=240,
                                sha256=sha256(preview).hexdigest(), scene=preview_scene))
    return receipt, payload


def wait_for_live_view_after_photo(board):
    buffers = set()
    board.native.take_frames()
    for _ in range(48):
        run(board, 8_000_000)
        frame = next((frame for frame in board.native.take_frames() if frame[0] == 0), None)
        if frame is None or board.read_memory(UI_MODE, 1)[0] != 3:
            continue
        words = dict(json.loads(board.native.device_states("xpp-display-output"))[0]["words"])
        if words.get(0, 0) & 5 == 5 and words.get(0x30):
            buffers.add(words[0x30])
            if len(buffers) == 3:
                return dict(instructions=board.instructions, video_buffers=sorted(buffers))
    raise RuntimeError("The LCD did not resume rotating live-view buffers after the shot")


def playback_jpeg(board, decoder, saved):
    words = {int(key): value for key, value in decoder["words"].items()}
    stream = bytes(board.read_memory(words[0x10c], words[0x110]))
    # The X-E3 transfers the JPEG through EOI followed by zero padding.
    jpeg = stream.rstrip(b"\0")
    offset = saved.find(jpeg)
    if offset < 0 or not jpeg.startswith(b"\xff\xd8") or not jpeg.endswith(b"\xff\xd9"):
        return None
    return jpeg, offset, len(stream)


def play_photo(board, inputs, saved, *, on_play=None, scene_check=verify_color_bars):
    from io import BytesIO
    from PIL import Image

    decoder_name = "xpp-jpeg-decoder"
    initial_runs = json.loads(board.native.device_states(decoder_name))[0]["runs"]
    if on_play is not None:
        on_play(True)
    try:
        key = press(board, inputs, "playback_button", 24_000_000)
    finally:
        if on_play is not None:
            on_play(False)
    board.native.take_frames()
    for _ in range(96):
        run(board, 8_000_000)
        frame = next((f for f in board.native.take_frames() if f[0] == 0), None)
        if board.read_memory(UI_MODE, 1)[0] != 4 or frame is None:
            continue
        status = json.loads(board.native.state())["outputs"].get("0", {})
        if (not status.get("active") or status.get("capture") != REC_CAPTURE
                or status.get("sequence") != frame[1]):
            continue
        decoder = json.loads(board.native.device_states(decoder_name))[0]
        if decoder["runs"] <= initial_runs or decoder["status"] != 0:
            continue
        source = playback_jpeg(board, decoder, saved)
        if source is None:
            continue
        jpeg, offset, dma_bytes = source
        with Image.open(BytesIO(jpeg)) as decoded:
            width, height = decoded.size
            decoded.draft("RGB", (750, 500))
            scene = scene_check(decoded)
        return dict(instructions=board.instructions, mode=4, tick=status["tick"],
                    source="embedded" if offset else "primary",
                    width=width, height=height, jpeg_offset=offset, jpeg_bytes=len(jpeg),
                    dma_bytes=dma_bytes, sha256=sha256(jpeg).hexdigest(),
                    scene=scene, lcd_sha256=sha256(frame[4]).hexdigest(), scanner_index=key["scanner_index"],
                    event=key["event"])
    raise RuntimeError("PLAY did not decode a JPEG from the camera-written file")


def _run_rom_handoff(board, ffboot):
    reset = int.from_bytes(ffboot[0x20:0x24], 'little')
    board.session.input_level('sd-strap', True)
    board.native.instruction_points(0, [0, reset])
    handoff = None
    while board.instructions < 90_000_000:
        run(board, 1_000_000)
        event = board.native.instruction_event()
        if event is None:
            continue
        if event == (0, 0) and handoff is None:
            if board.read_memory(0, len(ffboot)) != ffboot:
                raise ValueError('The ROM loaded different startup bytes from SD')
            handoff = dict(rom_handoff=board.instructions, rom_handoff_tick=board.virtual_ticks,
                           loaded_sha256=sha256(ffboot).hexdigest())
            board.native.instruction_resume(0, 0)
            continue
        if event == (0, reset) and handoff is not None:
            if board.instructions != handoff['rom_handoff'] + 1:
                raise ValueError('The ROM-to-firmware reset-vector transition differs from the fixture')
            handoff.update(reset_vector=reset, reset_instruction=board.instructions,
                           reset_tick=board.virtual_ticks)
            board.native.instruction_resume(0, reset)
            board.native.instruction_points(0, [])
            return handoff
        raise RuntimeError(f'Unexpected X-E3 ROM handoff event {event}')
    raise RuntimeError('X-E3 mask ROM did not reach the SD firmware reset vector')


@contextmanager
def open_stock_board(selector, ffsys, ffboot, storage, *, donor, neutral_focus_stick,
                     card_files=None, before_start=None, mask_rom=None, sensor_image=None):
    from fujimod.emulator import make_board
    from tools.emulator.prepare.armv7a import flash_calibration
    from tools.emulator.prepare.xpp import card_definition, card_quantum

    calibration = dict(flash_calibration(donor))
    if calibration.keys() != STILL_CALIBRATION_OFFSETS.keys():
        raise ValueError("The X-T20 still fixture has different synthetic calibration records")
    profile = replace(donor, flash_storage=flash_for_stills(donor, storage, calibration))
    files = dict(card_files or {})
    if {name.casefold() for name in files} & {"ffsys.bin", "ffboot.bin"}:
        raise ValueError("Walkthrough media cannot overwrite checked X-E3 startup files")
    files.update({"ffsys.bin": ffsys, "ffboot.bin": ffboot})
    definition, assets, _ = card_definition(
        profile, ffboot, card_files=files, quantum=card_quantum(FIRMWARE), mask_rom=mask_rom,
        sensor_image=sensor_image)
    nodes = {node["name"]: node for node in definition.devices["nodes"]}
    # The X-E3's rear dial drives the GPIO pair named front in the X-T20 profile.
    front, rear = "controls-encoder-front", "controls-encoder-rear"
    nodes[front]["name"], nodes[rear]["name"] = rear, front
    serial = {node["name"]: node["model"]["peer"] for node in definition.devices["nodes"]
              if node["model"]["kind"] == "serial-port"}
    if serial["serial2"]["kind"] != "registers" or serial["serial4"]["kind"] != "frames":
        raise ValueError("The donor graph does not declare the expected serial peers")
    serial["serial2"]["frames"] = serial["serial4"]["registers"]
    serial["serial4"].clear()
    serial["serial4"]["kind"] = "none"
    adc = next(node["name"] for node in definition.devices["nodes"] if node["model"]["kind"] == "adc")

    with make_board(definition, assets) as board:
        board.set_execution_policy("exact")
        board.native_storage_nodes = {"sd-host": "sd"}
        if before_start is not None:
            before_start(board)
        rom_handoff = _run_rom_handoff(board, ffboot) if mask_rom is not None else None
        # Card present, manual focus, manual exposure, and released Q and Fn1 buttons.
        for bank, pin, high in ((13, 2, True), (3, 13, True), (3, 14, False), (0, 15, False),
                               (13, 9, True), (0, 14, True)):
            board.native.xpp_gpio_input("gpio", bank, pin, high)
        setup, _ = wait_for_lcd(board, 5, SETUP_CAPTURE, budget=360_000_000, step=2_000_000)
        config_pointer = CONFIG_POINTER[selector]
        config = int.from_bytes(board.read_memory(config_pointer, 4), "little")
        if neutral_focus_stick:
            focus_idle = adc_midpoint(board, config, 0x11a02, 0x11a00)
            board.native.xpp_adc_input(adc, 1, focus_idle)
            board.native.xpp_gpio_input("gpio", 13, 7, True)
        complete_setup(board, adc, config)
        rec, _ = wait_for_lcd(board, 3, REC_CAPTURE, budget=368_000_000, step=4_000_000, required=3)
        correction = bytes(board.read_memory(config + 0x1a0000, 10))
        if (bytes(board.read_memory(config + 0x204, 2)) != BODY_VERSION
                or correction[:8] != b"FLSNW039" or correction[9] != 0):
            raise ValueError("Firmware did not load the registered virtual lens correction")
        loaded = []
        for flash, offset in sorted(STILL_CALIBRATION_OFFSETS.items()):
            expected = calibration[flash]
            if bytes(board.read_memory(config + offset, len(expected))) != expected:
                raise ValueError(f"Firmware did not load the synthetic calibration at config +{offset:#x}")
            loaded.append(dict(flash=flash, config_offset=offset, bytes=len(expected),
                               sha256=sha256(expected).hexdigest()))
        # Device state indices follow the active board. A dedicated peripheral
        # can replace a register block in a recording build.
        register_bases = tuple(node["model"]["base"] for node in definition.devices["nodes"]
                               if node["model"]["kind"] == "register-block")
        yield StockBoot(board, adc, config_pointer, setup, rec, tuple(loaded), register_bases, rom_handoff)


def replay(selector, ffsys, ffboot, storage, *, through_menu, through_playback):
    from emulator.boards.boot_profile import resolve_boot

    with open_stock_board(selector, ffsys, ffboot, storage, donor=resolve_boot("xt20-211"),
                          neutral_focus_stick=through_menu) as boot:
        board = boot.board
        result = dict(setup=boot.setup, rec=boot.rec, lens="FLSNW039", still_calibration=boot.still_calibration)
        if through_menu or through_playback:
            inputs = stock_control_driver(board, ffboot, boot.adc, boot.config_pointer)
        if through_menu:
            result["menu"] = check_stock_menu(board, inputs)
        photo, payload = capture_photo(board)
        result.update(photo=photo, rec_after_photo=wait_for_live_view_after_photo(board))
        if through_playback:
            result["playback"] = play_photo(board, inputs, payload)
        return result


def main():
    import argparse
    from pathlib import Path

    from emulator.boards.boot_profile import resolve_boot
    from tools import firmware_registry as registry
    from .startup import read_startup

    parser = argparse.ArgumentParser(description="Measure stock X-E3 menu input to LCD scanout.")
    parser.add_argument("--device-selector", choices=(1, 2), type=int, required=True)
    parser.add_argument("--stock-card", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    selector = args.device_selector
    entry = registry.load(FIRMWARE)
    ffsys, ffboot, storage = read_startup(entry, selector, args.stock_card, None)
    rounds = []
    with open_stock_board(selector, ffsys, ffboot, storage, donor=resolve_boot("xt20-211"),
                          neutral_focus_stick=True) as boot:
        inputs = stock_control_driver(boot.board, ffboot, boot.adc, boot.config_pointer)
        for delay in (12_000_000, 12_271_000, 12_542_000):
            run(boot.board, delay)
            rounds.append(check_stock_menu(boot.board, inputs, measure_latency=True))
    report = dict(firmware_id=FIRMWARE, firmware_sha256=entry["source"]["sha256"],
                  device_selector=selector, ticks_per_second=48_000_000, menu_rounds=rounds)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(report, indent=2) + "\n")


if __name__ == "__main__":
    main()
