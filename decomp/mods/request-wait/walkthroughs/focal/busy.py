"""A key pressed while the camera's shooting part is busy still counts, on X-Processor 4.

Stock's shooting part is one task with one mailbox of 48 message blocks. The menu and control part asks it for every
change (a new setting, the shutter, playback) with a message, marks the request as open and waits for the answer. When
no block is free stock's send fails at once, the message is gone, and the mark stays for ever: from then on the camera
ignores the dials, the menu and the shutter. With request-wait the send waits for a
block, at most two seconds.

The full mailbox is made for real. At its next receive the shooting task itself takes every free block with stock's own
get, sleeps with stock's own delay until the menu part finds no block, sleeps for the time under test, gives every
block back with stock's own release and goes on with its receive. The guide sets that task's registers for these calls
and writes no memory.

- `one_second`: DISP/BACK while the mailbox is full for 1 s. The request waits, the display changes, no request stays
  open, and the mode dial, the shutter button and playback answer afterwards.
- `longer_than_the_limit`: full for 3 s. The send ends after 2 s with stock's own error, and the menu part runs on.

Without request-wait both fail: the send ends at once with stock's error."""
from importlib import import_module
import struct

from fujimod.emulator import registers as R
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.ready_waits import tick_rate

_usb = import_module('decomp.mods.usb-webcam.walkthroughs.focal._usb')

RECORDER, RECORDER_TASK, UI_TASK = 7, b'reccont', b'ui'
RECEIVE, RELEASE, DELAY = 0x012a62d0, 0x00050aac, 0x0004ddec    # stock's receive, block release and delay (ms)
NO_BLOCK = -50                          # the kernel's answer for an empty pool
OPEN_REQUESTS, PERIODIC = 0x01c1afb0, 0x10000       # a set bit is a request without an answer; one is periodic
LIMIT_MS = 2000                         # fm_stock_messages.h
GENERAL = R.GENERAL[:13]


def signed(value):
    value &= 0xffffffff
    return value - (1 << 32) if value >> 31 else value


class FullMailbox:
    """The shooting task keeps every free block of its mailbox until the menu part has asked, and `seconds` longer."""

    def __init__(self, camera, seconds):
        self.camera, self.seconds = camera, seconds
        self.phase, self.blocks, self.saved, self.asked, self.sends = 'arm', [], None, None, []
        self.tasks = camera.stock_address('threadx_current_threads')
        self.get, self.call = camera.stock_address('message_block_get'), camera.stock_address('message_block_get_call')
        self.points = _usb.Points(camera)
        self.points.add({RECEIVE: self._receive, self.call: self._asks, self.call + 4: self._answered})
        _usb.wait(camera, lambda: self.phase == 'full', 'the shooting part to hold every block')
        assert self.blocks, 'the mailbox had no free block to begin with'

    def _ms(self):
        return self.camera.board.virtual_ticks * 1000 / tick_rate(self.camera)

    def _task(self, core):
        block = self.camera.word(self.tasks + 4 * core)
        return self.camera.read(block + 0xd0, 8).split(b'\0')[0].strip() if block else b''

    def _enter(self, cpu, function, *arguments):
        """Run one stock call in the task's own context; it returns to the receive's entry, which is watched."""
        for register, value in zip(GENERAL[:4], (*arguments, 0, 0, 0, 0)):
            cpu.reg_write(register, value)
        cpu.reg_write(R.SP, self.cell - 32)
        cpu.reg_write(R.LR, RECEIVE)
        cpu.reg_write(R.PC, function)

    def _receive(self, cpu, core, pc):
        if self.phase == 'over' or self._task(core) != RECORDER_TASK:
            return
        if self.phase == 'arm':
            registers = [cpu.reg_read(register) for register in (*GENERAL, R.SP, R.LR)]
            self.saved, self.cell, self.phase = registers, (registers[13] & ~7) - 32, 'take'
        elif self.phase == 'take':
            if signed(cpu.reg_read(GENERAL[0])) == 0:
                self.blocks.append(self.camera.word(self.cell))
            else:
                self.phase = 'full'
        if self.phase == 'take':
            self._enter(cpu, self.get, RECORDER, self.cell)
        elif self.phase == 'full' and self.asked is None:
            self._enter(cpu, DELAY, 10)
        elif self.phase == 'full':
            self.phase = 'give'
            self._enter(cpu, DELAY, round(self.seconds * 1000))
        elif self.blocks:
            self._enter(cpu, RELEASE, RECORDER, self.blocks.pop())
        else:
            for register, value in zip((*GENERAL, R.SP, R.LR), self.saved):
                cpu.reg_write(register, value)
            self.phase = 'over'

    def _asks(self, cpu, core, pc):
        mine = self._task(core) == UI_TASK and cpu.reg_read(GENERAL[0]) == RECORDER
        if mine and self.phase == 'full' and self.asked is None:
            self.asked = self._ms()

    def _answered(self, cpu, core, pc):
        """The get inside the send returned to the menu part: how long it took, and with what."""
        if self.asked is not None and not self.sends and self._task(core) == UI_TASK:
            self.sends.append((self._ms() - self.asked, signed(cpu.reg_read(GENERAL[0]))))

    def end(self):
        _usb.wait(self.camera, lambda: self.phase == 'over', 'the shooting part to go on')
        self.points.remove([RECEIVE, self.call, self.call + 4])
        assert self.sends, 'the menu part never came back from its send'
        return self.sends[0]


