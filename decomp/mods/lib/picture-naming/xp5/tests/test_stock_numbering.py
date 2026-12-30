"""The folder supply on stock's own picture numbering, X-S20 3.30.

../folder.c is built for this computer (stock/stock.c), and each stock function it calls runs the stock code. The check asks for names
as stock's tasks do (the count before the exposure, the path, the numbers it leaves, the created file) and keeps
its own list of the files on the SD card. No name may come twice and no folder number may get two folders.

Replaced in the stock code: the mutex, the write of the remembered numbers to the configuration, one diagnostic event
and the free space of the SD card. What stock's scan of an SD card leaves in memory is written by insert().

FM_NUMBERING_TRIALS sets the number of random runs; the committed number keeps the check short."""
import ctypes
import json
import os
import random
import struct
from pathlib import Path

import pytest

from fujimod.emulator.aarch64_harness import Aarch64DriverHarness, Aarch64Image, Aarch64Inputs
from tools import firmware_registry
from tools.ctest.ninja import HostBuilder, HostHeader, HostLink, HostObject

pytestmark = pytest.mark.firmware("xs20-330")

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[5]
TARGET = json.loads((ROOT / "decomp/mods/targets/xs20-330.json").read_text())
SERIES = int(TARGET["still_series_number"], 0)
PREFIX = int(TARGET["still_prefix"], 0)
NUMBERS, CREATED = int(TARGET["dcf_numbers"], 0), int(TARGET["dcf_created"], 0)

VOLUME_INFO, PATH, COUNT, SET = 0x01101520, 0x01101B68, 0x014F21EC, 0x011292F4
REMEMBER_FILE, RECORD_FILE = 0x01129398, 0x0112A04C     # when a file is handed over; when it is created
HIGHEST, FOLDERS = 0x01EB4158, 0x01EB01F0
DRIVE_STATE, DRIVE_READY = 0x01BC3ED8, 4
RAM, SCRATCH = (0x01C80000, 0x02900000), (0x30000000, 0x30001000)
BUSY = 1

BUFFER = SCRATCH[0] + 0x100
TEXT = SCRATCH[0] + 0x200


def record(number, file, characters):
    return struct.pack("<HH5sx", number, file, characters.encode())


def fields(data):
    number, file, characters = struct.unpack_from("<HH5s", data)
    return number, file, characters.decode("latin1")


@pytest.fixture(scope="module")
def library():
    names = {"DCF_NUMBERS": "dcf_numbers", "DCF_CREATED": "dcf_created", "MOVIE_RECORD_STATE": "&movie_state",
             "STILL_PREFIX": PREFIX, "STILL_SERIES_NUMBER": SERIES}
    header = HostHeader("picture_naming_xp5_target.generated.h",
                        "#include <stdint.h>\nextern uint8_t dcf_numbers[], dcf_created[];\nextern uint8_t movie_state;\n"
                        + "".join(f"#define PICTURE_NAMING_XP5_{name} {value}\n" for name, value in names.items()))
    includes = (header, HERE / "stock", HERE / "../../../event/include")
    flags = ("-std=gnu11", "-fPIC", "-Wall", "-Wextra", "-Werror")
    return HostBuilder(ROOT).build_library(HostLink("picture-naming-xp5-numbering", (
        HostObject(HERE / "stock/stock.c", flags=flags, includes=includes),)))


@pytest.fixture(scope="module")
def inputs():
    def ready(address, data):
        data = bytearray(data)
        if address <= DRIVE_STATE < address + len(data):
            data[DRIVE_STATE - address] = DRIVE_READY
        return bytes(data)
    regions = firmware_registry.mapped_regions(firmware_registry.load("xs20-330"))
    return Aarch64Inputs(tuple(Aarch64Image(f"r{index}", address, ready(address, data))
                               for index, (address, data) in enumerate(regions)),
                         stack=(0x38000000, 0x38040000), stack_pointer=0x38030000, return_address=0x39000000,
                         scratch=(0x3A000000, 0x3A010000))


