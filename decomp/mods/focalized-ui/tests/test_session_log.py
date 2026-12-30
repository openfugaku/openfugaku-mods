"""The session's event records through the real recorder, read back with lib/log/decode.py."""
import importlib.util
from pathlib import Path
import subprocess
import unittest

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

HERE = Path(__file__).resolve().parent
MOD = HERE.parent
LOG = MOD.parent / "lib" / "log"
ROOT = Path(__file__).resolve().parents[4]
COMPILE_FLAGS = ("-std=gnu11", "-O2", "-Wall", "-Wextra", "-Werror",
                 "-fsanitize=address,undefined", "-pthread", "-DFM_LOG_HOST")
LINK_FLAGS = ("-fsanitize=address,undefined", "-pthread")
INCLUDES = (MOD.relative_to(ROOT), *((LOG / name / "include").relative_to(ROOT) for name in (
    "", "../libc", "../memory", "../tasks", "../timer-clock", "../critical-sections")))
SOURCES = (MOD / "session_log.c", LOG / "log.c", LOG / "tests" / "host.c",
           HERE / "session-log" / "dump.c")
SPEC = importlib.util.spec_from_file_location("log_decode_session", LOG / "decode.py")
decode = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(decode)


class SessionLogTests(unittest.TestCase):
    def test_a_saved_snapshot_decodes_to_the_session_events_in_order(self):
        out = MOD / "out/tests/session-log"
        out.mkdir(parents=True, exist_ok=True)
        objects = tuple(HostObject(source.relative_to(ROOT), COMPILE_FLAGS, INCLUDES,
                                   optional_warnings=False) for source in SOURCES)
        exe = HostBuilder(ROOT, cc="cc").build_check(
            HostLink("focalized-session-log", objects, flags=LINK_FLAGS))
        saved = out / "XE5LOG.BIN"
        subprocess.run([str(exe), str(saved)], check=True, timeout=20)
        self.assertEqual(saved.stat().st_size, 10 * 40)
        build = decode.Build()
        try:
            records = list(build.records(saved.read_bytes()))
        finally:
            build.close()
        self.assertEqual(
            [(r["event"], int(r["owner"], 16), r["argument0"], r["argument1"]) for r in records], [
                ("Focalized_Phase", 3, 1, 0),
                ("Focalized_Guard", 0, 1, 0),
                ("Focalized_Output", 0, 1, 0),
                ("Focalized_Phase", 4, 2, 1),
                ("Focalized_Key", 0x1c, 0, 2 << 8),
                ("Focalized_Key", 0x1c, 0x80, 1 | 2 << 8),
                ("Focalized_Output", 0, 2, 1),
                ("Focalized_Key", 0x10, 0, 2 << 8),
                ("Focalized_Guard", 0, 3, 1),
                ("Focalized_Phase", 7, 0, 2),
            ])
        self.assertEqual([r["sequence"] for r in records], list(range(1, 11)))

    def test_the_decoder_knows_the_session_events(self):
        build = decode.Build()
        try:
            names = [name for name, _ in build.events]
        finally:
            build.close()
        for name in ("Focalized_Phase", "Focalized_Key", "Focalized_Guard", "Focalized_Output"):
            self.assertEqual(names.count(name), 1)


if __name__ == "__main__":
    unittest.main()
