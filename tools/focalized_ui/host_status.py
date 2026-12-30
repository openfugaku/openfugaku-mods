"""The display host's published frame progress (focalized-ui/host.h)."""
import ctypes


class HostStatus(ctypes.Structure):
    _fields_ = [(name, ctypes.c_uint32) for name in
                ('laid_out', 'requested', 'presented', 'last_input')]


def host_status_addresses(symbols):
    base = symbols['FM_FocalHostStatus']
    return {name: base + getattr(HostStatus, name).offset
            for name, _ in HostStatus._fields_}


def host_word(camera, field):
    address = host_status_addresses(camera.symbols)[field]
    return int.from_bytes(camera.board.read_memory(address, 4, 0), 'little')
