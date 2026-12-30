"""Passive, bounded witness for three documented X-T20 canonical-header stores.

This predicts only actually reached stock stores; it never masks an arbitrary header change.
"""
import json

HEADER = 0x11d5d80
FIELD = 0x1145534
KIND = 0x1145528
STORES = {0xcddf60: 'ba40c3e1', 0xcddec4: '0c20c3e5', 0xcdcf1c: '0f20c4e5'}


def valid_header(header):
    assert len(header) == 16 and header[0] == 0 and header[14] == 0xaa, header.hex()
    assert header[15] == (-sum(header[1:15]) & 255), header.hex()


def predict_store(header, pc, registers, field, kind):
    """Require the known store's exact address, operand and native input."""
    predicted = bytearray(header)
    if pc == 0xcddf60:
        assert registers[3] == HEADER
        value = registers[4] & 0xffff
        assert value == field, (value, field)
        predicted[10:12] = value.to_bytes(2, 'little')
    elif pc == 0xcddec4:
        assert registers[3] == HEADER and kind in (0, 3, 4)
        flag = 0 if kind == 0 else 1
        assert registers[4] == flag
        value = (predicted[12] & ~2) | (flag << 1)
        assert registers[2] & 255 == value
        predicted[12] = value
    elif pc == 0xcdcf1c:
        assert registers[4] == HEADER
        value = -sum(predicted[:15]) & 255
        assert registers[2] & 255 == value
        predicted[15] = value
    else:
        raise AssertionError(('unknown header writer', hex(pc)))
    return bytes(predicted)


class HeaderWitness:
    """Observe pre-store registers, then let the native instruction execute.

    Same instruction-point continuation used by test_xt20_graph_inputs. The
    128 changed-store and 4096 observation bounds are sticky. Every same-value
    store is still validated; its receipt keeps a count and first/last sample.
    """
    def __init__(self, board, output):
        self.board, self.output = board, output
        self.before = self.predicted = bytes(board.read_physical(HEADER, 16))
        valid_header(self.before)
        self.events = []
        self.same_value = {}
        self.observations = 0
        self.pending = None
        self.original_run = board.run
        self.active = False

    def save(self):
        actual = bytes(self.board.read_physical(HEADER, 16))
        (self.output / 'canonical-header-before.bin').write_bytes(self.before)
        (self.output / 'canonical-header-actual.bin').write_bytes(actual)
        (self.output / 'canonical-header-predicted.bin').write_bytes(self.predicted)
        (self.output / 'canonical-header-witness.json').write_text(json.dumps(
            dict(before=self.before.hex(), predicted=self.predicted.hex(), actual=actual.hex(),
                 events=self.events, same_value=self.same_value,
                 observations=self.observations, pending=self.pending), indent=2) + '\n')

    def begin(self):
        for core in range(len(self.board.cpus)):
            self.board.native.instruction_points(core, list(STORES))
        self.board.run = self.run
        self.active = True
        return self

    def observe(self, core, pc):
        from fujimod.emulator.registers import GENERAL, SP, LR
        cpu = self.board.cpus[core]
        registers = [cpu.reg_read(register) for register in GENERAL]
        header = bytes(self.board.read_physical(HEADER, 16))
        field = int.from_bytes(self.board.read_physical(FIELD, 2), 'little')
        kind = self.board.read_physical(KIND, 1)[0]
        event = dict(core=core, pc=hex(pc), lr=hex(cpu.reg_read(LR)),
                     sp=hex(cpu.reg_read(SP)), registers=registers, field=field, kind=kind,
                     before=header.hex(), instructions=self.board.instructions)
        self.observations += 1
        self.pending = event
        self.save()  # retain even a rejected writer/input
        assert self.observations <= 4096, 'canonical header observation limit'
        assert pc in STORES and bytes(self.board.read_memory(pc, 4, core)).hex() == STORES[pc]
        assert header == self.predicted, ('unwitnessed header change', event)
        self.predicted = predict_store(header, pc, registers, field, kind)
        event['predicted'] = self.predicted.hex()
        self.retain(event)
        self.pending = None
        self.save()

    def retain(self, event):
        # This is called only after the full store/input checks above. Compacting
        # a same-value receipt does not skip an instruction or an invariant.
        if event['predicted'] != event['before']:
            self.events.append(event)
            assert len(self.events) <= 128, 'canonical changed-store witness limit'
        else:
            prior = self.same_value.setdefault(event['pc'], dict(count=0, first=event))
            prior['count'] += 1
            prior['last'] = event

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
            assert observed or self.board.instructions > before, 'instruction witness made no progress'

    def check(self):
        self.save()
        actual = bytes(self.board.read_physical(HEADER, 16))
        assert actual == self.predicted, 'unwitnessed canonical header change'
        valid_header(actual)

    def end(self):
        if self.active:
            self.save()
            self.board.run = self.original_run
            for core in range(len(self.board.cpus)):
                self.board.native.instruction_points(core, [])
            self.active = False
