"""Still-engine words of a NOISE REDUCTION level, computed by the mod's own
noise_reduction_word (built runtime image, run in FirmwareHarness)."""
import json
import struct
from pathlib import Path

STILL_FIRST, STILL_END = 0xfff44000, 0xfff46000
PASS_LEVEL, FILTER = 'noise_reduction_pass_level', 'noise_reduction_word'


def _symbol(manifest, name):
    entry = next(s for s in manifest['symbols'] if s['name'] == name)
    return int(entry.get('load_address', entry['address']), 16)


class EngineWords:
    def __init__(self, build):
        from tools.emulator.prepare.harness import FirmwareHarness
        self.build = Path(build)
        self.manifest = json.loads((self.build/'manifest.json').read_text())
        region = self.manifest['regions'][0]
        self.harness = FirmwareHarness(firmware='x70-110', sections=('kernel0', 'section4', 'section5'),
                                       ram_fixture=(), payloads=((int(region['address'], 16),
                                                                  (self.build/region['file']).read_bytes()),))

    def word(self, level, address, value):
        self.harness.replace_payload(_symbol(self.manifest, PASS_LEVEL), struct.pack('<I', level),
                                     reason='host selects the pass level')
        result = self.harness.call(_symbol(self.manifest, FILTER), args=(address, value), max_instructions=10000)
        if not result['returned'] or result.get('failure'):
            raise RuntimeError(f'{FILTER}({address:#x}, {value:#x}) failed: {result.get("failure")}')
        return result['return_value']

    def changed(self, level, stock):
        """{address: word} for every still-engine word in stock that the level changes."""
        out = {}
        for address, value in sorted(stock.items()):
            if STILL_FIRST <= address < STILL_END:
                word = self.word(level, address, value)
                if word != value:
                    out[address] = word
        return out
