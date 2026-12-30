"""What the X-Processor 4 table hook (../../tables/tables.c) relies on in the X-S10 3.11, read
from the image; no firmware runs. The compression submit calls the table builder with the channel, the scale, the option
and the alternate flag, and the builder scales three coefficient tables into its two output tables."""
import json
from pathlib import Path
import struct

import pytest

MODS = Path(__file__).resolve().parents[5]
FIRMWARE = 'xs10-311'
# Functions and tables of the builder that no mod refers to by name.
LOCAL = dict(metadata_prepare_tables=0x03f53110, jpeg_scale_quantization_table=0x0216becc,
             metadata_primary_coefficients=0x0265c168, metadata_secondary_coefficients=0x0265c0e8,
             metadata_alternate_coefficients=0x0265c128, metadata_primary_table=0x037b1bac,
             metadata_secondary_table=0x037b1318)
SYMBOLS = {name: int(value, 16) for name, value in
           json.loads((MODS / 'targets' / f'{FIRMWARE}.json').read_text())['symbols'].items()} | LOCAL


@pytest.fixture(scope='module')
def read():
    from decomp.tools import mod_port, stock_code
    try:
        _, stocks, _, _ = mod_port.load_target(FIRMWARE)
    except (OSError, KeyError, ValueError) as error:     # firmware not materialized
        pytest.skip(str(error))
    return stock_code.reader([(stock['base'], stock['data']) for stock in stocks])


def word(read, address):
    return struct.unpack('<I', read(address, 4))[0]


def bl_target(read, address):
    instruction = word(read, address)
    assert instruction >> 24 == 0xeb, hex(instruction)
    offset = instruction & 0xffffff
    return address + 8 + ((offset - (1 << 24) if offset & 0x800000 else offset) << 2)


def movw_movt(read, address):
    low, high = word(read, address), word(read, address + 4)
    assert low & 0x0ff00000 == 0x03000000 and high & 0x0ff00000 == 0x03400000
    assert (low >> 12) & 15 == (high >> 12) & 15
    def immediate(instruction):
        return ((instruction >> 4) & 0xf000) | (instruction & 0xfff)
    return (high >> 12) & 15, immediate(high) << 16 | immediate(low)


def test_submit_calls_the_builder_after_the_two_replaceable_words(read):
    submit = SYMBOLS['metadata_submit_compression']
    assert (word(read, submit + 0x48), word(read, submit + 0x4c)) == (0xe5942018, 0xe1a00005)
    assert bl_target(read, submit + 0x50) == SYMBOLS['metadata_prepare_tables']


def test_the_builder_has_no_hookable_entry_and_scales_the_named_tables(read):
    build = SYMBOLS['metadata_prepare_tables']
    assert word(read, build) == 0xe5d0c035      # ldrb r12, [r0, #0x35]
    loads = dict(movw_movt(read, build + offset) for offset in (0x1c, 0x24, 0x38, 0x4c, 0x58))
    # r1/r7: secondary and alternate sources; r9/r8: the outputs; r0: the primary source.
    assert loads[1] == SYMBOLS['metadata_secondary_coefficients']
    assert loads[7] == SYMBOLS['metadata_alternate_coefficients']
    assert loads[9] == SYMBOLS['metadata_primary_table']
    assert loads[8] == SYMBOLS['metadata_secondary_table']
    assert loads[0] == SYMBOLS['metadata_primary_coefficients']
    assert bl_target(read, build + 0x54) == bl_target(read, build + 0x70) == SYMBOLS['jpeg_scale_quantization_table']
    # The outputs go to channel +0x38 and +0x3c.
    assert (word(read, build + 0x74), word(read, build + 0x78)) == (0xe5859038, 0xe585803c)


def test_the_coefficient_tables_are_the_xp4_bases(read):
    maxima = {name: max(read(SYMBOLS[name], 64)) for name in
              ('metadata_primary_coefficients', 'metadata_secondary_coefficients', 'metadata_alternate_coefficients')}
    assert maxima == dict(metadata_primary_coefficients=121, metadata_secondary_coefficients=99,
                          metadata_alternate_coefficients=99)
    assert read(SYMBOLS['metadata_primary_coefficients'], 4) == bytes((1, 0x0b, 0x0a, 0x10))
