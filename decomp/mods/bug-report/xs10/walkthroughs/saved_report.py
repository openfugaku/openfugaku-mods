"""X-S10 3.11: a saved bug report says what the camera showed and ran when the shortcut was held.

Each guide holds the DRIVE button on one screen (the shooting screen, a Focal page, a list of stock's menu) and reads
the TAR from the SD card:
- `screen.bmp` is the picture on the LCD just before the report's page opened, pixel for pixel. The guide reads that
  picture itself: the A,B,G,R pixmap the emulated rear LCD controller scanned out last, turned into the file's
  RGB565.
- `tasks-threadx.txt` has every thread of the kernel's list, with the names, priorities and stacks the guide reads
  from the kernel's own blocks; each core's stack pointer lies in the stack of the thread the kernel says it runs.
- the identity fields are the build's: the registry's model and version for the build's target, and the revision in
  the build's `sources.json`.
- the X-S10 has no stock text ring, and the manifest says so instead of adding an empty file.
DISP/BACK then closes the report's page, and the LCD shows the screen from before.

Until 2026-12-24 the picture was read from stock's pixmap while the file was written, after the report's page had been
drawn into the same pixmap: a report made on a Focal page held the QR code of a report. The page also stayed on the LCD after DISP/BACK (stock presents no frame on a still screen), and
on a Focal page DISP/BACK went to Focal."""
import io
import json
import struct
import tarfile

from fujimod.emulator import registers
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xs10_311 import focal_nav as nav
from tools import firmware_registry

TIMER_HZ = 54_000_000               # fujimod/catalog/soc/xp4/soc.json
STEP = 200_000                      # instructions between two looks at the LCD
WIDTH, HEIGHT = 720, 480
THREAD_LIST, THREAD_COUNT, RUNNING = 0x5b758, 0x5b764, 0x5b790      # targets/xs10-311.json
UI_SETP_PC_AUTO_SAVE_SETTING = 0x1d1


def _until(camera, predicate, limit, description, step=1_000_000):
    start = camera.board.virtual_ticks
    while not predicate():
        if (camera.board.virtual_ticks - start) / TIMER_HZ > limit:
            raise TimeoutError(f'{description}: not within {limit} s: {camera.state()}')
        camera._run(step)


def _run(camera, seconds):
    start = camera.board.virtual_ticks
    _until(camera, lambda: (camera.board.virtual_ticks - start) / TIMER_HZ >= seconds, seconds + 1, 'time')


def _tap(camera, control):
    camera.set_input(control, 'pressed', edge=True)
    camera.set_input(control, 'released', edge=False)


def _rgb565(words):
    """The report's pixels for a pixmap's little-endian A,B,G,R words."""
    out = bytearray()
    for (pixel,) in struct.iter_unpack('<I', words):
        out += struct.pack('<H', (pixel >> 27) << 11 | (pixel >> 18 & 63) << 5 | (pixel >> 11 & 31))
    return bytes(out)


class Lcd:
    """The menu and icon layer the rear LCD controller scanned out last (its pixmap), read again after a new frame."""

    def __init__(self, camera):
        self.camera, self.seen, self.pixels = camera, None, None

    def look(self):
        state = self.camera._frame['state']
        assert (state['width'], state['height'], state['format']) == (WIDTH, HEIGHT, 'abgr8888-straight'), state
        if state['sequence'] != self.seen:
            self.seen, self.pixels = state['sequence'], self.camera.read(int(state['source'], 16), WIDTH * HEIGHT * 4)
        return self.pixels

    def still(self):
        """Wait until the LCD has shown the same frame for a second."""
        since = [self.camera.board.virtual_ticks, None]

        def quiet():
            sequence, now = self.camera._frame['state']['sequence'], self.camera.board.virtual_ticks
            if sequence != since[1]:
                since[:] = now, sequence
            return (now - since[0]) / TIMER_HZ >= 1

        _until(self.camera, quiet, 15, 'the LCD to show one frame for a second')
        return self.look()


