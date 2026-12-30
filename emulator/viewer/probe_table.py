"""Instruction probes by code address, whichever instruction set the code uses."""


def code_address(pointer):
    """Where a function's code starts. A pointer or symbol of a Thumb function
    is odd; the bit selects the instruction set and is not part of the address."""
    return pointer & ~1


class ProbeTable(dict):
    """Callbacks by code address. Function pointers and symbols work as keys as
    they are: a point left on a Thumb function's odd address would never hit."""

    def __init__(self, probes=()):
        super().__init__()
        for address, callbacks in dict(probes).items():
            self[address] = callbacks

    def __setitem__(self, address, callbacks):
        super().__setitem__(code_address(address), callbacks)

    def __getitem__(self, address):
        return super().__getitem__(code_address(address))

    def __delitem__(self, address):
        super().__delitem__(code_address(address))

    def __contains__(self, address):
        return super().__contains__(code_address(address))

    def get(self, address, default=None):
        return super().get(code_address(address), default)

    def setdefault(self, address, default=None):
        return super().setdefault(code_address(address), default)

    def pop(self, address, *default):
        return super().pop(code_address(address), *default)
