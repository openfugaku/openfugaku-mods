"""Host tests for completion events emitted by the real queue over the EXR II requests."""
from pathlib import Path
import subprocess
import tempfile
import unittest

LIB = Path(__file__).resolve().parents[1]
HOST = LIB / "tests" / "host"


class HostCardio(unittest.TestCase):
    flags = ()

    @classmethod
    def setUpClass(cls):
        cls._temporary = tempfile.TemporaryDirectory(prefix="cardio-host-")
        cls.executable = Path(cls._temporary.name) / "cardio-host"
        subprocess.run(
            [
                "cc",
                "-std=gnu11",
                "-Wall",
                "-Wextra",
                "-Werror",
                "-Wno-unused-function",
                *cls.flags,
                "-I", str(HOST),
                "-I", str(LIB / "include"),
                "-I", str(LIB / "exr2" / "include"),
                "-I", str(LIB.parent / "cardio-job-engine" / "include"),
                "-I", str(LIB.parent / "event" / "include"),
                "-I", str(LIB.parent / "directory" / "include"),
                *map(str, sorted(LIB.glob("fm_cardio_*.c"))),
                str(LIB / "camera" / "requests.c"),
                str(LIB / "exr2" / "listing.c"),
                str(LIB / "exr2" / "stock-busy" / "stock_busy.c"),
                str(LIB / "exr2" / "reported-writes" / "reported_writes.c"),
                str(LIB / "exr2" / "unheld-close" / "unheld_close.c"),
                str(HOST / "cardio.c"),
                "-o", str(cls.executable),
            ],
            check=True,
        )

    @classmethod
    def tearDownClass(cls):
        cls._temporary.cleanup()

    def run_case(self, name):
        subprocess.run([str(self.executable), name], check=True)


class CardioCompletionEvents(HostCardio):
    def test_success_event_contains_finished_job(self):
        self.run_case("success")

    def test_failure_event_contains_failed_job_and_status(self):
        self.run_case("failure")

    def test_late_abandoned_request_emits_queue_release_event(self):
        self.run_case("abandoned")

    def test_expired_hold_emits_only_once(self):
        self.run_case("hold-timeout")

    def test_stream_cancels_recovers_and_allows_another_job_between_writes(self):
        self.run_case("stream")

    def test_read_stream_yields_and_closes_without_reopening(self):
        self.run_case("read-stream")

    def test_read_stream_short_inline_error_and_removal(self):
        self.run_case("read-failures")

    def test_read_stream_late_callbacks_cannot_park_or_complete_a_new_job(self):
        self.run_case("read-timeout")

    def test_orphan_read_and_open_cannot_close_a_replacement_sd_card_handle(self):
        self.run_case("read-replacement")

    def test_mount_binding_distinguishes_absence_swap_and_write_refusal(self):
        self.run_case("medium-binding")


class SensedPresence(HostCardio):
    def test_polled_presence(self):
        self.run_case("sensed-polled")

    def test_physical_removal_already_reported(self):
        self.run_case("sensed-edges")


if __name__ == "__main__":
    unittest.main()
