"""Host tests for lib/cardio's guarded Cortex-A7 SD card switches, on the real sources.
"""
from pathlib import Path
import subprocess
import unittest
from tools.ctest.ninja import HostBuilder, HostLink, HostObject

LIB = Path(__file__).resolve().parents[1]
HOST = LIB / "tests" / "host"
GUARDED = LIB / "tests" / "host_guarded"


def build_harness(target_header, *, read_stream=False):
    sources = [*sorted(LIB.glob("fm_cardio_*.c")), *sorted((LIB / "xpp").glob("*.c")), GUARDED / "cardio.c"]
    flags = ("-std=gnu11", "-pthread", "-Wall", "-Wextra", "-Werror",
             "-Wno-unused-function", "-DA7_CARD_TARGET=1", "-DXPP_TARGET=1",
             "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-fno-sanitize-recover=undefined",
             "-include", str(target_header))
    if read_stream:
        flags += ("-DXPP_CARDIO_READ_STREAM=1",)
    includes = (HOST, LIB / "include", LIB / "xpp" / "include", LIB.parent / "cardio-job-engine" / "include",
                LIB.parent / "event" / "include")
    request = HostLink("cardio-" + target_header.stem + ("-read-stream" if read_stream else ""),
                       tuple(HostObject(source, flags=flags, includes=includes) for source in sources),
                       flags=("-pthread", "-fsanitize=address,undefined"))
    return HostBuilder(LIB.parents[3]).build_check(request)

class CardioGuardedSwitches(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.executable = build_harness(GUARDED / "guarded_target.h")

    def run_case(self, name):
        subprocess.run([str(self.executable), name], check=True)

    def test_callbacks_record_and_the_poll_issues(self):
        self.run_case("task-issue")

    def test_handle_zero_never_reaches_a_stub(self):
        self.run_case("zero-handle")

    def test_foreign_handle_is_refused_and_its_token_leaked(self):
        self.run_case("foreign-handle")

    def test_token_exhaustion_stops_at_the_leak_budget(self):
        self.run_case("zero-budget")

    def test_completed_jobs_do_not_accumulate_library_leaks(self):
        self.run_case("many-completed")

    def test_lost_open_leaks_its_token_and_restarts_once(self):
        self.run_case("lost-open")

    def test_stock_busy_and_drive_gates_hold_jobs(self):
        self.run_case("gates")

    def test_shot_window_and_stale_capture_state(self):
        self.run_case("shot-window")

    def test_listing_is_fenced_off(self):
        self.run_case("no-list")

    def test_s1_switch_is_a_shot_and_stale_m70_is_not(self):
        self.run_case("s1-pin")

    def test_stock_file_open_for_writing_holds_jobs(self):
        self.run_case("still-open")

    def test_lost_request_latches_per_job(self):
        self.run_case("lost-latch")

    def test_checked_write_cancels_and_closes_sized(self):
        self.run_case("checked-write")

    def test_failed_append_probe_reopens_through_the_volume_export(self):
        self.run_case("append-probe-reopen")

    def test_execution_gate_rejects_a_refused_open(self):
        self.run_case("exec-gate")


class CardioGuardedReadStream(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.executable = build_harness(GUARDED / "guarded_target.h", read_stream=True)

    def run_case(self, name):
        subprocess.run([str(self.executable), name], check=True)

    def test_chunks_reuse_the_handle_and_count_binary_bytes(self):
        self.run_case("parked-read")

    def test_short_final_read_closes_and_reports_eof(self):
        self.run_case("parked-read-short")

    def test_removal_during_read_never_parks_or_closes_a_stale_handle(self):
        self.run_case("parked-read-removed")

    def test_replacement_during_open_never_closes_a_recycled_handle(self):
        self.run_case("parked-open-replaced")

    def test_close_after_removal_retires_without_io(self):
        self.run_case("parked-read-close-removed")

    def test_late_open_after_replacement_never_closes_a_recycled_handle(self):
        self.run_case("parked-late-open-replaced")

    def test_late_read_after_replacement_releases_without_closing_a_recycled_handle(self):
        self.run_case("parked-late-read-replaced")


if __name__ == "__main__":
    unittest.main()

