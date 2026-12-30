"""Native HDMI hotplug, negotiation, mixer output and LCD recovery."""
from dataclasses import dataclass
from enum import IntEnum
from typing import NewType

import numpy as np
from fujimod.walkthroughs import ref, walkthrough

from emulator.scanout import register_banks
from emulator.testbed.display import guest_boundary
from tools.emulator.prepare.exr2 import (
    BusAddress, BusOperation, BusRecordLimit, BusTransaction, MmioWindow)
from tools.walkthroughs.fixtures import hdmi_inputs


ITEM = 'hdmi_rec_behavior_item'
# Stock HDMI state/VIC observations used by tests/test_testbed_display.py.
# Fields of stock's display output state (display_configuration_selection)
# and HDMI link state (hdmi_runtime), at the same offsets on every EXR II body.
LCD_SELECTOR = ('display_configuration_selection', 0x10)  # LCD instance = 1 - selector
AV_OUTPUT = ('display_configuration_selection', 0x2c)     # nonzero: instance 0 is HDMI
HDMI_CLOCK = ('display_configuration_selection', 0x5c)
HDMI_STATE = ('hdmi_runtime', 0x14)
HDMI_VIC = ('hdmi_runtime', 0x30)


def _at(camera, field):
    name, offset = field
    return camera.symbols[name] + offset

DdcControl = NewType('DdcControl', int)


class HdmiRegister(IntEnum):
    """EXR II transmitter DDC registers (TX base 0xfff76000)."""
    EDID_CONTROL = 0xfff76248
    INT_STATUS = 0xfff76250
    EDID_SEGMENT = 0xfff76310
    EDID_OFFSET = 0xfff76314


# Bit 2 of INT_STATUS reports a completed DDC block; bits 1-2 of
# EDID_CONTROL arm the read that an EDID_OFFSET write starts.
DDC_DONE = 4
DDC_READ = 6


class EdidSegment(IntEnum):
    LOWER = 0
    UPPER = 1


class EdidOffset(IntEnum):
    FIRST = 0
    SECOND = 128


@dataclass(frozen=True)
class DdcBlock:
    segment: EdidSegment
    offset: EdidOffset


HDMI_DDC_WINDOWS = (
    MmioWindow(BusAddress(int(HdmiRegister.EDID_CONTROL)), BusAddress(HdmiRegister.INT_STATUS + 4)),
    MmioWindow(BusAddress(int(HdmiRegister.EDID_SEGMENT)), BusAddress(HdmiRegister.EDID_OFFSET + 4)),
)


def _byte(camera, address):
    return camera.board.read_memory(address, 1, 0)[0]


def _declare_sink(camera, guide):
    with guide.fixture('Declared 1080p60 HDMI display, unplugged at power-on'):
        guide.report['fixtures'][-1].update(
            limits='Native declared HPD/EDID input; no HDMI wire transmission is modeled')


def _completed_edid_blocks(transactions: tuple[BusTransaction, ...], *,
                           control: DdcControl, segment: EdidSegment) -> tuple[DdcBlock, ...]:
    """DDC blocks the driver started and then saw complete, in order."""
    completed = []
    pending = None
    for transaction in transactions:
        assert transaction.accepted, transaction
        if transaction.operation is BusOperation.WRITE:
            if transaction.address == HdmiRegister.EDID_CONTROL:
                control = DdcControl(transaction.value)
            elif transaction.address == HdmiRegister.EDID_SEGMENT:
                segment = EdidSegment(transaction.value)
            elif transaction.address == HdmiRegister.EDID_OFFSET and control & DDC_READ == DDC_READ:
                assert pending is None, 'DDC read started before the previous block completed'
                pending = DdcBlock(segment, EdidOffset(transaction.value))
        elif (transaction.address == HdmiRegister.INT_STATUS
              and transaction.value & DDC_DONE and pending is not None):
            completed.append(pending)
            pending = None
    assert pending is None, 'DDC read did not complete'
    return tuple(completed)


