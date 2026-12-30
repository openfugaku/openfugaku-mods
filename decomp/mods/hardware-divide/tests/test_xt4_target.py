"""hardware-divide on the X-T4 2.12: static stock hook contract.

Checks declared addresses, generated stock package, library wiring, kernel
routine bytes (matching X-T3 5.11 0x0005aec8), and 32 MiB ARM branch reach to
every executable SD card code region. No build or emulator run.
"""
import hashlib
import json
from pathlib import Path
import struct
import unittest
from tools import firmware_registry, stock_facts

MOD = Path(__file__).resolve().parents[1]
ROOT = MOD.parents[2]
XT4 = 'xt4-212'
ENTRY = 0x0005ad00
EXPECTED_WORD = 0xe3530000
EXPECTED_64B_SHA256 = 'bbb842f13035a5879974f8b8430276ea5db23a2c8f1b4d52e7b524bd92fb3a97'
ARM_BRANCH_REACH = 32 << 20
KERNEL_UNIT = 0


class Xt4TargetContract(unittest.TestCase):
    def target(self):
        return json.loads((ROOT / 'decomp/mods/targets' / f'{XT4}.json').read_text())

    def declared(self):
        return json.loads(stock_facts.firmware_file(firmware_registry.load('xt4-212'), 'mod-stock-addresses.json').read_text())

    def test_declared_and_packaged_symbol(self):
        declared = self.declared()
        self.assertEqual(declared['firmware'], XT4)
        self.assertEqual(int(declared['addresses']['stock_aeabi_uldivmod'], 16), ENTRY)
        package = json.loads((ROOT / 'decomp/mods/stock' / f'{XT4}.generated.json').read_text())
        addresses = package['targets'][XT4]['symbols']['addresses']
        self.assertEqual(int(addresses['stock_aeabi_uldivmod'], 16), ENTRY)

    def test_wiring_selects_the_provider(self):
        target = self.target()
        self.assertIn('kernel', target['stock_units'])
        wiring = json.loads(
            (ROOT / 'decomp/mods/targets/wiring' / f"{target['library_wiring']}.json").read_text()
        )
        self.assertEqual(wiring['libs']['stock-routines'], ['stock-routines/exr2'])

    def test_kernel_routine_matches_hook_and_xt3_signature(self):
        from decomp.tools import mod_port
        _, stocks, _, _ = mod_port.load_target(XT4)
        kernel = next(s for s in stocks if s['name'] == 'kernel')
        offset = ENTRY - kernel['base']
        chunk = kernel['data'][offset:offset + 64]
        word, = struct.unpack_from('<I', chunk, 0)
        self.assertEqual(word, EXPECTED_WORD)
        self.assertEqual(hashlib.sha256(chunk).hexdigest(), EXPECTED_64B_SHA256)
        self.assertEqual(kernel['data'].count(struct.pack('<II', 0xe3530000, 0x03520000)), 1)

    def test_the_hook_branch_reaches_every_code_region(self):
        regions = [r for r in self.target()['card_regions'] if r.get('executable')]
        self.assertTrue(regions)
        for region in regions:
            start, size = int(str(region['address']), 0), int(str(region['size']), 0)
            self.assertLess(start + size - (ENTRY + 8), ARM_BRANCH_REACH, region)

    def test_the_release_omits_it_while_the_loader_patches_no_kernel_word(self):
        """The SD boot v2 loader refuses a card that changes a unit outside its patch sets, so the
        release card builds only without this mod until the kernel unit has a set."""
        patch_sets = json.loads(stock_facts.firmware_file(firmware_registry.load('xt4-212'), 'flash-loader.json').read_text())['patch_sets']
        patched = {unit for name, entry in patch_sets.items() if name != 'forbidden_units' for unit in entry['units']}
        omitted = json.loads((ROOT / 'decomp/mods/fujimod.json').read_text())['omitted'][XT4]['mods']
        self.assertEqual('hardware-divide' in omitted, KERNEL_UNIT not in patched)


if __name__ == '__main__':
    unittest.main()