def open_requests(camera):
    low, high = struct.unpack('<2I', camera.read(OPEN_REQUESTS, 8))
    return low & ~PERIODIC, high


def answered(camera, what):
    _usb.wait(camera, lambda: open_requests(camera) == (0, 0), f'the answer to {what}')


@still_capture_inputs
@walkthrough('Press DISP/BACK while the shooting part is busy for one second: the display still changes', role='test',
             feature='request_wait')
def one_second(camera, guide):
    camera.prepare_still_capture()
    answered(camera, 'the start')
    with guide.fixture('The shooting part holds every block of its mailbox until 1 s after the next request'):
        full = FullMailbox(camera, 1.0)
    with guide.step('Press DISP/BACK while the shooting part is busy: the request waits and the display changes'):
        camera.press('back', until=False)
        waited, result = full.end()
        assert result == 0 and 900 <= waited <= 1500, (waited, result)
        answered(camera, 'DISP/BACK')
    with guide.step('Turn the mode dial to P: the camera takes the new mode'):
        camera.set_mode_dial('P')
        answered(camera, 'the mode dial')
    with guide.step('Press DISP/BACK until the shooting information is back'):
        # Without its information the screen shows it for a moment every now and then, which is not "back".
        camera.press('back', until=False)
        camera.return_to_shooting()
        answered(camera, 'DISP/BACK')
    with guide.step('Take a photo'):
        photo = camera.take_photo()
        answered(camera, 'the shutter button')
    with guide.step('Open playback and return to the shooting screen'):
        camera.enter_playback(photo)
        camera.return_to_shooting()
        answered(camera, 'the return to the shooting screen')


@still_capture_inputs
@walkthrough('Press DISP/BACK while the shooting part is busy for three seconds: the wait ends by itself', role='test',
             feature='request_wait')
def longer_than_the_limit(camera, guide):
    camera.prepare_still_capture()
    answered(camera, 'the start')
    with guide.fixture('The shooting part holds every block of its mailbox until 3 s after the next request'):
        full = FullMailbox(camera, 3.0)
    with guide.step('Press DISP/BACK while the shooting part is busy: the send ends after two seconds as in stock'):
        camera.press('back', until=False)
        waited, result = full.end()
        assert result == NO_BLOCK and LIMIT_MS - 50 <= waited <= LIMIT_MS + 100, (waited, result)
