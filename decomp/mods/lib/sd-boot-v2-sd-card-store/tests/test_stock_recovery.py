"""Exercise the release store's stock X70 FAT32 requests across loss of RAM."""

from contextlib import contextmanager
import struct

import pytest

from tools.emulator.fixtures.x70_110_storage import X70StorageFixture
from tools.emulator.prepare.harness import FirmwareHarness


DIRECTORY = "FUJIMOD/SYSTEM/X70-110"
TARGET = "STATE.JSN"
STAGING = "STATE.JS~"
OLD = b"old" * 701
NEW = b"new" * 521

# X70 1.10 Cardio mode-1 open, write, finalize/close and request dispatch.
OPEN = 0x9968DC
READ = 0x996990
WRITE = 0x9969F0
CLOSE = 0x996A50
SEND = 0x99A920
DELETE = 0x996BFC
OPEN_HANDLER = 0x98B818
FIND_FIRST_HANDLER = 0x998618
NOT_FOUND = 6
DIRECTORY_END = 0x10A


@contextmanager
def mounted(files=None, *, medium=None):
    harness = FirmwareHarness(
        firmware="x70-110",
        sections=("kernel0", "section4"),
        ram_fixture=((0xCC74C0, struct.pack("<2I", 0x60880, 0xF0860)),),
    )
    try:
        yield X70StorageFixture(harness, files or {}, medium=medium)
    finally:
        harness.board.close()


def stock_path(name):
    return b"C:\\" + DIRECTORY.replace("/", "\\").encode("ascii") + b"\\" + name.encode("ascii")


def request(storage, entry, args):
    result = storage.call(entry, args)
    storage.pump()
    return result


def open_path(storage, name, mode):
    path = storage.h.alloc(48, data=stock_path(name) + b"\0")
    token = request(storage, OPEN, (0, path, mode))
    response = storage.calls[-1]
    assert response["entry"] == OPEN_HANDLER
    return token, response["return_value"]


def write_file(storage, name, payload, *, stop_after="close"):
    token, status = open_path(storage, name, 1)
    assert token > 0 and status == 0
    if stop_after == "open":
        return
    data = storage.h.alloc(len(payload), data=payload, align=32)
    assert request(storage, WRITE, (0, token, len(payload), data)) == 0
    assert storage.calls[-1]["return_value"] == 0
    if stop_after != "write":
        assert request(storage, CLOSE, (0, token, 0, 0)) == 0
        assert storage.calls[-1]["return_value"] == 0


def find_first(storage, name):
    # The same find-first request, filter and lifetime as x70_directory_first.
    details = storage.h.alloc(104)
    folder, filename = stock_path(name).rsplit(b"\\", 1)
    payload = storage.h.alloc(60, data=struct.pack("<II32s16sI", 0, details, folder, filename, 0))
    command = storage.h.alloc(12, data=struct.pack("<HBBII", 0x2C06, 7, 0x69, 60, payload))
    assert request(storage, SEND, (command,)) == 0
    response = storage.calls[-1]
    assert response["entry"] == FIND_FIRST_HANDLER
    return response["return_value"]


def read_open_status(storage, name):
    token, status = open_path(storage, name, 0)
    if status == 0:
        assert request(storage, CLOSE, (0, token, 0, 0)) == 0
    return status


def raw_find_parent(storage, folder):
    # FM_Cardio_listAll uses these filesystem calls to resolve the parent
    # before scanning its entries. Keep the raw status before translation.
    path = storage.h.alloc(48, data=folder + b"\\STATE.JS~\0")
    directory_request = storage.h.alloc(0x88)
    assert storage.call(0x99E0FC, (path, directory_request, 1, 0)) == 0
    return storage.call(0x99F210, (directory_request,))


