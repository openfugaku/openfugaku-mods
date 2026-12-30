"""Host checks for the shared little-endian word accessors."""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[5]
LIB = Path(__file__).resolve().parents[1]

from tools.ctest.ninja import HostBuilder, HostLink, HostObject


FLAGS = ("-std=c11", "-Wall", "-Wextra", "-Werror", "-fPIC")


class WordAccessTests(unittest.TestCase):
    def test_reads_and_writes_at_unaligned_addresses_without_extra_bytes(self):
        output = ROOT / "out"
        output.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="word-access-", dir=output) as temporary:
            directory = Path(temporary)
            source = directory / "check.c"
            source.write_text(r'''
#include <assert.h>
#include <stdint.h>
#include "fm_word_access.h"

int main(void)
{
    unsigned char bytes[16];
    unsigned int i;
    for (i = 0; i < sizeof bytes; ++i) bytes[i] = (unsigned char)(0xa0u + i);
    for (i = 0; i < 8; ++i) {
        assert(FM_readLe16(bytes + i) ==
               (uint16_t)(bytes[i] | (uint16_t)(bytes[i + 1] << 8)));
        assert(FM_readLe32(bytes + i) ==
               ((uint32_t)bytes[i] | (uint32_t)bytes[i + 1] << 8 |
                (uint32_t)bytes[i + 2] << 16 | (uint32_t)bytes[i + 3] << 24));
    }
    FM_writeLe16(bytes + 3, 0x1234u);
    FM_writeLe32(bytes + 7, 0x89abcdefu);
    assert(bytes[2] == 0xa2 && bytes[3] == 0x34 && bytes[4] == 0x12 &&
           bytes[5] == 0xa5 && bytes[6] == 0xa6);
    assert(bytes[7] == 0xef && bytes[8] == 0xcd && bytes[9] == 0xab &&
           bytes[10] == 0x89 && bytes[11] == 0xab);
    return 0;
}
''')
            objects = (
                HostObject(source.relative_to(ROOT), FLAGS,
                           ((LIB / "include").relative_to(ROOT),), optional_warnings=False),
                HostObject((LIB / "word_access.c").relative_to(ROOT), (*FLAGS, "-DWORD_ACCESS_TEST"),
                           ((LIB / "include").relative_to(ROOT),), optional_warnings=False),
            )
            executable = HostBuilder(ROOT, cc="cc").build_check(
                HostLink("word-access", objects))
            subprocess.run([str(executable)], check=True)


if __name__ == "__main__":
    unittest.main()
