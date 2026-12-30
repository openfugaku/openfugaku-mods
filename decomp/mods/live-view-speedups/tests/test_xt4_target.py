"""live-view-speedups on the X-T4 2.12: static s53c_logarithm32 contract.

Checks declared and packaged symbol addresses, the hooked loop instruction,
the resume instruction, loop SHA-256 (matching X-T30 2.01 0x01ed9ef8), and
32 MiB ARM branch reach from every executable SD card code region. No build.
"""
import hashlib
import json
from pathlib import Path
import struct
import unittest
from tools import firmware_registry, stock_facts

MODS = Path(__file__).resolve().parents[2]
ROOT = MODS.parents[1]
XT4 = 'xt4-212'
ENTRY = 0x022a0784
HOOK_OFFSET = 0x1c
RESUME_OFFSET = 0x3c
HOOK_WORD = 0xe1a02000      # mov r2, r0
RESUME_WORD = 0xe3530008    # cmp r3, #8
LOOP_SHA256 = '05af34edf24c406879f97c3f189c2c8a3c2b55d046852712e1c0f266eadd069a'
ARM_BRANCH_REACH = 32 << 20


class Xt4LogarithmContract(unittest.TestCase):
    def target(self):
        return json.loads((MODS / 'targets' / f'{XT4}.json').read_text())

    def test_declared_and_packaged_symbol(self):
        declared = json.loads(stock_facts.firmware_file(firmware_registry.load('xt4-212'), 'mod-stock-addresses.json').read_text())
        self.assertEqual(int(declared['addresses']['s53c_logarithm32'], 16), ENTRY)
        package = json.loads((MODS / 'stock' / f'{XT4}.generated.json').read_text())
        addresses = package['targets'][XT4]['symbols']['addresses']
        self.assertEqual(int(addresses['s53c_logarithm32'], 16), ENTRY)

    def test_loop_bytes_match_xp4_hook_contract(self):
        from decomp.tools import mod_port
        _, stocks, _, _ = mod_port.load_target(XT4)
        stream = next(s for s in stocks if s['name'] == 'stream-005c0274')
        offset = ENTRY - stream['base']
        hook_word, = struct.unpack_from('<I', stream['data'], offset + HOOK_OFFSET)
        resume_word, = struct.unpack_from('<I', stream['data'], offset + RESUME_OFFSET)
        self.assertEqual(hook_word, HOOK_WORD)
        self.assertEqual(resume_word, RESUME_WORD)
        loop = stream['data'][offset + HOOK_OFFSET:offset + RESUME_OFFSET + 4]
        self.assertEqual(hashlib.sha256(loop).hexdigest(), LOOP_SHA256)
        self.assertEqual(stream['data'].count(loop), 1)

    def test_branch_reaches_every_code_region(self):
        hook_site = ENTRY + HOOK_OFFSET
        regions = [r for r in self.target()['card_regions'] if r.get('executable')]
        self.assertTrue(regions)
        for region in regions:
            start = int(str(region['address']), 0)
            self.assertLess(abs(hook_site + 8 - start), ARM_BRANCH_REACH, region)


if __name__ == '__main__':
    unittest.main()