def _transmitter_registers(board):
    devices = [device['state']['state'] for device in board.state()['bus']['devices']
               if device['kind'] == 'exr2-hdmi-transmitter']
    if len(devices) != 1:
        raise ValueError('HDMI walkthrough requires one native HDMI transmitter')
    assert devices[0]['edid_request'] is None, 'DDC read pending before the cable input'
    return devices[0]['registers']


def _connector(camera, guide, *, connected, predicate, edid=False):
    """Change the cable input; with edid, return the DDC blocks the driver completed.

    A scoped MMIO watch disables exact loop fast-forward, so it covers only
    the hotplug negotiation: stock reaches HDMI state 7 after reading EDID.
    """
    board = camera.board
    if edid and not connected:
        raise ValueError('EDID is read only when the cable connects')
    with camera._input():
        camera.input_index = guide.input('hdmi', True, camera._seconds())
        if edid:
            registers = _transmitter_registers(board)
            control = DdcControl(registers[str(int(HdmiRegister.EDID_CONTROL))])
            segment = EdidSegment(registers[str(int(HdmiRegister.EDID_SEGMENT))])
            board.begin_mmio_watch(HDMI_DDC_WINDOWS, limit=BusRecordLimit(1 << 20))
        try:
            board.set_hdmi_connected(connected, source='walkthrough HDMI cable input')
            if edid:
                camera.wait_until(lambda: _byte(camera, _at(camera, HDMI_STATE)) == 7, 'native HDMI negotiation')
        finally:
            transactions = board.end_mmio_watch() if edid else ()
        camera.wait_until(predicate, 'native HDMI connection/display transition')
        completed = _completed_edid_blocks(transactions, control=control, segment=segment) if edid else None
        guide.input('hdmi', False, camera._seconds())
    return completed


def _frame(camera, instance):
    before = guest_boundary(camera.board)
    frame = camera.board.scanout(instance,diagnostics=True,png=True)
    assert guest_boundary(camera.board) == before, 'Host mixer observation changed native execution'
    return frame


def _video_ready(camera, instance):
    registers = register_banks(camera.board)[instance]
    return bool(registers.get(0, 0) & 1) and bool(registers.get(0x2c, 0) & 0x3fffffff)


def _live_view_ready(camera):
    # MOVDC can report running before its first display commit. Observe the
    # actual HDMI video enable and DMA source, not only the producer state.
    ready = (camera.word(_at(camera, AV_OUTPUT)) == 0
            and camera.word(camera.symbols['hdmi_rec_follow_log'] + 16) == 1
            and camera.word(camera.symbols['hdmi_rec_follow_log'] + 4) == 10
            and camera.word(_at(camera, HDMI_STATE)) == 7 and camera.word(_at(camera, HDMI_VIC)) == 2
            and camera.word(camera.symbols['operation_preview_state'] + 0x1c) == 4)
    if not ready:
        return False
    ui = camera.session.state_reader(camera.board)['ui']
    return not ui['busy'] and not ui['pending'] and _video_ready(camera, 0)


def _card_settled(camera):
    """Fujimod's own SD card work after the first return to REC has finished.

    Recipes reads the SD card once REC is idle. On the X-E2 a PLAY press
    during that read does not open playback, so PLAY waits for it."""
    symbols = camera.symbols
    if 'recipes_status' in symbols and camera.word(symbols['recipes_status']):
        return False
    return all(camera.word(symbols[name]) == 0 for name in ('FM_cardioActive', 'FM_cardioHold')
               if name in symbols)


