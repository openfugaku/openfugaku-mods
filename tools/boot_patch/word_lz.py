"""Word LZ: the boot patch's packing for a resident blob.

The blob is a run of little-endian 32-bit words. The packed form is two
streams, the literal words first and the control bytes after them, so a
decoder copies every literal and every match as aligned words. Stage 3
decodes it in place on a Cortex-R4/R5, where a byte-oriented LZ4 decoder cost
4.3 times as many instructions per output byte.

Each control sequence is one token byte, then:

- literal count extension when the token's high nibble is 15 (bytes added
  while each is 255, the last below 255);
- when the low nibble is nonzero, a match: a 16-bit little-endian distance
  minus one, in words (1 to 65,536 words back), and a length extension when
  the low nibble is 15. The match is (low nibble + extension) + 1 words.

The token's literal words come first, then its match. A match may overlap
the words it produces (a distance of one word repeats a word). A sequence
with a zero low nibble has no match; the encoder writes one only last.
"""
from __future__ import annotations

import struct

MIN_MATCH = 2
MAX_DISTANCE = 1 << 16
_CHAIN = 16


def _words(data: bytes) -> tuple[int, ...]:
    if len(data) % 4:
        raise ValueError("word LZ input must be a whole number of words")
    return struct.unpack(f"<{len(data) // 4}I", data)


def _extend(control: bytearray, value: int) -> None:
    while value >= 255:
        control.append(255)
        value -= 255
    control.append(value)


def pack(data: bytes) -> tuple[bytes, bytes]:
    """Packs ``data`` into ``(literals, control)``. Deterministic: greedy
    longest match over a hash chain of word pairs, nearest first on ties."""
    words = _words(data)
    count = len(words)
    heads: dict[tuple[int, int], int] = {}
    previous = [-1] * count
    control = bytearray()
    literals: list[int] = []
    position = 0
    literal_start = 0

    def insert(index: int) -> None:
        if index + 1 < count:
            key = (words[index], words[index + 1])
            previous[index] = heads.get(key, -1)
            heads[key] = index

    def sequence(literal_count: int, match_code: int, distance: int) -> None:
        control.append((min(literal_count, 15) << 4) | min(match_code, 15))
        if literal_count >= 15:
            _extend(control, literal_count - 15)
        if match_code:
            control.extend(struct.pack("<H", distance - 1))
            if match_code >= 15:
                _extend(control, match_code - 15)

    while position < count:
        best = 0
        best_distance = 0
        if position + 1 < count:
            candidate = heads.get((words[position], words[position + 1]), -1)
            steps = 0
            while candidate >= 0 and position - candidate <= MAX_DISTANCE and steps < _CHAIN:
                length = 0
                while position + length < count and words[candidate + length] == words[position + length]:
                    length += 1
                if length > best:
                    best, best_distance = length, position - candidate
                candidate = previous[candidate]
                steps += 1
        if best >= MIN_MATCH:
            literals.extend(words[literal_start:position])
            sequence(position - literal_start, best - MIN_MATCH + 1, best_distance)
            for index in range(position, position + best):
                insert(index)
            position += best
            literal_start = position
        else:
            insert(position)
            position += 1
    literals.extend(words[literal_start:])
    sequence(count - literal_start, 0, 0)
    return struct.pack(f"<{len(literals)}I", *literals), bytes(control)


def lead(literals: bytes, control: bytes) -> int:
    """How far, in bytes, the output may run ahead of the literal read
    position while decoding: the gap an in-place decode needs between the
    output start and the literal stream's start."""
    out = 0
    literal = 0
    most = 0
    at = 0

    def extension(value: int) -> int:
        nonlocal at
        while True:
            more = control[at]
            at += 1
            value += more
            if more != 255:
                return value

    while at < len(control):
        token = control[at]
        at += 1
        count = token >> 4
        if count == 15:
            count = extension(count)
        out += count
        literal += count
        match = token & 15
        if not match:
            continue
        at += 2
        if match == 15:
            match = extension(match)
        out += match + MIN_MATCH - 1
        most = max(most, out - literal)
    if literal * 4 != len(literals):
        raise ValueError("word LZ literals do not match their control stream")
    return most * 4


def unpack(literals: bytes, control: bytes, size: int) -> bytes:
    """Decodes a packed blob of ``size`` bytes, refusing any malformed stream."""
    source = _words(literals)
    if size % 4:
        raise ValueError("word LZ output must be a whole number of words")
    out: list[int] = []
    literal = 0
    at = 0

    def extension(value: int) -> int:
        nonlocal at
        while True:
            if at >= len(control):
                raise ValueError("word LZ length runs past the control stream")
            more = control[at]
            at += 1
            value += more
            if more != 255:
                return value

    while at < len(control):
        token = control[at]
        at += 1
        literal_count = token >> 4
        if literal_count == 15:
            literal_count = extension(literal_count)
        if literal_count > len(source) - literal or len(out) + literal_count > size // 4:
            raise ValueError("word LZ literals run past their stream or the output")
        out.extend(source[literal:literal + literal_count])
        literal += literal_count
        match = token & 15
        if not match:
            continue
        if len(control) - at < 2:
            raise ValueError("word LZ distance is truncated")
        distance = struct.unpack_from("<H", control, at)[0] + 1
        at += 2
        if match == 15:
            match = extension(match)
        match += MIN_MATCH - 1
        if distance > len(out) or len(out) + match > size // 4:
            raise ValueError("word LZ match is outside the output")
        for _ in range(match):
            out.append(out[-distance])
    if len(out) != size // 4 or literal != len(source):
        raise ValueError("word LZ stream does not decode to its stated size")
    return struct.pack(f"<{len(out)}I", *out)
