"""Physical peripheral IRQ ownership from controller routing, never handlers.

Vector addresses, source selection and priority are interpreted by the IRQ
controller. A peripheral only drives its wired line. This bounded interface
requires one CPU owner while an operation is outstanding.
"""
from .hardware import UnsupportedDevice


def source_route(board,line):
    owners=[cpu for cpu,bank in enumerate(board.interrupts.banks) if bank.enabled&(1<<line)]
    if len(owners)!=1:raise UnsupportedDevice('Peripheral requires one enabled IRQ owner')
    return dict(cpu=owners[0],line=line)
