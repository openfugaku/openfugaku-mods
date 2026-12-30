"""X-S10 3.11: one screen update the camera cannot deliver does not stop all later ones.

The shooting part tells the menu part about every new state (exposure values, the recognized scene) with UPDATE_REC,
12 to 60 times a second. Stock keeps one on its way at a time: it counts each one sent and taken, and sends none while
the counts differ. It counts before it sends, so one that finds no free message block in the `ui` mailbox was counted
and never taken, and no later one is sent until the next start. focalized-ui/update_rec_xp4.c takes the count
back.

The full mailbox is made for real, and for this one message only: at the send the sending task itself takes every free
block with stock's own get, sends, and gives them back with stock's own release. The guide sets that task's registers for
these calls and writes no memory. The second sender, the USB task's queue, needs a computer and is not run here; its
call is checked against the firmware in tests/test_update_rec_facts.py."""
from importlib import import_module

from fujimod.emulator import registers as R
from fujimod.walkthroughs import walkthrough

handoff = import_module('decomp.mods.focalized-ui.xs10.walkthroughs._handoff')
_usb = import_module('decomp.mods.usb-webcam.walkthroughs.focal._usb')

UPDATE_REC, UI = 0x8043, 1
RELEASE = 0x00050aac                    # stock's block release
NO_ROOM = -0x3e & 0xffffffff            # the send's answer when the mailbox has no free block
SAVED = (*R.GENERAL[:13], R.SP, R.LR)
PAYLOAD = 8                             # of the message: the pointer to its event
LATER = 5                               # updates that must arrive in the second after the refused one


class RefusedUpdate:
    """The next UPDATE_REC finds no free block: `answer` is what stock's send said to it."""

    def __init__(self, camera):
        self.camera, self.answer, self.task, self.blocks, self.over = camera, None, None, [], False
        self.tasks, self.get = camera.stock_address('threadx_current_threads'), camera.stock_address('message_block_get')
        self.send = camera.stock_address('ui_update_rec_post_call')
        self.points = _usb.Points(camera)
        self.points.add({self.send: self._sends, self.send + 4: self._sent})
        handoff.until(camera, lambda: self.over, 2, 'an UPDATE_REC sent with the mailbox full, and its blocks back')
        self.points.remove([self.send, self.send + 4])

    def _call(self, cpu, function, *arguments):
        """Run one stock call in the task's own context; it returns to the instruction it was made at."""
        for register, value in zip(R.GENERAL, arguments):
            cpu.reg_write(register, value)
        cpu.reg_write(R.SP, self.cell - 32)
        cpu.reg_write(R.LR, self.back)
        cpu.reg_write(R.PC, function)

    def _stop(self, cpu, back):
        self.saved, self.back = [cpu.reg_read(register) for register in SAVED], back
        self.cell = (cpu.reg_read(R.SP) & ~7) - 32

    def _go_on(self, cpu):
        for register, value in zip(SAVED, self.saved):
            cpu.reg_write(register, value)

    def _sends(self, cpu, core, pc):
        task = self.camera.word(self.tasks + 4 * core)
        if self.task is None:
            event = self.camera.word(self.camera.word(cpu.reg_read(R.GENERAL[1]) + PAYLOAD))
            if (cpu.reg_read(R.GENERAL[0]), event) == (UI, UPDATE_REC):
                self.task = task
                self._stop(cpu, self.send)
                self._call(cpu, self.get, UI, self.cell)
        elif task == self.task and self.answer is None:
            if cpu.reg_read(R.GENERAL[0]) == 0:
                self.blocks.append(self.camera.word(self.cell))
                self._call(cpu, self.get, UI, self.cell)
            else:
                self._go_on(cpu)

    def _sent(self, cpu, core, pc):
        if self.camera.word(self.tasks + 4 * core) != self.task or self.over:
            return
        if self.answer is None:
            self.answer = cpu.reg_read(R.GENERAL[0]) & 0xffffffff
            self._stop(cpu, self.send + 4)
        if self.blocks:
            self._call(cpu, RELEASE, UI, self.blocks.pop())
        else:
            self._go_on(cpu)
            self.over = True


@walkthrough('A screen update that found no room does not stop the later ones on the X-S10', role='test')
def later_updates(camera, guide):
    sent, taken = (camera.stock_address(f'ui_update_rec_{name}') for name in ('sent', 'received'))
    with guide.fixture("The menu part's mailbox has no free block while the shooting part sends one update"):
        refused = RefusedUpdate(camera)
        assert refused.answer == NO_ROOM, hex(refused.answer)
    before = camera.word(taken)
    with guide.step('The shooting screen for one second after it: the next updates arrive'):
        handoff.until(camera, lambda: camera.word(taken) >= before + LATER and camera.word(sent) == camera.word(taken), 1,
                      f'{LATER} later updates (sent {camera.word(sent)}, taken {before} after the refused one)')