def _hdmi_frame(camera, guide, *, live):
    follow = camera.word(camera.symbols['hdmi_rec_enabled']) == 1
    if follow and live:
        # A half-press can restart the producer after its key is accepted.
        camera.wait_until(lambda: _live_view_ready(camera), 'native HDMI live preview')
    if follow:
        # The LCD commit queues the HDMI update; its stock OSD wait can finish
        # before the second mixer applies the copied registers.
        def mirrored():
            hdmi, lcd = register_banks(camera.board)
            return all(hdmi.get(offset, 0) == lcd.get(offset, 0)
                       for offset in hdmi.keys() | lcd.keys())
        camera.wait_until(mirrored, 'HDMI mirror display commit')
    assert camera.word(_at(camera, AV_OUTPUT)) == (0 if follow else 1)
    assert _byte(camera, _at(camera, HDMI_STATE)) == 7
    assert _byte(camera, _at(camera, HDMI_VIC)) == (2 if follow else 16)
    frame = _frame(camera, 0)
    assert frame is not None, 'HDMI image mixer has no output'
    width, height = (720, 480) if follow else (1920, 1080)
    assert (frame.state['width'], frame.state['height']) == (width, height)
    assert frame.rgb.shape == (height, width, 3)
    if follow:
        lcd = _frame(camera, 1)
        assert lcd is not None and np.array_equal(lcd.rgb, frame.rgb), 'HDMI differs from the LCD composite'
        assert camera.word(camera.symbols['hdmi_rec_follow_log'] + 16) == 1
        assert camera.word(_at(camera, HDMI_CLOCK)) != 0, 'HDMI clock gate was released'
    assert np.ptp(frame.rgb.astype(np.int16)) > 32
    if live:
        assert frame.state.get('main'), 'HDMI lacks the actual live-view video plane'
        assert frame.state['main'].get('source'), 'HDMI live-view source is missing'
        assert frame.state.get('graphics'), 'HDMI lacks shooting graphics'
        assert np.unique(frame.rgb.reshape(-1, 3), axis=0).shape[0] > 256, 'HDMI does not show the scene'
        assert camera.word(camera.symbols['operation_preview_state'] + 0x1c) == 4
        if not follow:
            assert camera.word(camera.symbols['display_configuration_selection'] + 0x28) == 8
    guide.report.setdefault('display_observations', []).append(dict(
        output='hdmi', instance=0, width=width, height=height,
        main=frame.state.get('main'), graphics=frame.state.get('graphics'),
        limits='Actual image mixer composition from guest-programmed registers and RAM; no HDMI wire transmission'))
    return frame


def _lcd_recovered(camera):
    ui = camera.session.sample(False)['ui']
    selector = camera.word(_at(camera, LCD_SELECTOR))
    return (camera.word(_at(camera, AV_OUTPUT)) == 0 and ui['mode'] == camera.catalog.modes['record']
            and not ui['busy'] and not ui['pending']
            and selector in (0, 1) and _video_ready(camera, 1 - selector))


def _lcd_frame(camera):
    assert _lcd_recovered(camera)
    selector = camera.word(_at(camera, LCD_SELECTOR))
    assert selector in (0, 1)
    frame = _frame(camera, 1 - selector)
    assert frame is not None and frame.state.get('main')
    assert frame.state.get('graphics')
    assert (frame.state['width'], frame.state['height']) == (720, 480)


def _show_lcd(camera, guide):
    with guide.step('View shooting on the rear LCD'):
        _lcd_frame(camera)


def _choose(camera, guide, index):
    item = ref(menu=ITEM)
    with guide.step(t'Choose {item.path()}'):
        camera.select_menu_item(item)
    camera.open_menu_item(item)
    with guide.step('Choose LIVE VIEW' if index else 'Choose PLAYBACK ONLY'):
        camera.until('down' if index else 'up', lambda menu: menu['selected_item']['value'] == index, 3)
        assert camera.menu()['setting_id'] == camera.setting_id(camera.inventory.items[camera.symbols[ITEM]])
    camera.press('menu')


