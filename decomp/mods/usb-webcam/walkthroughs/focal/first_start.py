"""The first start of a video: it shows a picture however long the camera was left alone.

In every mode but AUTO stock lowers its live view rate after 12 s without an operation. The computer's first request
wakes it, and for 0.13 s stock then refuses to give the control of the camera away, which a start of live view needs:
the same refusal it gives while it takes a photo. The mod asks again when stock's own request is answered.

- `after_a_pause`: mode dial at M, the camera left alone for 1.6, 20 and 50 s, and frames at the first start each time.
  Stock's own routine that refuses a computer's request is watched: the guide counts only if it refused the control in
  one of the starts.
- `cut_short`: what ends such a wait, and what it must never do. The computer stops, or the cable goes, while the start
  waits: live view does not start afterwards, and the next start works. A start with the shutter button held half way,
  and one at the beginning of a photo: live view never runs while the photo is open, the photo is on the card, nothing is
  left open, and the start after that works.

Whether live view runs is read from stock's own state words, whether a photo is open from stock's own request words, and
the frames are what the emulated computer gets on the cable."""
import struct

from fujimod.emulator import registers
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import still_capture_inputs

from . import _usb as usb
from .photos import EXPOSED, RECORDER_TO_UI, Session, card, open_requests
from .webcam import ROW, choose_row, frames, stopped

PAUSES = (1.6, 20, 50)
REFUSE = 0x0209d60c                     # stock answers the computer's request that is the current event: r0 the result
CURRENT_EVENT = 0x01c12640              # the UI event stock is running
SET_PROPERTY = 0x8099                   # that event for a property the computer sets: the size, or who has the control
# The state of stock's table machine for a computer's requests; it is in these states while live view runs for one.
SERVICE_STATE, SERVICE_LIVE = 0x02da328e, range(14, 20)
PHOTO = 0x2000                          # the request a photo keeps open, in the first of stock's request words
RATE = 0x1000                           # the same for a new live view rate, which stock asks for as it goes to rest
SECOND = 330_000_000                    # instructions, about


class Watch:
    """Stock's side of a start: its refusals, the end of an exposure, and whether live view ever ran with a photo open."""

    def __init__(self, camera):
        self.camera, self.refused, self.exposed, self.lived, self.clash = camera, 0, 0, 0, 0
        usb.Points(camera).add({REFUSE: self._refusal, RECORDER_TO_UI: self._posted})

    def _refusal(self, cpu, core, pc):
        if cpu.reg_read(registers.R0) and self.camera.u32(CURRENT_EVENT) == SET_PROPERTY:
            self.refused += 1

    def _posted(self, cpu, core, pc):
        self.exposed += cpu.reg_read(registers.R0) == EXPOSED

    def look(self):
        live = struct.unpack('<h', self.camera.read(SERVICE_STATE, 2))[0] in SERVICE_LIVE
        self.lived += live
        self.clash += live and bool(open_requests(self.camera)[0] & PHOTO)
        return live

    def run(self, instructions, until=lambda: False):
        """Run the camera, looking every 3 ms of its time; True when `until()` held."""
        end = self.camera.board.instructions + instructions
        while self.camera.board.instructions < end:
            self.look()
            if until():
                return True
            self.camera._run(usb.STEP_INSTRUCTIONS * 5)
        return False


def begin(camera, guide):
    session = Session(camera, guide)
    camera.set_mode_dial('M')
    choose_row(camera, guide, 'ON')
    session.plug(f'{ROW} on, plug the USB cable in: the camera is a USB video device')
    return session, Watch(camera)


def picture(session, title):
    """One start: whether the first frame came within 3 s, then frames, a stop and the camera at rest."""
    camera, host = session.camera, session.host
    with session.guide.step(title):
        usb.commit(host, 2)
        try:
            usb.wait(camera, lambda: usb.mod_state(camera)['loaded'], 'the first frame', 3 * SECOND)
            shown = True
            frames(camera, host, session.max_packet, 2, 3, session.log)
        except TimeoutError:
            shown = False
        usb.stop(host)
        stopped(camera, host)
    assert open_requests(camera) == (0, 0) or usb.wait(
        camera, lambda: open_requests(camera) == (0, 0), "stock's requests to be answered") is None
    return shown


