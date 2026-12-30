"""Prepare an XPP audit graph with explicit host ROM callee substitutions.

The executable return sites below are harness substitutions for selected ROM
callees. They are not real ROM evidence and do not model the ROM behavior.
"""

import copy
import json
import struct
from dataclasses import replace

from fujimod.emulator.definition import Asset, Image

from tools.sd_boot import xpp_sd_boot_v2_loader as loader


def prepare(definition, assets):
    """Return a graph definition and assets with declared ROM/SRAM audit RAM."""
    devices = copy.deepcopy(dict(definition.devices))
    next(n for n in devices['nodes'] if n['name'] == 'clocks')['model']['options']['running'] = list(range(5))
    execution = copy.deepcopy(dict(definition.execution))

    # Carve declared diagnostic RAM out of the graph's broad MMIO aperture.
    peripherals = []
    for row in execution['peripherals']:
        spans = [(row['address'], row['address'] + row['size'])]
        for low, high in ((0xfff00000, 0xfff08000), (0xfff0d000, 0xfff0e000)):
            spans = [part for a, b in spans for part in
                     ([(a, min(b, low))] if a < low else []) +
                     ([(max(a, high), b)] if b > high else []) if part[0] < part[1]]
        peripherals.extend({**row, 'address': a, 'physical': row['physical'] + a - row['address'],
                            'size': b-a} for a, b in spans)
    execution['peripherals'] = peripherals

    # These executable return sites substitute for calls; they are not ROM.
    # A card start may already map the boot SRAM page (emulator/prepare/xpp.py
    # BOOT_SRAM); mapping it twice overlaps physical RAM.
    for base, size in ((0xfff00000, 0x8000), (0xfff0d000, 0x1000)):
        if any(r['base'] <= base < r['base'] + r['size'] for r in execution['ram']):
            continue
        execution['ram'].append(dict(base=base, size=size))
        execution['dma_mappings'].append(dict(address=base, physical=base, size=size, permissions=3))
        for core in range(len(execution['processors'])):
            execution['mappings'].append(dict(core=core, address=base, physical=base, size=size, permissions=7))

    rom = json.loads((loader.COMPONENT / 'rom-api.json').read_text())
    stub = bytearray(0x8000)
    for name in ('mount', 'open', 'read'):
        struct.pack_into('<I', stub, rom[name] - 0xfff00000, 0xe12fff1e)  # bx lr
    assets = {**assets, 'rom-api-substitutes': bytes(stub)}
    definition = replace(definition, execution=execution, devices=devices,
                         assets=(*definition.assets, Asset('rom-api-substitutes', len(stub))),
                         images=(*definition.images, Image('rom-api-substitutes', 0xfff00000)))
    return definition, assets, rom
