"""Passive observation of the X70 delivery worker's RAM counters."""

import struct
from typing import NamedTuple

from elftools.elf.elffile import ELFFile


class Delivery(NamedTuple):
    produced: int
    consumed: int
    saved: int
    dropped: int
    retries: int
    last_failure: int
    wifi_joins: int
    attempt: int
    offset: int


def delivery_address(camera):
    with (camera.inventory.build / 'mods.elf').open('rb') as stream:
        symbol, = ELFFile(stream).get_section_by_name('.symtab').get_symbol_by_name('flow')
        flow = camera.word(symbol['st_value'])
    if not flow:
        raise RuntimeError('REC delivery failed to initialize')
    return flow


def delivery(board, flow):
    # struct Delivery begins with 64 FM_RecPhoto slots of 32 bytes each.
    return Delivery(*struct.unpack('<9I', board.read_memory(flow + 64 * 32, 36)))
