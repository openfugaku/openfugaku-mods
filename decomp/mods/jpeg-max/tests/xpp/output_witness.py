"""Bounded, read-only instruction observer of live JPEG channel ownership."""
import json
import struct


class OutputWitness:
    def __init__(self, camera, output):
        self.camera, self.board, self.output = camera, camera.board, output
        self.events = []
        self.original_run = self.board.run
        self.entry = camera.symbols['jpeg_encoder_program']

    def __enter__(self):
        for core in range(len(self.board.cpus)):
            self.board.native.instruction_points(core, [self.entry])
        self.board.run = self.run
        return self

    def observe(self, core, pc):
        from fujimod.emulator.registers import GENERAL
        assert pc == self.entry
        assert bytes(self.board.read_memory(pc, 4, core)) == bytes.fromhex('70482de9')
        channel = self.board.cpus[core].reg_read(GENERAL[0])
        request = channel - 0xa0
        word = self.camera.word
        records = bytes(self.board.read_physical(
            self.camera.symbols['record_group_object_records'], 512 * 36))
        owners = []
        for offset in range(0, len(records), 36):
            frame, group, mode, code = struct.unpack_from('<hBBh', records, offset)
            if not frame:
                break
            if group == 0x27:
                kind, base, size = struct.unpack_from('<3I', records, offset + 8)
                owners.append(dict(frame=frame, mode=mode, code=code, kind=kind, base=base, size=size))
        self.events.append(dict(instructions=self.board.instructions, core=core, channel=channel,
            kind=word(request + 12), tag=word(request + 0xd8), width=word(channel + 12),
            destination=word(channel + 0x18), capacity=word(channel + 0x1c),
            bound=word(channel + 0x20), owners=owners))
        assert len(self.events) <= 32, 'JPEG observation bound'
        self.output.write_text(json.dumps(self.events, indent=2))

    def run(self, limit, **kwargs):
        assert not kwargs, kwargs
        target = self.board.instructions + limit
        while self.board.instructions < target:
            before = self.board.instructions
            self.original_run(target - before)
            observed = False
            while (event := self.board.native.instruction_event()) is not None:
                observed = True
                self.observe(*event)
                self.board.native.instruction_resume(*event)
            assert observed or self.board.instructions > before

    def __exit__(self, *exception):
        self.board.run = self.original_run
        for core in range(len(self.board.cpus)):
            self.board.native.instruction_points(core, [])
