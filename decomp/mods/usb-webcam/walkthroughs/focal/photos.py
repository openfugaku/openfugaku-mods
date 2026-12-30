"""Photos while the camera is a USB webcam: each one is on the memory card, and none leaves the camera waiting.

During a USB connection for PC shooting stock keeps a photo for the computer, as it leaves the factory for the
computer alone, and its photo is not over until a computer has fetched and deleted it. A computer that uses the camera
as a webcam never does. So while the webcam's connection lasts photos also go to the card, and the copy for the computer
is dropped.

- `photos_on_the_card`: with the cable in and no stream, a photo and eight more in a row are all on the card
  and no request of the camera is left open; then the camera still takes a new setting, streams, stops,
  takes the next photo, and does it all again after the cable was out. The setting stock keeps for where photos go is
  the same in the camera's settings memory at the end.
- `without_a_computer`: the same with nothing on the other end of the cable, from the first second after the plug on,
  and then for a computer that comes later.
- `raw_and_jpeg`: the same for a RAW+JPEG photo, two files for one press.
- `burst`: the same for continuous shooting (CL): every photo of a burst is on the card.
- `shutter_while_streaming`: while frames flow the shutter button takes no photo and leaves nothing open; the frames go
  on, and the photo after the stop is on the card. A photo comes first, because a camera left alone for 12 s refuses
  the first start of a video (README, Known limits) and the emulated plug alone takes about that long.
- `row_off_with_the_cable_in`: the row switched OFF with the cable in: the connection stays the webcam's until the
  cable is out, and so does the way of a photo. After the next plug every read of the setting is stock's own answer.

The sensor has no scene. The guide reads the card's image, not the camera's list of pictures."""
import struct

from fujimod.emulator import registers
from fujimod.walkthroughs import walkthrough
from tools.emulator.prepare.card import CardBusy, CardFiles, CardUnavailable, InvalidFile
from tools.photo_files import camera_files, photo_bytes
from tools.walkthroughs.fixtures import still_capture_inputs

from . import _usb as usb
from .connection import connection, webcam
from .webcam import ROW, choose_row, frames, stopped, video_endpoint

RECORD_TO = 0x6f5                       # stock's setting: where a photo of a PC connection goes
RECORD_TO_CARD_TOO = 3
# That setting where stock stores it: settings bank 0 and the mirror it saves.
STORED = (0x01b60504 + 0x47f, 0x0180e0a0 + 0x47f)
# The requests the UI has made and has no answer to, one bit each in two words. The periodic one is made about 20 times
# a second and answered in 2 ms.
OPEN_REQUESTS, PERIODIC = 0x01c1afb0, 0x10000
PHOTO_INSTRUCTIONS = 4_000_000_000      # about 12 s; a photo is on the card about 1.5 s after the shutter
BURST_INSTRUCTIONS = 660_000_000        # how long the shutter button is held: 11 photos at CL 5.0 fps in the run
RECORDER_TO_UI, EXPOSED = 0x021fb04c, 0x8054    # stock's post from the recorder to the UI, and its "exposure over"


def open_requests(camera):
    """The requests stock's UI has made and has no answer to, without the periodic one."""
    low, high = struct.unpack('<2I', camera.read(OPEN_REQUESTS, 8))
    return low & ~PERIODIC, high


def stored(camera):
    """The setting's value in the settings memory: read there, not through stock's getter, which the mod answers."""
    return [camera.read(address, 1)[0] for address in STORED]


def card(camera):
    """{path: first bytes} of every complete photo file in the card image."""
    found = []

    def read():
        try:
            media = CardFiles.for_board(camera.board)
            if media.state()['busy']:
                return False
            medium = media.medium()
            found[:] = [{entry['path']: bytes(photo_bytes(medium, entry['path'])[0][:16])
                         for entry in camera_files(medium, include_paired_raw=True)}]
        except (CardBusy, CardUnavailable, InvalidFile):
            return False
        return True
    usb.wait(camera, read, 'a complete card')
    return found[0]


