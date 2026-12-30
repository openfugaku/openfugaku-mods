"""Explicit idle transfer-control implementation, with no sample completion."""
from .control_registers import SerialAudioControlRegisters
from ..audio_transfer_control import arm


class SerialAudioTransferControlRegisters(SerialAudioControlRegisters):
    def __init__(self, board):
        super().__init__(board)
        arm(self)
