"""Execution boundary: contract diagnostics, device behavior and one fallback.

Unsupported is data here. Device implementations never choose execution policy.
Unexpected Python exceptions remain errors, in every mode.
"""
from dataclasses import dataclass

from emulator.hardware import UnsupportedDevice


@dataclass(frozen=True)
class Access:
    cpu: int
    address: int
    size: int
    write: bool
    value: int


@dataclass(frozen=True)
class Unsupported:
    reason: str
    behavior: object = None


def access_device(device, access, *, discovery=False):
    if device is None:
        return Unsupported(f'Unknown MMIO {access.address:#x}')
    contract = getattr(device, 'access_contract', None)
    # Strict adapters keep their checked entry points, including Python host-
    # edit errors and instrumentation. Discovery preflights without effects so
    # a rejected contract can select a controller continuation before mutation.
    if discovery and contract is not None:
        rejected = contract(access)
        if rejected is not None:
            return rejected
    try:
        if access.write:
            device.write(access.cpu, access.address, access.size, access.value)
            return None
        return device.read(access.cpu, access.address, access.size)
    except UnsupportedDevice as error:
        return Unsupported(str(error))