class Session:
    """The camera set up for photos, and the webcam on the cable."""

    def __init__(self, camera, guide):
        self.camera, self.guide, self.report, self.log = camera, guide, usb.Evidence(camera), []
        self.half, self.full = camera._shutter_pads()
        camera.prepare_still_capture()
        camera.start_scene()
        self.stored = stored(camera)
        self.report['stored setting'] = [self.stored]

    def plug(self, title):
        self.host, seen = connection(self.camera, self.guide, title, webcam)
        self.max_packet = video_endpoint(bytes.fromhex(seen['configuration']))

    def pad(self, pad, down):
        self.camera.board.set_gpio_input(pad[0], pad[1], pad[2] if down else not pad[2])

    def photo(self, title, files=1):
        """One press of the shutter button: exactly the new files on the card, and nothing left open."""
        camera, before = self.camera, card(self.camera)
        with self.guide.step(title):
            self.pad(self.half, True)
            usb.run_for(camera, 200_000_000)
            self.pad(self.full, True)
            usb.run_for(camera, 100_000_000)
            self.pad(self.full, False)
            self.pad(self.half, False)
            usb.wait(camera, lambda: len(card(camera)) >= len(before) + files, f'{files} new file(s) on the card',
                     PHOTO_INSTRUCTIONS)
            usb.wait(camera, lambda: open_requests(camera) == (0, 0), "stock's requests for the photo to be answered",
                     PHOTO_INSTRUCTIONS)
        after = card(camera)
        new = {path: head for path, head in after.items() if path not in before}
        assert len(new) == files and not set(before) - set(after), (sorted(new), sorted(before))
        for path, head in new.items():
            assert head.startswith(b'FUJIFILMCCD-RAW ' if path.endswith('.RAF') else b'\xff\xd8'), (path, head)
        self.report.setdefault('photos', []).append(dict(step=title, files=sorted(new)))
        self.report.save()
        return new

    def burst(self, title, least):
        """The shutter button held: one new file for each exposure the recorder reported, and nothing left open."""
        camera, before, exposed = self.camera, card(self.camera), []

        def posted(cpu, core, pc):
            if cpu.reg_read(registers.R0) == EXPOSED:
                exposed.append(cpu.reg_read(registers.R1))
        points = usb.Points(camera)
        points.add({RECORDER_TO_UI: posted})
        with self.guide.step(title):
            self.pad(self.half, True)
            usb.run_for(camera, 200_000_000)
            self.pad(self.full, True)
            usb.run_for(camera, BURST_INSTRUCTIONS)
            self.pad(self.full, False)
            self.pad(self.half, False)
            usb.run_for(camera, 200_000_000)
            usb.wait(camera, lambda: open_requests(camera) == (0, 0), "stock's requests for the burst to be answered",
                     PHOTO_INSTRUCTIONS)
            usb.wait(camera, lambda: len(card(camera)) >= len(before) + len(exposed), 'every photo on the card',
                     PHOTO_INSTRUCTIONS)
        new = sorted(set(card(camera)) - set(before))
        self.report.setdefault('bursts', []).append(dict(step=title, exposures=len(exposed), files=new))
        self.report.save()
        assert len(new) == len(exposed) >= least, (len(exposed), new)

    def stream(self, title):
        with self.guide.step(title):
            usb.commit(self.host, 2)
            frames(self.camera, self.host, self.max_packet, 2, 3, self.log)
            usb.stop(self.host)
            stopped(self.camera, self.host)

    def setting(self, position):
        """The camera takes a new setting: stock asks its recorder and gets the answer."""
        with self.guide.step(f'Turn the mode dial to {position}: the camera takes the new mode'):
            self.camera.set_mode_dial(position)
            usb.wait(self.camera, lambda: open_requests(self.camera) == (0, 0), 'the new mode to be answered')

    def unchanged(self):
        now = stored(self.camera)
        self.report['stored setting'].append(now)
        self.report.save()
        assert now == self.stored, (now, self.stored)


@still_capture_inputs
@walkthrough('Take photos while the camera is a USB webcam: each one is on the memory card', role='test')
def photos_on_the_card(camera, guide):
    session = Session(camera, guide)
    choose_row(camera, guide, 'ON')
    session.plug(f'{ROW} on, plug the USB cable in: the camera is a USB video device')
    session.photo('Take a photo with the cable in')
    for number in range(8):
        session.photo(f'Photo {number + 1} of eight in a row')
    session.unchanged()
    session.setting('A')
    session.setting('P')
    session.stream('Stream and stop after the photos')
    session.photo('Take a photo after the stream')
    session.stream('Stream and stop again')

    with guide.step('Pull the cable'):
        usb.unplug(camera)
    session.photo('Take a photo without the cable')
    session.plug('Plug the cable in again: a USB video device')
    session.photo('Take a photo in the new connection')
    session.stream('Stream and stop in the new connection')
    session.unchanged()


@still_capture_inputs
@walkthrough('Take photos with the USB webcam cable in a charger: each one is on the memory card', role='test')
def without_a_computer(camera, guide):
    session = Session(camera, guide)
    choose_row(camera, guide, 'ON')
    with guide.step(f'{ROW} on, plug the USB cable into a charger'):
        camera.board.set_usb_cable(True)
        usb.wait(camera, camera.board.usb_running, 'the camera to start its USB controller')
    session.photo('Take a photo at once')
    for number in range(4):
        session.photo(f'Photo {number + 1} of four more')
    session.setting('A')
    session.setting('P')
    session.unchanged()
    session.plug('A computer takes the place of the charger: the camera is a USB video device')
    session.stream('Stream and stop')
    session.photo('Take a photo after the stream')
    with guide.step('Pull the cable'):
        usb.unplug(camera)
    session.photo('Take a photo without the cable')
    session.unchanged()


