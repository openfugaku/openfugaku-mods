"""Compile coreHTTP and llhttp with the X70 ARM32 mod toolchain and size them."""

import json
from pathlib import Path
import shlex
import subprocess
import sys
import unittest

from elftools.elf.elffile import ELFFile


COMPONENT = Path(__file__).resolve().parents[1]
ROOT = COMPONENT.parents[3]
BUILD = COMPONENT / "out" / "tests" / "arm32"
from decomp.mods.lib.tests import modtest  # noqa: E402
from decomp.tools import mod  # noqa: E402


def sources():
    generated = BUILD / "generated"
    subprocess.run([sys.executable, str(COMPONENT / "generate.py"),
                    "--out", str(generated)], check=True)
    return (COMPONENT / "src/fm_https.c",
            COMPONENT / "src/transport_mbedtls.c",
            COMPONENT / "src/net_sockets_bsd.c",
            generated / "corehttp__core_http_client.c",
            generated / "llhttp__api.c",
            generated / "llhttp__http.c",
            generated / "llhttp__llhttp.c")


def include_paths():
    repositories = ROOT / "repos"
    return (COMPONENT / "private", COMPONENT / "include",
            COMPONENT / "private/arm32",
            COMPONENT.parent / "libc/include",
            COMPONENT.parent / "bsd-sockets/include",
            COMPONENT.parent / "mbedtls/private",
            COMPONENT.parent / "mbedtls/include",
            COMPONENT.parent / "mbedtls/include/freestanding",
            repositories / "mbedtls/include",
            repositories / "mbedtls/library",
            repositories / "corehttp/source",
            repositories / "corehttp/source/include",
            repositories / "corehttp/source/interface",
            repositories / "llhttp/include",
            repositories / "llhttp/src")


def sections(path):
    totals = {".text": 0, ".rodata": 0, ".data": 0, ".bss": 0}
    with path.open("rb") as stream:
        elf = ELFFile(stream)
        if elf["e_machine"] != "EM_ARM":
            raise AssertionError(f"{path} is not ARM32")
        for section in elf.iter_sections():
            name = section.name
            for prefix in totals:
                if name == prefix or name.startswith(prefix + "."):
                    totals[prefix] += section.data_size
                    break
    return totals


class Arm32Build(unittest.TestCase):
    def test_sources_compile_and_report_size(self):
        modtest.require_toolchain()
        BUILD.mkdir(parents=True, exist_ok=True)
        flags = (shlex.split(mod.build.COMMON_FLAGS) +
                 shlex.split(mod.build.DEFAULT_FLAGS) +
                 ["-std=gnu99", "-O2",
                  '-DMBEDTLS_CONFIG_FILE="fm_tls_config.h"'])
        for path in include_paths():
            flags.extend(("-I", str(path)))
        report = {}
        total = {".text": 0, ".rodata": 0, ".data": 0, ".bss": 0}
        for number, source in enumerate(sources()):
            output = BUILD / f"{number:02d}-{source.stem}.o"
            subprocess.run([str(mod.build.CC), *flags, "-c", str(source),
                            "-o", str(output)], check=True, timeout=120)
            size = sections(output)
            report[source.name] = size
            for name, value in size.items():
                total[name] += value
        report["total"] = total
        (BUILD / "sizes.json").write_text(json.dumps(report, indent=2) + "\n")
        self.assertGreater(total[".text"], 0)


if __name__ == "__main__":
    unittest.main()
