"""The JSON writer preserves large unsigned cycle counts and capacity bounds."""
from pathlib import Path
import subprocess

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

def test_unsigned_64_bit_writer():
    test = Path(__file__).resolve()
    codec = test.parents[2] / "json"
    flags = ("-std=c11", "-Wall", "-Wextra", "-Wno-misleading-indentation")
    sources = (codec / "json.c", test.with_name("json_uint64.c"))
    objects = tuple(HostObject(source, flags, (codec / "include",), optional_warnings=False)
                    for source in sources)
    executable = HostBuilder(test.parents[5]).build_check(HostLink("json-uint64", objects))
    subprocess.run([str(executable)], check=True)
