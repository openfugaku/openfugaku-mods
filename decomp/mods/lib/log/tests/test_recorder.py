"""Real recorder, host atomic/clock adapter, contention and snapshot checks."""
import importlib.util
import json
from pathlib import Path
import subprocess
import unittest

from decomp.tools import mod
from tools.ctest.ninja import HostBuilder, HostLink, HostObject

HERE = Path(__file__).resolve().parent
LIB = HERE.parent
ROOT = Path(__file__).resolve().parents[5]
COMPILE_FLAGS = ("-std=gnu11", "-O2", "-Wall", "-Wextra", "-Werror",
                 "-fsanitize=address,undefined", "-pthread", "-DFM_LOG_HOST")
LINK_FLAGS = ("-fsanitize=address,undefined", "-pthread")
INCLUDES = tuple((LIB / name / "include").relative_to(ROOT) for name in (
    "", "../libc", "../memory", "../tasks", "../timer-clock", "../critical-sections"))
SOURCES = (LIB / "log.c", HERE / "host.c", HERE / "recorder.c")
SPEC = importlib.util.spec_from_file_location('log_decode_recorder', LIB/'decode.py')
decode = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(decode)


class RecorderTests(unittest.TestCase):
    def test_xe5_selects_the_small_ring(self):
        target = json.loads((mod.MODS / "targets" / "xe5-112.json").read_text())
        libraries = mod.resolve_libs(
            [dict(name="probe", libs=["log"])],
            target=target, compiler_runtime=None, architecture="aarch64",
        )
        recorder = next(library for library in libraries if library["name"] == "lib-log")
        header = mod.library_target_header(recorder, target)
        self.assertIsNotNone(header)
        self.assertIn("LOG_LOG_RING_CAPACITY 0x00000100u", header[1])

    def test_concurrent_writers_snapshot_and_text_lines(self):
        out = LIB/'out/tests/host'; out.mkdir(parents=True, exist_ok=True)
        for cores in (2, 4):
            objects = tuple(
                HostObject(source.relative_to(ROOT), COMPILE_FLAGS + (f"-DFM_LOG_CORES={cores}",),
                           INCLUDES, optional_warnings=False)
                for source in SOURCES
            )
            exe = HostBuilder(ROOT, cc="cc").build_check(
                HostLink(f"log-recorder-{cores}", objects, flags=LINK_FLAGS)
            )
            dump = out/f'text-{cores}.bin'
            subprocess.run([str(exe), str(dump)],check=True,timeout=20)
            build = decode.Build()
            lines = decode.TextLines(); got = []
            try:
                for record in build.records(dump.read_bytes()):
                    if record['event'] == 'Log_Text': got += lines.add(record)
                got += lines.flush()
            finally: build.close()
            self.assertEqual([(line['value'], line['text'], line['complete']) for line in got], [
                (7, 'ok', True),
                (8, '0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKL', True),
                (9, '0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKL', True),
                (10, 'AAAAAAAAAAAA<missing 12-23>CCCCCC', False)])


if __name__ == '__main__': unittest.main()