class Camera:
    """Stock's numbering with the provider in front of it. sd_card: {(folder number, characters): highest file}."""

    def __init__(self, library, inputs, *, continuous=True, sd_card=None, last=(100, 0), stored="_FUJI"):
        self.host = ctypes.CDLL(str(library), mode=ctypes.RTLD_LOCAL)
        self.stock = Aarch64DriverHarness(
            inputs, ram_fixture=[(RAM[0], bytes(RAM[1] - RAM[0])), (SCRATCH[0], bytes(SCRATCH[1] - SCRATCH[0]))],
            reusable=True).__enter__()
        self.allowed = [inputs.stack, SCRATCH, RAM]
        for address, label in ((0x014C616C, "mutex lock"), (0x014C61CC, "mutex unlock"),
                               (0x01103050, "remember the numbers"), (0x014D5E08, "diagnostic event"),
                               (0x01123A1C, "free space")):
            self.stock.stub(address, label=label)
        self.on, self.today, self.stored = True, "_1225", stored
        self.continuous, self.last = continuous, list(last)
        self.between = lambda: None                     # another task's step, between any two calls of the provider
        self.picture = ctypes.create_string_buffer(0x8000)
        self.tearing_down = False
        self.pending = []                               # named, not created yet
        self.connect()
        self.start(dict(sd_card or {}))

    def close(self):
        self.stock.__exit__(None, None, None)

    def write(self, address, data):
        self.stock.board.write_memory(address, bytes(data))

    def read(self, address, size):
        return bytes(self.stock.board.read_memory(address, size))

    def call(self, address, *arguments):
        result = self.stock.call(address, args=arguments, max_instructions=400000, allowed_stores=self.allowed)
        assert not result.get("failure"), result["failure"]
        self.copy_numbers()
        return result["return_value"] & 0xFFFFFFFF

    def copy_numbers(self):
        for name, address, size in (("dcf_numbers", NUMBERS, 24), ("dcf_created", CREATED, 30)):
            ctypes.memmove(ctypes.addressof(ctypes.c_uint8.in_dll(self.host, name)), self.read(address, size), size)

    def connect(self):
        U, P = ctypes.c_uint32, ctypes.c_void_p

        def volume_info(volume, query, answer):
            self.between()
            result = self.call(VOLUME_INFO, volume, query, BUFFER)
            if not result:
                ctypes.memmove(answer, self.read(BUFFER, 10), 10)
            self.between()
            return result

        def path(volume, prefix, answer):
            self.between()
            self.write(TEXT, bytes(0x40))
            result = self.call(PATH, volume, 0, TEXT)
            ctypes.memmove(answer, self.read(TEXT, 0x30), 0x30)
            return result

        def set_characters(characters):
            self.between()
            if not self.tearing_down:
                assert self.teardown() == BUSY, "TEARDOWN may not end while a task sets the characters"
                self.host.start()
            self.write(BUFFER, ctypes.string_at(characters, 5))
            self.call(SET, BUFFER)
            self.between()

        def save_entry(picture):
            self.answer = ctypes.create_string_buffer(0x30)
            self.error = self.host.name_file(ctypes.c_void_p(picture + PREFIX), self.answer)

        def requested(characters):
            if self.on:
                ctypes.memmove(characters, self.today.encode(), 5)
            return self.on

        self.kept = [ctypes.CFUNCTYPE(ctypes.c_int32, U, U, P)(volume_info), ctypes.CFUNCTYPE(U, U, P, P)(path),
                     ctypes.CFUNCTYPE(None, P)(set_characters), ctypes.CFUNCTYPE(None, P)(save_entry),
                     ctypes.CFUNCTYPE(U, U, U)(lambda volume, reserve: self.call(COUNT, volume, reserve)),
                     ctypes.CFUNCTYPE(U, P)(requested)]
        table = (P * len(self.kept)).in_dll(self.host, "stock")
        for index, function in enumerate(self.kept):
            table[index] = ctypes.cast(function, P).value

    # What the camera's owner does.
    def start(self, sd_card=None):
        """A start: the remembered numbers, the characters stock has stored, then the SD card."""
        self.write(NUMBERS, record(*self.last, self.stored)[:9] + b"DSCF" + bytes(3)
                   + struct.pack("<IHH", self.continuous, 1, 0))
        self.host.power_on()
        self.insert(self.sd_card if sd_card is None else sd_card)

    def insert(self, sd_card):
        """What stock's scan leaves: each folder, and the highest one with its highest file."""
        self.sd_card = sd_card
        self.write(FOLDERS, bytes(0x1518))
        for number, characters in sd_card:
            self.write(FOLDERS + (number - 100) * 6, b"\1" + characters.encode())
        newest = max(sd_card, default=None)
        data = record(newest[0], sd_card[newest], newest[1]) if newest else bytes(10)
        self.write(HIGHEST, data)
        self.write(CREATED, data)
        self.write(NUMBERS + 0x16, bytes(2))            # the numbers are no longer those of this SD card
        self.copy_numbers()

    def select_folder(self, characters):
        self.stored = characters
        self.write(BUFFER, characters.encode())
        self.call(SET, BUFFER)

    def frame_no(self, continuous):
        self.continuous = continuous
        self.write(NUMBERS + 0x10, struct.pack("<I", continuous))

    def teardown(self):
        stop = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_void_p).in_dll(self.host, "teardown")
        outer, self.tearing_down = self.tearing_down, True
        answer = stop(None)
        self.tearing_down = outer
        return answer

    # What stock's tasks do for a file.
    def left(self):
        return self.host.count_files(0)

    def name(self, series=0, movie=None):
        """The path of the next file, or None when stock refuses."""
        ctypes.c_uint8.in_dll(self.host, "movie_state").value = movie or 0
        if movie is None:
            struct.pack_into("<H", self.picture, SERIES, series)
            self.host.name_still(self.picture)
        else:
            self.answer = ctypes.create_string_buffer(0x30)
            self.error = self.host.name_file(None, self.answer)
        return None if self.error else self.answer.value.decode()

    def save(self, path, extension=".JPG", *, later=False):
        """Take the file into stock's numbers and create it, or leave the creating for create(). The checks against
        the SD card are here."""
        number, characters, file = int(path[8:11]), path[11:16], int(path[21:25])
        same_number = [folder for folder in self.sd_card if folder[0] == number]
        assert same_number in ([], [(number, characters)]), f"two folders with one number: {path}, {self.sd_card}"
        assert file > self.sd_card.get((number, characters), 0), f"a name that exists: {path}, {self.sd_card}"
        self.sd_card[number, characters] = file
        self.between()
        self.write(TEXT, (path + extension).encode() + b"\0")
        assert self.call(REMEMBER_FILE, TEXT, 1, 0, 0) == 0
        self.last = list(fields(self.read(NUMBERS, 10))[:2])
        self.pending.append(path + extension)
        if not later:
            self.create()

    def create(self, count=None):
        """What the file task does, in the order of the names."""
        for path in self.pending[:count]:
            self.between()
            self.write(TEXT, path.encode() + b"\0")
            assert self.call(RECORD_FILE, 0, TEXT, 1) == 0
        del self.pending[:count]
        self.between()

    def shot(self, **kind):
        """One file: 'folder/file', or None when the SD card is full."""
        left = self.left()
        path = self.name(**kind)
        assert (path is None) == (left == 0), f"{left} left, but {path}"
        if path is None:
            return None
        self.save(path)
        return path[8:16] + "/" + path[21:25]

    def burst(self, count, midnight_after=None):
        names = []
        for index in range(1, count + 1):
            names.append(self.shot(series=index))
            if index == midnight_after:
                self.today = "_1226"
        return names