def _threads(camera):
    """The kernel's created-thread list: {block address: (name, priority, stack start, stack end)}."""
    first = thread = camera.u32(THREAD_LIST)
    found = {}
    while True:
        words = struct.unpack('<36I', camera.read(thread, 0x90))
        assert words[0] == 0x54485244, f'no thread at {thread:#x}'
        name = camera.read(words[10], 16) if words[10] < 0x08000000 else b''
        printable = bytearray()
        for character in name:
            if not 32 <= character <= 126:
                break
            printable.append(character)
        found[thread] = (printable.decode().strip() or '?', words[11], words[3], words[4])
        thread = words[35]
        if thread == first:
            assert len(found) == camera.u32(THREAD_COUNT)
            return found


def _check_running(camera, threads):
    """The kernel's word for each core is the thread whose stack that core uses (outside an interrupt)."""
    agree = 0
    for core, cpu in enumerate(camera.board.cpus):
        _name, _priority, start, end = threads[camera.u32(RUNNING + 4 * core)]
        agree += start <= cpu.reg_read(registers.SP) <= end + 1
    return agree


def _hold(camera, lcd):
    """Hold DRIVE until the report's page opens; the LCD's picture just before, and the finished report's files."""
    visible, state = camera.symbols['report_visible'], nav.local_symbol(camera, 'report_state')
    camera.set_input('drive_delete_button', 'pressed', edge=True)
    start, before = camera.board.virtual_ticks, None
    while not camera.word(visible):
        before = lcd.look()
        assert (camera.board.virtual_ticks - start) / TIMER_HZ < 3, 'the report did not open'
        camera._run(STEP)
    camera.set_input('drive_delete_button', 'released', edge=False)
    _until(camera, lambda: camera.word(state) != 1, 20, 'the report to be saved')
    assert camera.word(state) == 2, f'report state {camera.word(state)}'
    name = bytes(camera.read(nav.local_symbol(camera, 'report_filename'), 13)).split(b'\0')[0].decode()
    archive = camera.card_file(f'FUJIMOD/REPORTS/{name}')
    with tarfile.open(fileobj=io.BytesIO(archive)) as tar:
        files = {member.name: tar.extractfile(member).read() for member in tar}
    return before, name, files


def _check_identity(camera, files):
    build = camera.card.build
    entry = firmware_registry.load(json.loads((build / 'manifest.json').read_text())['target'])
    sources = json.loads((build.parent / 'sources.json').read_text())
    for name in ('manifest.json', 'state.json'):
        document = json.loads(files[name])
        wanted = dict(firmware=entry['id'], camera=entry['model'], firmware_version=entry['version'],
                      commit=sources['git_head'], dirty=sources['dirty'])
        assert {key: document.get(key) for key in wanted} == wanted, (name, document)
        assert document['build'].startswith(document['mod_version'] + '-')
    return json.loads(files['manifest.json']), json.loads(files['state.json'])


def _check_tasks(text, threads, after):
    """The report lists the kernel's threads. A priority is the one before or after the report: it is not
    fixed (seen: usb at 8 on the Focal page and at 11, its usual one, in the report)."""
    _title, _headings, *rows, total = text.splitlines()
    assert total == f'{len(threads)} of {len(threads)} tasks', total
    listed, cores = [], set()
    for row in rows:
        name, (_state, priority, core, _pointer, start, end) = row[:17].strip(), row[17:].split()
        listed.append((name, int(priority), int(start, 16), int(end, 16)))
        cores |= {core} - {'-'}
    kernel = [(name, {priority, after[block][1]}, start, end) for block, (name, priority, start, end) in threads.items()]
    differ = [(row, thread) for row, thread in zip(listed, kernel)
              if (row[0], *row[2:]) != (thread[0], *thread[2:]) or row[1] not in thread[1]]
    assert not differ, f'(name, priority, stack start, stack end) in the report and in the kernel: {differ}'
    assert cores == {'0', '1', '2', '3'}, cores