@still_capture_inputs
@walkthrough('Start a video after the camera was left alone: the first start shows a picture', role='test')
def after_a_pause(camera, guide):
    session, watch = begin(camera, guide)
    starts = session.report['starts'] = []
    for seconds in PAUSES:
        usb.silent(camera, seconds)
        before = watch.refused
        shown = picture(session, f'Leave the camera alone for {seconds:g} s, then start the video once')
        starts.append(dict(pause=seconds, picture=shown, refusals=watch.refused - before))
        session.report.save()
    assert all(start['picture'] for start in starts), starts
    assert any(start['refusals'] for start in starts), ('stock refused nothing, so nothing was tested', starts)
    session.photo('Take a photo after the last stop')


@still_capture_inputs
@walkthrough('Break off the start of a video while the camera still refuses it', role='test')
def cut_short(camera, guide):
    session, watch = begin(camera, guide)
    report, live = session.report, lambda: usb.mod_state(camera)['live']

    def refused_start(title, end):
        """A start the camera refuses at first, and what ends it while it waits. The camera has just gone to rest: a
        half press starts its 12 s again, which a plug takes about as long as. The wait is over in 0.13 s, so its end
        belongs inside the step: a step's picture lets the camera run on."""
        session.pad(session.half, True)
        usb.silent(camera, 0.6)
        session.pad(session.half, False)
        usb.wait(camera, lambda: open_requests(camera)[0] & RATE, 'the camera to lower its live view rate', 40 * SECOND)
        usb.wait(camera, lambda: open_requests(camera) == (0, 0), 'the lower live view rate')
        with guide.step(title):
            usb.commit(session.host, 2)
            assert watch.run(SECOND, lambda: live() == 'REFUSED'), usb.mod_state(camera)
            watch.lived = 0
            end()
            watch.run(3 * SECOND)
        assert watch.lived == 0, watch.lived

    refused_start('Start the video once the camera is at rest, and stop it before the camera is ready',
                  lambda: usb.stop(session.host))
    assert live() == 'IDLE', live()
    stopped(camera, session.host)
    assert picture(session, 'Start the video again')

    refused_start('Start the video once the camera is at rest, and pull the cable before the camera is ready',
                  lambda: camera.board.set_usb_cable(False))
    assert not camera.board.usb_running() and open_requests(camera) == (0, 0), open_requests(camera)
    usb.unplug(camera)
    session.plug('Plug the cable in again: a USB video device')
    state = usb.mod_state(camera)           # the plug reset what the cut start left behind
    assert state['live'] == 'IDLE' and not state['live_want'] and not state['streaming'], state
    assert picture(session, 'Start the video in the new connection')

    watch.lived = 0
    with guide.step('Hold the shutter button half way and start the video: no picture'):
        session.pad(session.half, True)
        watch.run(SECOND)
        usb.commit(session.host, 2)
        watch.run(3 * SECOND)
        assert watch.lived == 0 and live() == 'IDLE', (watch.lived, live())
        session.pad(session.half, False)
        usb.stop(session.host)
        stopped(camera, session.host)
    assert picture(session, 'Start the video after the button was let go')

    report['photo'] = []
    for moment, begun in (('0.05 s after the press', None), ('when the exposure is over', lambda: watch.exposed)):
        before, watch.lived, watch.exposed = card(camera), 0, 0
        with guide.step(f'Take a photo and start the video {moment}'):
            session.pad(session.half, True)
            watch.run(200_000_000)
            session.pad(session.full, True)
            if begun:
                assert watch.run(3 * SECOND, begun), 'no exposure ended'
            else:
                watch.run(SECOND // 20)
            assert open_requests(camera)[0] & PHOTO, 'no photo is open at the start of the video'
            usb.commit(session.host, 2)
            session.pad(session.full, False)
            session.pad(session.half, False)
            watch.run(4 * SECOND)
        report['photo'].append(dict(start=moment, live_view_ran=bool(watch.lived), with_photo_open=watch.clash))
        report.save()
        assert not watch.clash, 'live view ran while the photo was open'
        usb.stop(session.host)
        stopped(camera, session.host)
        usb.wait(camera, lambda: open_requests(camera) == (0, 0), "stock's requests to be answered")
        usb.wait(camera, lambda: len(card(camera)) == len(before) + 1, 'the photo on the card')
        assert picture(session, 'Start the video after the photo')
    session.photo('Take a photo after the last stop')
