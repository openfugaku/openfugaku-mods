"""X70 1.10 quantization policy for offline research, never a device input.

The generic encoder consumes the tables firmware actually uploads. These
defaults reproduce jpeg_scale_quantization_table (0x10c4854) for comparisons.
"""
import numpy as np

from emulator.film_jpeg import zigzag
from tools import firmware_registry

LUMA = 0x13ad4c0
CHROMA = 0x13ad500
CHROMA_ALTERNATE = 0x13ad480


def quant_table(scale=31, chroma=False, alternate=False):
    entry=firmware_registry.load('x70-110')
    manifest=firmware_registry.mapped_manifest(entry)
    address=CHROMA_ALTERNATE if alternate else CHROMA if chroma else LUMA
    for section in manifest['sections']:
        base=section['address']
        if base<=address and address+64<=base+section['size']:
            data=(firmware_registry.ROOT/section['file']).read_bytes()
            coefficients=np.frombuffer(data[address-base:address-base+64],np.uint8).astype(np.int64)
            out=np.clip((scale*coefficients[zigzag()])>>10,1,255)
            out[0]=1
            return out
    raise ValueError('X70 JPEG coefficient table is outside the registry image')


def table_bytes(scale=31):
    return bytes(quant_table(scale).tolist()+quant_table(scale,chroma=True).tolist())