@pytest.fixture
def camera(library, inputs):
    cameras = []

    def make(**options):
        cameras.append(Camera(library, inputs, **options))
        return cameras[-1]
    yield make
    for made in cameras:
        made.close()


both = pytest.mark.parametrize("continuous", (True, False), ids=("continuous", "renew"))


@both
def test_a_folder_for_each_day_and_stock_s_own_when_off(camera, continuous):
    it = camera(continuous=continuous, last=(100, 5), sd_card={(100, "_FUJI"): 5})
    it.on = False
    assert it.shot() == "100_FUJI/0006"
    it.on = True
    assert [it.shot(), it.shot()] == ["101_1225/0001", "101_1225/0002"]
    it.today = "_1226"
    assert [it.shot(), it.shot()] == ["102_1226/0001", "102_1226/0002"]
    it.start()
    assert it.shot() == "102_1226/0003"
    it.on = False
    assert [it.shot(), it.shot()] == ["103_FUJI/0001", "103_FUJI/0002"]


@both
def test_teardown_gives_stock_s_characters_back(camera, continuous):
    it = camera(continuous=continuous, stored="_ABCD")
    assert it.shot() == "100_1225/0001"
    assert it.teardown() == 0
    assert fields(it.read(NUMBERS, 10))[2] == "_ABCD"
    assert it.shot() == "101_ABCD/0001"


