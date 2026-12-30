"""Inputs read as bits of a serial status register through a firmware latch.

Some bodies report buttons or switches through a power controller or sub-MCU
register instead of a GPIO or ADC. The firmware reads one byte-wide status
field over its serial bus, stores it in a RAM latch, and a scanner callback
tests one latch bit. This module derives that chain from instructions only:

    callback   ldr latch; tst #mask; movne r0,#0; moveq r0,#1
    writer     mov r0,#field; bl reader; movw/movt latch; str r0,[latch]
    reader     field -> (command, shift, width) descriptor -> serial read

These are static firmware observations. No runtime device reads them.
"""
import hashlib
import struct

from tools.code_shape import Shape

from .control_predicates import arm_call, movw_immediate, movw_pair_words

# The callback returns 1 while the tested latch bits are clear.
PREDICATE = Shape(11, (2, 3, 5), 'dce477c557d407d6c82470be6e21412074fae19c7f4c01ad10969f14c2935338')
SERIAL_READ_MODE = 2


def proof(corpus, address, size):
    raw = corpus.read(address, size)
    return dict(address=address, size=size, sha256=hashlib.sha256(raw).hexdigest())


def window(corpus, entry, expected):
    """Relocatable ARM witness; open words are checked by the caller."""
    words = struct.unpack('<'+'I'*len(expected), corpus.read(entry, 4*len(expected)))
    if isinstance(expected, Shape):
        if not expected.matches(words):
            raise ValueError(f'Unrecognized ARM serial-status witness at {entry:#x}')
        return words
    for index, (want, got) in enumerate(zip(expected, words)):
        if want is not None and want != got:
            raise ValueError(f'Unrecognized ARM serial-status witness at {entry+index*4:#x}: '
                             f'{got:#010x}, expected {want:#010x}')
    return words


def address_pair(corpus, entry, register):
    low, high = struct.unpack('<II', corpus.read(entry, 8))
    if low & 0xfff0f000 != 0xe3000000 | register << 12 or high & 0xfff0f000 != 0xe3400000 | register << 12:
        raise ValueError('Serial-status address is not a checked MOVW/MOVT pair')
    return movw_immediate(low) | movw_immediate(high) << 16


def _rotated_immediate(word):
    rotate = (word >> 8 & 15) * 2
    value = word & 255
    return (value >> rotate | value << (32 - rotate)) & 0xffffffff if rotate else value


def predicate(corpus, entry):
    """Latch address and tested bits of a clear-bit scanner callback."""
    words = window(corpus, entry, PREDICATE)
    if words[5] & 0xfffff000 != 0xe3130000:
        raise ValueError('Serial-status callback does not test its latch with an immediate')
    mask = _rotated_immediate(words[5])
    if not 0 < mask < 256:
        raise ValueError('Serial-status callback tests bits outside one status byte')
    return address_pair(corpus, entry+8, 3), mask


def writers(corpus, latch):
    """Every `mov r0,#field; bl reader; movw/movt r3,latch; str r0,[r3]` store."""
    low, high = movw_pair_words(latch, 3)
    needle = struct.pack('<III', low, high, 0xe5830000)
    found = []
    for base, data in corpus.regions:
        start = data.find(needle)
        while start != -1:
            if start % 4 == 0 and start >= 8:
                site = base + start
                move, call = corpus.words(site-8, 2)
                if move & 0xffffff00 == 0xe3a00000 and call >> 24 == 0xeb:
                    found.append(dict(site=site-8, field=move & 255, reader=arm_call(site-4, call)))
            start = data.find(needle, start+4)
    return found


def field(corpus, field, reader):
    """Status register and serial endpoint of one byte-wide field read."""
    from .service_session import inspect
    view = inspect(corpus)
    window(corpus, reader+0x18, (0xe0802080, 0xe0833082, 0xe5d3c003))
    window(corpus, reader+0x64, (None, None, 0xe0800080, 0xe1a00080,
        0xe0834000, 0xe19300b0, None, 0xe5d43002, 0xe1a00350, 0xe6ef0070))
    table = address_pair(corpus, reader+0x10, 3)
    if address_pair(corpus, reader+0x64, 3) != table:
        raise ValueError('Status field lookup uses different descriptors')
    descriptor = table + field*6
    command, shift, width = struct.unpack('<HBB', corpus.read(descriptor, 4))
    if command & 0x8000 or shift != 0 or width != 8:
        raise ValueError('Status field is not a read-only byte field')
    masked = arm_call(reader+0x7c, corpus.words(reader+0x7c, 1)[0])
    words = window(corpus, masked+0x128, (0xe2000c7f, None, 0xe0000005))
    serial = arm_call(masked+0x12c, words[1])
    endpoints = {args['r0'] for _, _, args in corpus.call_arguments(serial, view.size(serial))
                 if args.get('r1') == SERIAL_READ_MODE and 'r0' in args}
    if len(endpoints) != 1:
        raise ValueError('Status field has no single checked serial endpoint')
    return dict(register=command >> 8, endpoint=endpoints.pop(),
                proof=dict(field_reader=proof(corpus, reader, view.size(reader)),
                           descriptor=proof(corpus, descriptor, 6),
                           mask=proof(corpus, masked, view.size(masked)),
                           serial=proof(corpus, serial, view.size(serial))))


def callback_input(corpus, entry):
    """Serial-status wire for a scanner callback, or None when it is not one."""
    try:
        latch, mask = predicate(corpus, entry)
    except ValueError:
        return None
    stores = writers(corpus, latch)
    sources = {(store['field'], store['reader']) for store in stores}
    if len(sources) != 1:
        raise ValueError('Serial-status latch has no single checked field writer')
    (number, reader), = sources
    located = field(corpus, number, reader)
    return dict(kind='serial_status', endpoint=located['endpoint'], register=located['register'],
                mask=mask, latch=latch,
                predicate_proof=dict(callback=proof(corpus, entry, 4*len(PREDICATE)),
                                     writers=[proof(corpus, store['site'], 20) for store in stores],
                                     **located['proof']))