def _report(camera, guide, screen):
    lcd = Lcd(camera)
    lcd.still()
    threads = _threads(camera)
    with guide.step(f'Hold the DRIVE button on {screen}: a report is saved'):
        before, name, files = _hold(camera, lcd)
    after = _threads(camera)
    manifest, state = _check_identity(camera, files)
    assert manifest['picture'] == 'complete', manifest['picture']
    picture = files['screen.bmp']
    assert picture[:2] == b'BM' and len(picture) == 66 + WIDTH * HEIGHT * 2
    differ = sum(a != b for a, b in zip(struct.iter_unpack('<H', picture[66:]), struct.iter_unpack('<H', _rgb565(before))))
    assert not differ, f'{differ} of {WIDTH * HEIGHT} pixels of {name} are not what the LCD showed on {screen}'
    assert len(set(struct.unpack(f'<{WIDTH * HEIGHT}H', picture[66:]))) > 8, 'the picture is empty'
    _check_tasks(files['tasks-threadx.txt'].decode(), threads, after)
    assert 'logs/text-ring.bin' not in files
    assert [row['path'] for row in manifest['unavailable']] == ['logs/text-ring.bin']
    assert {row['path']: row['bytes'] for row in manifest['files']} == {
        path: len(data) for path, data in files.items() if path != 'manifest.json'}
    assert state['uptime_ms'] > 0 and state['stock_heap_room'] > 0 and len(state['ui_requests']) == 2
    log = [row for row in struct.iter_unpack('<4I', files['fujimod-log.bin']) if row[0]]
    assert log and all(row[1] < 0x8000 for row in log), 'messages that are no keys are in the key log'
    # The page is on the LCD, and DISP/BACK puts the screen from before back.
    assert lcd.still() != before, "the report's page is not on the LCD"
    with guide.step('Press DISP/BACK: the page closes and the screen from before is back'):
        _tap(camera, 'display_back_button')
        _until(camera, lambda: not camera.word(camera.symbols['report_visible']), 3, 'the report to close')
    return before, lcd, state, name


@walkthrough("A report from the shooting screen has that screen's picture, every task and the build's identity",
             role='test')
def shooting_screen(camera, guide):
    _run(camera, 5.0)                   # stock takes the scene's name and the date off by itself
    before, lcd, state, first = _report(camera, guide, 'the shooting screen')
    assert lcd.still() == before, 'the shooting screen is not back on the LCD'
    assert state['menu']['open'] == 0 and state['ui_mode'] == 3, state
    # Outside an interrupt a core is on its thread's stack: look a few times.
    threads = _threads(camera)
    agree = []
    for _ in range(8):
        agree.append(_check_running(camera, threads))
        camera._run(1_300_000)
    assert max(agree) >= 3, agree
    with guide.step('Hold the DRIVE button again: the second report has its own name and the screen, not the first QR code'):
        before, name, files = _hold(camera, lcd)
    assert name != first, "the second report has the first one's name"
    assert files['screen.bmp'][66:] == _rgb565(before), f"{name} does not show the shooting screen"


@walkthrough("A report from a Focal page has the page's picture, and DISP/BACK closes the report, not the page",
             role='test')
def focal_page(camera, guide):
    nav.open_page(camera)
    before, lcd, _state, _name = _report(camera, guide, 'a Focal page')
    assert nav.page_open(camera), 'DISP/BACK closed the Focal page under the report'
    assert lcd.still() == before, 'the Focal page is not back on the LCD'
    nav.close_page(camera)


@walkthrough("A report from a list of stock's menu has the list's picture and names its table", role='test')
def stock_list(camera, guide):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, 'SET UP'))
    nav.enter_group(camera, 'CONNECTION SETTING')
    group, = [label for label in nav.row_labels(camera) if label.startswith('PC AUTO SAVE')]
    nav.enter_group(camera, group)
    nav.goto_index(camera, 0)
    node = camera.catalog.data['observation']['menu_node']

    def listed():
        table = camera.u32(node)
        return (not nav.page_open(camera) and camera.menu_open() and table
                and struct.unpack('<H', camera.read(table + 4, 2))[0] == UI_SETP_PC_AUTO_SAVE_SETTING)

    _tap(camera, 'menu_ok_button')
    _until(camera, listed, 12, "stock's PC AUTO SAVE SETTING list")
    _run(camera, 3.0)                   # stock's last present of the list comes 1.8 s after the hand-over's last key
    table = camera.u32(node)
    before, lcd, state, _name = _report(camera, guide, "a list of stock's menu")
    assert state['menu'] == dict(open=1, table=f'{table:#010x}', row=0, mod_status=0), state['menu']
    assert lcd.still() == before and listed(), "stock's list is not back on the LCD"