@both
def test_select_folder_while_the_feature_is_on(camera, continuous):
    it = camera(continuous=continuous)
    assert it.shot() == "100_1225/0001"
    it.select_folder("_ABCD")
    assert it.shot() == "100_1225/0002"
    it.on = False
    assert it.shot() == "101_ABCD/0001"
    it.on = True
    assert it.shot() == "102_1225/0001"
    it.select_folder("_EFGH")
    it.on = False
    assert it.shot() == "103_EFGH/0001"


@both
def test_a_burst_over_midnight_stays_in_its_folder_also_past_9999(camera, continuous):
    it = camera(continuous=continuous, last=(101, 9996), sd_card={(101, "_1225"): 9996})
    assert it.burst(5, midnight_after=2) == [
        "101_1225/9997", "101_1225/9998", "101_1225/9999", "102_1225/0001", "102_1225/0002"]
    assert it.burst(2) == ["103_1226/0001", "103_1226/0002"]


@both
def test_the_step_to_folder_999_inside_a_burst(camera, continuous):
    it = camera(continuous=continuous, last=(998, 9998), sd_card={(998, "_1225"): 9998})
    assert it.burst(4, midnight_after=1) == ["998_1225/9999", "999_1225/0001", "999_1225/0002", "999_1225/0003"]
    # Another day fills the last folder too, also after a start.
    assert it.shot() == "999_1225/0004"
    it.start()
    assert it.burst(2) == ["999_1225/0005", "999_1225/0006"]


@both
def test_a_full_sd_card_is_still_reported_full(camera, continuous):
    full = {(999, "_1225"): 9998}
    it = camera(continuous=continuous, last=(999, 9998), sd_card=full)
    assert it.left() == 1
    assert it.burst(3) == ["999_1225/9999", None, None]
    for today in ("_1225", "_1226"):
        it.today = today
        it.start()
        assert it.left() == 0 and it.shot() is None


@both
def test_room_in_folder_999_after_a_start(camera, continuous):
    """Stock's own characters find no number there, although the folder has room."""
    it = camera(continuous=continuous, last=(999, 20), sd_card={(999, "_1225"): 20})
    it.on = False
    assert it.left() == 0 and it.shot() is None
    it.on = True
    assert it.left() > 0 and it.shot() == "999_1225/0021"


@both
def test_no_picture_is_taken_and_then_refused_when_the_feature_goes_off(camera, continuous):
    """In folder 999 stock counts with the characters in use, so they stay until a start or another SD card."""
    it = camera(continuous=continuous, last=(998, 9999), sd_card={(998, "_1225"): 9999})
    assert it.shot() == "999_1225/0001"
    it.on = False
    assert [it.shot(), it.shot()] == ["999_1225/0002", "999_1225/0003"]
    it.start()
    assert it.left() == 0 and it.shot() is None
    it.on = True
    assert it.shot() == "999_1225/0004"
    it.on = False
    it.insert({(999, "_FUJI"): 5})
    assert it.shot() == "999_FUJI/0006"


@both
def test_numbers_that_go_on_from_folder_999_of_another_sd_card(camera, continuous):
    it = camera(continuous=continuous, last=(999, 20), sd_card={(999, "_1225"): 20})
    assert it.shot() == "999_1225/0021"
    it.insert({(105, "_1225"): 7})
    it.today = "_1226"
    assert it.shot() == ("999_1226/0022" if continuous else "106_1226/0001")
    it.on = False
    assert it.shot() == ("999_1226/0023" if continuous else "107_FUJI/0001")


@both
def test_sd_card_swap(camera, continuous):
    it = camera(continuous=continuous, last=(105, 7), sd_card={(105, "_1225"): 7})
    first = it.sd_card
    assert it.shot() == "105_1225/0008"
    it.insert({(110, "_FUJI"): 3})
    assert [it.shot(), it.shot()] == ["111_1225/0001", "111_1225/0002"]
    it.insert(first)
    assert it.shot() == ("111_1225/0003" if continuous else "105_1225/0009")


