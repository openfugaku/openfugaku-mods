"""Where the X-S10 3.11 unmounts the SD card at a power-off, from the stock image (../close_hold.c). No build, no emulator."""
from functools import cache
import json
from pathlib import Path
import struct
import unittest

ROOT = Path(__file__).resolve().parents[7]
XS10 = 'xs10-311'
SD_TASK, LOOP_END = 0x012a3364, 0x012a33b0      # stock's SD card task; what follows its loop
ASK = 0x012a2c5c                                # the storage part of stock's power-off
SET_FLAG, TASK, POWER_OFF = 0x012a59c8, 0x9f, 0x10000000
HANDLER = 0x00e3261c                            # the media task's 0x136c


@cache
def stocks():
    from decomp.tools import mod_port
    return mod_port.load_target(XS10)[1]


def words(address, count=1):
    for stock in stocks():
        if stock['base'] <= address and address + 4 * count <= stock['base'] + len(stock['data']):
            return struct.unpack_from(f'<{count}I', stock['data'], address - stock['base'])
    raise AssertionError(f'{address:#x} is outside every stock unit')


def called(address):
    word = words(address)[0]
    assert word >> 24 == 0xeb, f'{address:#x} is no bl'
    offset = word & 0xffffff
    return address + 8 + ((offset - (1 << 24) if offset & 0x800000 else offset) << 2)


def symbol(name):
    return int(json.loads((ROOT / 'decomp/mods/targets' / f'{XS10}.json').read_text())['symbols'][name], 0)


class Unmount(unittest.TestCase):
    def test_the_power_off_sets_the_flag(self):
        self.assertEqual(words(ASK + 0x14, 2), (0xe3a01201, 0xe3a0009f))       # mov r1, #0x10000000; mov r0, #0x9f
        self.assertEqual(called(ASK + 0x1c), SET_FLAG)

    def test_the_call_is_the_first_after_the_loop(self):
        call, unmount = symbol('sd_monitor_unmount_call'), symbol('sd_monitor_unmount')
        self.assertEqual(called(call), unmount)
        self.assertEqual(words(call - 4), (0xe3a00000,))                        # mov r0, #0: slot 0
        bls = [at for at in range(SD_TASK, call + 4, 4) if words(at)[0] >> 24 == 0xeb]
        self.assertEqual([at for at in bls if called(at) == unmount], [call])
        self.assertGreater(call, LOOP_END)

    def test_the_unmount_leaves_open_files_alone(self):
        """It calls the driver's release, a clear of two bytes and the caller's callback, then clears the mounted byte."""
        self.assertEqual([called(HANDLER + at) for at in (0x1c, 0x2c)], [0x00e34f68, 0x00e308a0])
        self.assertEqual([at for at, word in enumerate(words(HANDLER, 23)) if word >> 24 == 0xeb], [7, 11])
        self.assertEqual(words(HANDLER + 0x30, 5),
                         (0xe3023180, 0xe34030e8, 0xe5933000, 0xe3a02000, 0xe5c32000))      # *0x00e82180, byte 0 = 0


if __name__ == '__main__':
    unittest.main()
