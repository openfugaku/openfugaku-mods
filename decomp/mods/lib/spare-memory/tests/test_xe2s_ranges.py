"""X-E2S 1.11 leases stay out of the SD image's mod region (camera freeze, 2026-11-26)."""
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[5]


def test_no_range_overlaps_the_mod_region():
    target = json.loads((ROOT / 'decomp/mods/targets/xe2s-111.json').read_text())
    ranges = [(int(target[f'memory_spare_start_{i}'], 16), int(target[f'memory_spare_end_{i}'], 16))
              for i in range(3)]
    ranges = [(start, end) for start, end in ranges if end > start]
    assert ranges == [(0x1f60000, 0x2000000), (0x2488000, 0x2568000)]
    for region in target['regions']:
        start = int(region['address'], 16)
        end = start + int(region['size'], 16)
        assert all(b <= start or end <= a for a, b in ranges), region['name']