@both
def test_a_movie_over_midnight_keeps_its_folder(camera, continuous):
    """Every state of stock's movie recorder. No split movie was recorded; stock names a later part in state 3."""
    it = camera(continuous=continuous, last=(101, 9998), sd_card={(101, "_1225"): 9998})
    assert it.shot(movie=2) == "101_1225/9999"
    it.today = "_1226"
    for state, name in ((3, "102_1225/0001"), (4, "102_1225/0002"), (5, "102_1225/0003")):
        assert it.shot(movie=state) == name
    assert it.shot(movie=1) == "102_1225/0004"          # not preparing yet: left to stock
    assert it.shot(movie=2) == "103_1226/0001"


def test_midnight_while_a_new_folder_is_not_created_yet(camera):
    """Folder 102 is named and waits for the file task. Its number must not go to the next day's folder."""
    it = camera(last=(101, 9999), sd_card={(101, "_1225"): 9999})
    it.save(it.name(), later=True)
    assert max(it.sd_card) == (102, "_1225")
    it.today = "_1226"
    path = it.name()
    assert path[8:] == "102_1225\\DSCF0002"
    it.save(path, later=True)
    assert it.teardown() == BUSY
    it.host.start()
    it.create()
    assert it.shot() == "103_1226/0001"


def random_sd_card(random_, top):
    sd_card, number = {}, random_.randint(100, min(999, top + 2))
    for _ in range(random_.randrange(4)):
        if number <= 999:
            sd_card[number, random_.choice(("_FUJI", "_1225", "_1226", "ABCDE"))] = random_.choice((1, 50, 9997, 9999))
        number += random_.choice((1, 1, 3))
    return sd_card


TRIALS = int(os.environ.get("FM_NUMBERING_TRIALS", "4"))


@pytest.mark.parametrize("seed", range(TRIALS))
def test_random_use(camera, seed):
    """Pictures, bursts and movies with day changes, starts, SD card swaps, OFF and ON, FRAME NO. and TEARDOWN, while
    stock's other tasks count, the date and the setting change and TEARDOWN comes between any two steps of a picture. Files
    may wait for the file task while the next ones are named."""
    random_ = random.Random(seed)
    top = random_.choice((100, 130, 997))
    sd_cards = [random_sd_card(random_, top) for _ in range(3)]
    it = camera(continuous=bool(random_.randrange(2)), last=(random_.randint(100, 999), random_.randint(1, 9999)),
                sd_card=sd_cards[0])
    day, busy = 25, False

    def next_day():
        nonlocal day
        day += 1
        it.today = f"_12{day:02}" if day < 32 else f"_01{day - 31:02}"

    def between():
        nonlocal busy
        if busy:
            return
        busy = True
        event = random_.random()
        if event < .15:
            it.host.count_files(1)
        elif event < .2:
            next_day()
        elif event < .24:
            it.on = not it.on
        elif event < .26:
            it.teardown()
            it.host.start()
        busy = False

    pictures = 0
    for _ in range(40):
        event = random_.random()
        if event >= .75:
            it.create()
        if event < .65:
            it.between = between
            left = it.left()
            files = random_.choice((1, 1, 1, 5))
            movie = random_.random() < .15
            for index in range(1, files + 1):
                path = it.name(movie=2 if index == 1 else 3) if movie else it.name(series=0 if files == 1 else index)
                if path is None:
                    assert left == 0 or index > 1, f"a picture without a name: {left}, {it.sd_card}, {it.last}"
                    break
                it.save(path, later=random_.random() < .5)
                pictures += 1
                if random_.random() < .3:
                    it.create(1)
            it.between = lambda: None
            if path is None:
                assert max(max(it.sd_card, default=(0,))[0], it.last[0]) == 999, (left, it.sd_card, it.last)
                it.create()
                it.insert(random_.choice(sd_cards))
        elif event < .75:
            next_day()
        elif event < .83:
            it.insert(random_.choice(sd_cards))
        elif event < .9:
            it.start()
        elif event < .94:
            it.on = not it.on
        elif event < .97:
            assert it.teardown() == 0
            it.host.start()
        else:
            it.frame_no(not it.continuous)
    assert pictures > 10
