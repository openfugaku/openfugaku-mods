"""Where stock counts the encodes of one image: FM_StillJpeg_firstAttempt (../../include/fm_jpeg_stages.h), read from
the update of each X-Processor 4 body below; no firmware runs. The encoder's descriptor is the channel of a request,
0xa0 into it, and the word at request + 8 is 1 at the first encode and one more at each repeat, in both routines that
start the encoder.

The routines are found by their instructions, so a body whose layout differs fails here and does not lose the reduction
of DESQUEEZE JPEG in silence."""
import json
from pathlib import Path
import struct

import pytest


MODS = Path(__file__).resolve().parents[4]
ATTEMPT, CHANNEL = 0x08, 0xa0
# The start of metadata_submit_compression, and metadata_begin_compression's distance from it.
SUBMIT = struct.pack('<5I', 0xe92d4830, 0xe28db00c, 0xe24dd008, 0xe1a04000, 0xe5901008)
BEGIN = 0x74
BODIES = ('xs10-311', 'xt3-511', 'xt4-212', 'xe4-201', 'xt30-201', 'xt30ii-204', 'xpro3-200')


class Image:
    def __init__(self, firmware):
        from tools.sd_boot.image import load_facts, source_bytes
        _, document, update = load_facts(firmware)
        units = document['facts']['load_map']['value']['units']
        self.units = [(unit['address'], source_bytes(update, unit['source'])) for unit in units
                      if unit['role'] in ('resident', 'overlay-arena')]

    def word(self, address):
        for base, data in self.units:
            if base <= address <= base + len(data) - 4:
                return struct.unpack_from('<I', data, address - base)[0]
        raise AssertionError(f'{address:#x} is not in the update')

    def words(self, address, count):
        return [self.word(address + 4 * n) for n in range(count)]

    def bl(self, address):
        return branch(address, self.word(address), 0xeb)

    def callers(self, target):
        return [base + 4 * n for base, data in self.units
                for n, (instruction,) in enumerate(struct.iter_unpack('<I', data[:len(data) & ~3]))
                if instruction >> 24 == 0xeb and branch(base + 4 * n, instruction, 0xeb) == target]


def branch(address, instruction, opcode):
    assert instruction >> 24 == opcode, (hex(address), hex(instruction))
    offset = instruction & 0xffffff
    return address + 8 + ((offset - (1 << 24) if offset & 0x800000 else offset) << 2)


def immediate(instruction):
    """An ARM data-processing immediate."""
    value, turn = instruction & 0xff, (instruction >> 8 & 15) * 2
    return (value >> turn | value << (32 - turn)) & 0xffffffff


@pytest.fixture(scope='module', params=BODIES)
def stock(request):
    try:
        image = Image(request.param)
    except (OSError, KeyError, ValueError) as error:            # the update is not on this machine
        pytest.skip(str(error))
    found = [base + at for base, data in image.units for at in range(0, len(data), 4) if data.startswith(SUBMIT, at)]
    assert len(found) == 1, [hex(address) for address in found]
    symbols = json.loads((MODS / 'targets' / f'{request.param}.json').read_text()).get('symbols', {})
    for name, address in (('metadata_submit_compression', found[0]), ('metadata_begin_compression', found[0] + BEGIN)):
        assert int(symbols.get(name, hex(address)), 16) == address, name
    return image, found[0], symbols


def program_of(stock):
    """The routine that calls jpeg_encoder_program; a body whose submit is out of its reach goes through a veneer."""
    image, submit, symbols = stock
    program = image.bl(submit + 0x5c)
    if image.word(program) == 0xe51ff004:                       # ldr pc, [pc, #-4]
        program = image.word(program + 4)
    assert image.words(program, 2) == [0xe92d4800, 0xe28db004]  # push {fp, lr}; add fp, sp, #4
    encoder = image.bl(program + 8)
    assert int(symbols.get('jpeg_encoder_program', hex(encoder)), 16) == encoder
    return program


def test_the_still_requests_count_from_one(stock):
    image, submit, _ = stock
    begin = submit + BEGIN
    assert image.words(begin + 0x10, 3) == [0xe5934020, 0xe3a03001, 0xe5843000 | ATTEMPT]   # r4 = request; [r4 + 8] = 1
    assert image.words(begin + 0x200, 2) == [0xe2822001, 0xe5802000 | ATTEMPT]              # [request + 8] = r2 + 1
    assert image.callers(submit) == [begin + 0xb0, begin + 0x208]                           # first encode, repeat
    assert image.word(begin + 0xac) == 0xe1a00004                                           # with the request
    assert image.word(submit + 0x40) == 0xe2845000 | CHANNEL                                # r5 = request + 0xa0
    assert image.word(submit + 0x58) == 0xe1a00005                                          # the encoder's argument
    program_of(stock)


def test_the_other_caller_of_the_encoder_keeps_the_same_layout(stock):
    image, submit, _ = stock
    call, = [address for address in image.callers(program_of(stock)) if address != submit + 0x5c]
    count = image.word(call - 0xb0) & 0xfff
    assert image.words(call - 0xb0, 4) == [0xe5943000 | count, 0xe3530000, 0x12833001, 0x15843000 | count]  # n ? n + 1
    assert image.words(call - 0x9c, 2) == [0xe3a03001, 0xe5843000 | count]                                  # : 1
    assert image.words(call - 8, 2) == [0xe51b803c, 0xe1a00008]                     # the encoder's argument, a local
    channel, kept = image.words(call - 0x218, 2)
    assert (channel & 0xfffff000, kept) == (0xe2843000, 0xe50b303c)                 # local = r4 + channel
    assert immediate(channel) - count == CHANNEL - ATTEMPT
