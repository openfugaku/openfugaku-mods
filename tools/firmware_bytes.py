"""Bounded-memory inversion of a checked firmware container range."""
import hashlib
import io

INVERT = bytes(255 - n for n in range(256))
CHUNK = 1024 * 1024


def read_inverted_input(path, *, size, offset=0, length=None):
    """Invert a bounded firmware range for an emulator run without hashing it."""
    return _read_inverted(path, size=size, offset=offset, length=length)


def read_inverted(path, *, sha256, size, offset=0, length=None, hash_factory=hashlib.sha256):
    """Invert a selected range while verifying the same complete byte stream.

    BytesIO.getvalue shares its completed immutable storage. Chunking avoids
    simultaneously retaining full original, inverted and sliced containers.
    """
    return _read_inverted(path, size=size, offset=offset, length=length,
                          expected_sha256=sha256, hash_factory=hash_factory)


def _read_inverted(path, *, size, offset=0, length=None, expected_sha256=None,
                   hash_factory=hashlib.sha256):
    if type(size) is not int or type(offset) is not int or not 0 <= offset <= size:
        raise ValueError('Invalid firmware container extent')
    length = size - offset if length is None else length
    if type(length) is not int or not 0 <= length <= size - offset:
        raise ValueError('Invalid inverted firmware range')
    with path.open('rb') as source:
        if source.seek(0, 2) != size:
            raise ValueError('Firmware container size mismatch')
        source.seek(0)
        output = io.BytesIO()
        if length:
            output.seek(length - 1)
            output.write(b'\0')
            output.seek(0)
        digest = hash_factory() if expected_sha256 is not None else None
        position = 0
        while position < size:
            block = source.read(min(CHUNK, size - position))
            if not block:
                raise ValueError('Firmware container truncated during read')
            if digest is not None:
                digest.update(block)
            begin, end = max(offset, position), min(offset + length, position + len(block))
            if begin < end:
                output.write(block[begin-position:end-position].translate(INVERT))
            position += len(block)
        if source.read(1):
            raise ValueError('Firmware container size changed during read')
        if digest is not None and digest.hexdigest() != expected_sha256:
            raise ValueError('Firmware container hash mismatch')
        return output.getvalue()
