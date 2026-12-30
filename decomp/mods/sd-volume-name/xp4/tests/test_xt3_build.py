"""sd-volume-name on the X-T3 links one entry hook on the SD card page write, the date from the
camera calendar and its FORMAT CARD NAME row on SET UP > SAVE DATA SET-UP, saved in SETTINGS.JSN."""
import json
from pathlib import Path
import struct
import unittest

ROOT = Path(__file__).resolve().parents[5]
MOD = ROOT / 'decomp/mods/sd-volume-name/xp4'


def branch_target(word):
    """The destination of a planned A32 b word."""
    address, new = int(word['address'], 16), int(word['new'], 16)
    assert (new >> 25) & 7 == 0b101, hex(new)
    offset = new & 0xffffff
    return address + 8 + 4 * (offset - (1 << 24) if offset & 0x800000 else offset)


class SdVolumeNameXt3BuildTests(unittest.TestCase):
    def test_hook_date_source_and_row(self):
        from decomp.tools import mod_sd_card_a7, mod_ninja_xpp
        from tools import firmware_registry as registry
        try:
            entry = registry.load('xt3-511')
            registry.source_path(entry)
            build_cpu, build_toolchain, _ = mod_sd_card_a7.toolchain_modules()
            cpu = build_cpu.for_firmware(entry)
            tools = build_toolchain.resolve(cpu.toolchain, registry.ROOT, None)
            build_toolchain.verify_host_tools(cpu.toolchain, registry.ROOT, tools.root)
        except (OSError, KeyError, ValueError) as error:
            self.skipTest(str(error))
        generation = mod_ninja_xpp.build(mod_ninja_xpp.Request((str(MOD),), target='xt3-511'))
        manifest = json.loads((generation / 'manifest.json').read_text())
        region, = [r for r in manifest['regions'] if r['name'] == 'located-0']
        base = int(region['address'], 16)
        images = [(int(r['address'], 16), (generation / r['file']).read_bytes())
                  for r in manifest['regions']]
        symbols = {name: int(value, 16) for name, value in manifest['symbols'].items()}

        def located(address):
            for start, data in images:
                if start <= address < start + len(data):
                    return data, address - start
            raise AssertionError(f'{address:#x} is outside every mod region')

        def word(address):
            data, offset = located(address)
            return struct.unpack_from('<I', data, offset)[0]

        def text(address):
            data, offset = located(address)
            return data[offset:data.index(b'\0', offset)].decode()

        target = json.loads((ROOT / 'decomp/mods/targets/xt3-511.json').read_text())
        self.assertEqual(int(target['symbols']['card_write_pages'], 16), 0x1081dc4)
        self.assertEqual(int(target['symbols']['calendar_read'], 16), 0x10a7770)

        # One entry hook: the page write's push becomes a branch to the hook's thunk in the region.
        hooks = [w for w in manifest['words'] if w['symbol'] == 'card_write_pages']
        self.assertEqual(len(hooks), 1)
        hook, = hooks
        self.assertEqual((int(hook['address'], 16), int(hook['old'], 16), hook['kind'], hook['name']),
                         (0x1081dc4, 0xe92d4ff0, 'insn', 'card_write_pages_hook_entry'))
        self.assertTrue(base <= branch_target(hook) < base + region['size'])
        for name in ('card_write_pages_hook', 'sd_volume_name_calls', 'sd_volume_name_labeled'):
            self.assertIn(name, symbols)

        # FORMAT CARD NAME on SAVE DATA SET-UP: ON (1) and OFF (0), ON by default.
        item = symbols['sd_volume_name_item']
        self.assertEqual(word(item), symbols['ui_save_data_menu_node'])
        self.assertEqual(text(word(item + 8)), 'FORMAT CARD NAME')
        self.assertEqual(word(item + 12), symbols['save_data_settings'])
        self.assertEqual(word(item + 16), symbols['save_data_date_card_name'])
        labels = word(item + 24)
        self.assertEqual([text(word(labels + 4 * i)) for i in range(2)], ['ON', 'OFF'])
        self.assertEqual(word(symbols['save_data_date_card_name']), 1)
        self.assertLessEqual(region['size'], 0x40000)


if __name__ == '__main__':
    unittest.main()
