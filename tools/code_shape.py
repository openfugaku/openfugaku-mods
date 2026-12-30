"""Recognize a known stock routine by digest, without holding its instructions.

A `Shape` stands for a run of 32-bit instruction words: how many there are,
which ones the caller checks itself (an address, a call), and the SHA-256 of
the rest. `python -m tools.code_shape FIRMWARE ADDRESS WORDS [OPEN,...]` prints
the shape of a routine in an update.
"""
import hashlib
import struct


class Shape:
    def __init__(self, count, opened, sha256):
        self.count, self.open, self.sha256 = count, frozenset(opened), sha256

    def __len__(self):
        return self.count

    def matches(self, words):
        words = tuple(words)
        return len(words) == self.count and digest(words, self.open) == self.sha256


def digest(words, opened=()):
    """The SHA-256 of `words`, with the `opened` ones read as zero."""
    fixed = [0 if index in opened else word for index, word in enumerate(words)]
    return hashlib.sha256(struct.pack(f'<{len(fixed)}I', *fixed)).hexdigest()


def matches(pattern, words):
    """Whether `words` have a Shape, or equal a short tuple in which None is a word the caller checks."""
    if isinstance(pattern, Shape):
        return pattern.matches(words)
    words = tuple(words)
    return len(words) == len(pattern) and all(want is None or want == got for want, got in zip(pattern, words))


def main(argv=None):
    import argparse

    from tools.bringup.locators.firmware_image import FirmwareImage

    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('firmware')
    parser.add_argument('address', type=lambda text: int(text, 0))
    parser.add_argument('words', type=int)
    parser.add_argument('open', nargs='?', default='', help='indexes of the words the caller checks')
    args = parser.parse_args(argv)
    opened = tuple(int(index) for index in args.open.split(',') if index)
    words = FirmwareImage(args.firmware).words(args.address, args.words)
    print(f'Shape({args.words}, {opened}, {digest(words, opened)!r})')


if __name__ == '__main__':
    main()