@hdmi_inputs
@walkthrough('Use HDMI for playback only')
def playback_only(camera, guide):
    camera.set_focus_mode('mf')
    _declare_sink(camera, guide)
    _choose(camera, guide, 0)

    def verify(camera, guide):
        camera.return_to_shooting()
        with guide.step('Press the shutter to take a photo'):
            photo = camera.take_photo()
        with guide.step('Connect HDMI while shooting'):
            blocks = _connector(camera, guide, connected=True, edid=True,
                                predicate=lambda: _byte(camera, _at(camera, HDMI_STATE)) == 7 and _lcd_recovered(camera))
            assert camera.word(camera.symbols['hdmi_rec_enabled']) == 0
            assert _frame(camera, 0) is None, 'PLAYBACK ONLY enabled HDMI while shooting'
            assert blocks == (DdcBlock(EdidSegment.LOWER, EdidOffset.FIRST),
                              DdcBlock(EdidSegment.LOWER, EdidOffset.SECOND))
        with camera.display_output('hdmi'):
            with guide.step('Press playback to view the photo on HDMI'):
                playback = camera.enter_playback(photo)
                assert playback['path'] == photo['path']
                assert tuple(playback['dimensions']) == tuple(photo['dimensions'])
                _hdmi_frame(camera, guide, live=False)
            with guide.step('Press DISP/BACK to show photo information'):
                information = camera.show_photo_information()
                assert information['path'] == photo['path'] and information['info_display']
                _hdmi_frame(camera, guide, live=False)
        # Drop HPD while viewing playback; the real driver restores LCD.
        _connector(camera, guide, connected=False,
                   predicate=lambda: camera.word(_at(camera, AV_OUTPUT)) == 0)
        with guide.step('Half-press the shutter to return to shooting'):
            camera.capture()  # Finish the unplugged LCD publication before S1.
            camera.half_press_shutter()
            camera.return_to_shooting()
            camera.wait_until(lambda: _lcd_recovered(camera), 'rear LCD shooting video')
            _lcd_frame(camera)

    camera.verify_option(ITEM, 0, verify)


@hdmi_inputs
@walkthrough('Mirror the rear LCD on HDMI while shooting and in playback')
def live_view(camera, guide):
    camera.set_focus_mode('mf')
    _declare_sink(camera, guide)
    # LIVE VIEW is the initial default: switch away, then commit it natively.
    _choose(camera, guide, 0)
    _choose(camera, guide, 1)

    def verify(camera, guide):
        camera.return_to_shooting()
        with camera.display_output('hdmi'):
            with guide.step('Connect HDMI to view shooting on the monitor'):
                _connector(camera, guide, connected=True,
                           predicate=lambda: _live_view_ready(camera))
                assert camera.word(camera.symbols['hdmi_rec_enabled']) == 1
                _hdmi_frame(camera, guide, live=True)
            with guide.step('Half-press the shutter and view shooting again'):
                camera.half_press_shutter()
                camera.wait_until(lambda: _live_view_ready(camera), 'shooting preview after half-press')
                _hdmi_frame(camera, guide, live=True)
        _connector(camera, guide, connected=False, predicate=lambda: _byte(camera, _at(camera, HDMI_STATE)) != 7)
        _show_lcd(camera, guide)
        _connector(camera, guide, connected=True, predicate=lambda: _live_view_ready(camera))
        with camera.display_output('hdmi'):
            with guide.step('Press playback and view the LCD composite on HDMI'):
                camera.wait_until(lambda: _card_settled(camera), "Fujimod's SD card reads after REC")
                camera.press('play')
                camera.wait_until(lambda: camera.session.sample(False)['ui']['mode'] == camera.catalog.modes['play'], 'playback')
                _hdmi_frame(camera, guide, live=False)
            with guide.step('Open the playback menu on both displays'):
                camera.press('menu')
                _hdmi_frame(camera, guide, live=False)

    camera.verify_option(ITEM, 1, verify)