def verify_file(storage, name, expected):
    token, status = open_path(storage, name, 0)
    assert status == 0
    output = storage.h.alloc(len(expected) + 1, data=b"\xff" * (len(expected) + 1), align=32)
    assert request(storage, READ, (0, token, len(expected) + 1, output)) == 0
    assert storage.h.read(output, len(expected) + 1) == expected + b"\xff"
    assert request(storage, CLOSE, (0, token, 0, 0)) == 0


@pytest.mark.parametrize(
    ("file", "cut_after", "target", "staging"),
    [
        (STAGING, "open", OLD, None),
        (STAGING, "write", OLD, None),
        (STAGING, "close", OLD, NEW),
        (STAGING, "verify", OLD, NEW),
        (TARGET, "open", None, NEW),
        (TARGET, "write", None, NEW),
        (TARGET, "close", NEW, NEW),
        (TARGET, "verify", NEW, NEW),
        (TARGET, "retire", NEW, None),
    ],
)
def test_visible_files_after_stock_write_steps(file, cut_after, target, staging):
    """Cut after a stock request completes, retaining only physical sectors."""
    with mounted({f"{DIRECTORY}/{TARGET}": OLD}) as storage:
        if file == TARGET:
            write_file(storage, STAGING, NEW)
            verify_file(storage, STAGING, NEW)
        write_file(storage, file, NEW, stop_after=cut_after)
        if cut_after in ("verify", "retire"):
            verify_file(storage, file, NEW)
        if cut_after == "retire":
            path = storage.h.alloc(48, data=stock_path(STAGING) + b"\0")
            request(storage, DELETE, (0, path))
            assert storage.calls[-1]["return_value"] == 0
        medium = storage.card.medium()
    with mounted(medium=medium) as rebooted:
        actual = rebooted.files()
        assert actual.get(f"{DIRECTORY}/{TARGET}") == target
        assert actual.get(f"{DIRECTORY}/{STAGING}") == staging


@pytest.mark.parametrize("lookup", [find_first, read_open_status], ids=["find-first", "file-open"])
def test_recovery_lookup_reports_durable_staging_as_absent_on_sd_read_error(lookup):
    """An existing record after a cut and an absent record have the same status."""
    with mounted({f"{DIRECTORY}/{TARGET}": OLD}) as storage:
        write_file(storage, STAGING, NEW)
        write_file(storage, TARGET, NEW, stop_after="write")
        medium = storage.card.medium()

    with mounted(medium=medium) as rebooted:
        assert rebooted.files() == {f"{DIRECTORY}/{STAGING}": NEW}
        assert lookup(rebooted, TARGET) == NOT_FOUND
        assert lookup(rebooted, STAGING) == 0

    with mounted(medium=medium) as rebooted:
        # The root is needed to resolve this path. Keep failing its read
        # until stock runs out of retries rather than supplying a status.
        root_sector = rebooted.geometry["data_start"]
        rebooted.inject_data_error("read", sector=root_sector, occurrences=16)
        assert lookup(rebooted, STAGING) == NOT_FOUND
        assert len(rebooted.fault_history()) == 4
        assert all(fault["sector"] == root_sector for fault in rebooted.fault_history())
        assert rebooted.files() == {f"{DIRECTORY}/{STAGING}": NEW}


def test_raw_parent_lookup_also_loses_the_directory_read_error():
    with mounted({f"{DIRECTORY}/{STAGING}": NEW}) as storage:
        folder, _ = stock_path(STAGING).rsplit(b"\\", 1)
        assert raw_find_parent(storage, b"C:\\MISSING") == DIRECTORY_END
        assert raw_find_parent(storage, folder) == 0
        medium = storage.card.medium()

    with mounted(medium=medium) as rebooted:
        root_sector = rebooted.geometry["data_start"]
        rebooted.inject_data_error("read", sector=root_sector, occurrences=16)
        assert raw_find_parent(rebooted, folder) == DIRECTORY_END
        assert len(rebooted.fault_history()) == 4
        assert all(fault["sector"] == root_sector for fault in rebooted.fault_history())
