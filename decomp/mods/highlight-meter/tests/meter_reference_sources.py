"""Generate the two host metering grids from the reviewed Ricoh ledger."""
import argparse
from hashlib import sha256
import json
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[4]

from tools import firmware_registry

FIRMWARE = 'ricoh-gr3-210'
EXTENTS = (16, 64)
FUNCTIONS = (
    '5347b5f0_gr3_ae_floor_adjustment', '5347c87c_gr3_ae_bounds',
    '5347c980_gr3_ae_mean', '5347cccc_gr3_ae_center_peak',
    '5347cd58_gr3_ae_mean_above', '5347d1f0_gr3_ae_highlight',
)
OUTPUTS = ('adapter.c', *(f'{extent}/{name}.c' for extent in EXTENTS for name in FUNCTIONS))
ADAPTER = r'''
uint16_t gr3_ae_spatial_layout(const struct Gr3AeInformation *s) { return 0; }
uint8_t gr3_ae_horizontal_crop(const struct Gr3AeInformation *s) { return 0; }
float reference_meter(const float *grid, float base, float origin) {
    struct Gr3AeAlgorithm state = {0};
    state.mean = gr3_ae_mean(&state, grid);
    state.input_reference = (base - origin) / 100.0f + state.mean;
    state.reference = state.input_reference + 5.0f;
    return base + gr3_ae_highlight(state.mean, &state, grid) * 100.0f;
}
'''


def ledger_sources():
    ledger = firmware_registry.path(firmware_registry.load(FIRMWARE), 'ledger')
    return tuple(ledger / 'functions' / f'{name}.c' for name in FUNCTIONS)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--target', type=Path, required=True)
    parser.add_argument('--inputs', type=Path, required=True)
    args = parser.parse_args()
    if json.loads(args.target.read_text())['firmware'] != FIRMWARE:
        parser.error(f'this reference requires {FIRMWARE}')

    sources = ledger_sources()
    header = sources[0].parent.parent / 'ae_model.h'
    inputs = {}
    for extent in EXTENTS:
        (args.out / str(extent)).mkdir(parents=True, exist_ok=True)
    for path in sources:
        data = path.read_bytes()
        inputs[str(path)] = sha256(data).hexdigest()
        text = data.decode().replace('../ae_model.h', str(header))
        # Change only the grid extent. Preserve the reviewed arithmetic,
        # strict tail comparisons and window rounding.
        (args.out / '16' / path.name).write_text(re.sub(r'\b64\b', '16', text))
        (args.out / '64' / path.name).write_text(text)
    (args.out / 'adapter.c').write_text(f'#include "{header}"\n' + ADAPTER)
    args.inputs.write_text(json.dumps(inputs))


if __name__ == '__main__':
    main()