@still_capture_inputs
@walkthrough('Take a RAW+JPEG photo while the camera is a USB webcam: both files are on the memory card', role='test')
def raw_and_jpeg(camera, guide):
    session = Session(camera, guide)
    camera._menu_choose('image_quality', 'fine_raw')
    choose_row(camera, guide, 'ON')
    session.plug(f'{ROW} on, plug the USB cable in: the camera is a USB video device')
    for title in ('Take a RAW+JPEG photo', 'Take another one'):
        new = session.photo(title, files=2)
        assert sorted(path.rsplit('.', 1)[1] for path in new) == ['JPG', 'RAF'], sorted(new)
    session.stream('Stream and stop after the photos')
    session.photo('Take a RAW+JPEG photo after the stream', files=2)
    session.unchanged()


@still_capture_inputs
@walkthrough('Take a burst while the camera is a USB webcam: every photo is on the memory card', role='test')
def burst(camera, guide):
    session = Session(camera, guide)
    with guide.step('DRIVE, then DOWN twice and MENU/OK: CL LOW SPEED BURST, 5.0 fps'):
        for key in ('DRIVE', '8DIR_D', '8DIR_D', 'EXE_M'):
            camera._menu_key(key)
    choose_row(camera, guide, 'ON')
    session.plug(f'{ROW} on, plug the USB cable in: the camera is a USB video device')
    session.burst('Hold the shutter button for a burst', 5)
    session.setting('A')
    session.setting('P')
    session.stream('Stream and stop after the burst')
    session.burst('Another burst after the stream', 5)
    session.unchanged()


@still_capture_inputs
@walkthrough('Press the shutter button while the camera streams: no photo, and nothing is left waiting', role='test')
def shutter_while_streaming(camera, guide):
    session = Session(camera, guide)
    choose_row(camera, guide, 'ON')
    session.plug(f'{ROW} on, plug the USB cable in: the camera is a USB video device')
    session.photo('Take a photo with the cable in')
    before = card(camera)
    usb.commit(session.host, 2)
    frames(camera, session.host, session.max_packet, 2, 2, session.log)
    with guide.step('Press the shutter button while it streams: the frames go on'):
        for pad in (session.half, session.full):
            session.pad(pad, True)
            frames(camera, session.host, session.max_packet, 2, 10, session.log)
        for pad in (session.full, session.half):
            session.pad(pad, False)
        frames(camera, session.host, session.max_packet, 2, 40, session.log)
    session.report['frames'] = len(session.log)
    usb.stop(session.host)
    stopped(camera, session.host)
    usb.wait(camera, lambda: open_requests(camera) == (0, 0), "stock's requests to be answered")
    assert card(camera) == before
    session.photo('Take a photo after the stop')
    session.stream('Stream and stop after the photo')


@still_capture_inputs
@walkthrough('Switch the row OFF with the cable in and take photos', role='test')
def row_off_with_the_cable_in(camera, guide):
    session, reads = Session(camera, guide), []
    points, getter, pending = usb.Points(camera), camera.symbols['setp_get'], set()

    def enter(cpu, core, pc):
        if cpu.reg_read(registers.R0) == RECORD_TO:
            pending.add(cpu.reg_read(registers.SP) - 8)

    def leave(cpu, core, pc):
        if cpu.reg_read(registers.SP) in pending:
            pending.discard(cpu.reg_read(registers.SP))
            reads.append(cpu.reg_read(registers.R0))
    points.add({getter: enter, getter + 12: leave})

    def both(first, second):
        def handler(cpu, core, pc):
            first(cpu, core, pc)
            second(cpu, core, pc)
        return handler

    def answers(name, expected):
        """What stock's reads of the setting got since the last call."""
        seen, reads[:] = list(reads), []
        session.report[name] = seen
        assert seen and set(seen) == {expected}, (name, seen)

    choose_row(camera, guide, 'ON')
    session.plug(f'{ROW} on, plug the USB cable in: the camera is a USB video device')
    answers('row ON, cable in', RECORD_TO_CARD_TOO)
    choose_row(camera, guide, 'OFF')
    session.photo(f'{ROW} off with the cable in: the next photo is on the card')
    session.photo('One more photo')
    session.unchanged()
    with guide.step('Pull the cable'):
        usb.unplug(camera)
    session.photo('Take a photo without the cable')

    reads.clear()
    usb.connection_mode(camera, guide, points, getter)
    points.add({getter: both(points.handlers[getter], enter), getter + 12: both(points.handlers[getter + 12], leave)})
    with guide.step("Plug the cable in with the row OFF: stock's own USB tether connection"):
        host = usb.plug(camera)
        usb.identity(camera, host)
        usb.run_for(camera, 1_000_000_000)
    assert not usb.mod_state(camera)['claimed']
    answers('row OFF, cable in', session.stored[0])
    session.unchanged()
