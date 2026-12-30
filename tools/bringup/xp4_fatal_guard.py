"""Attach phase-specific diagnostic fatal stops to an XP4 application board.

The caller supplies every target with the instruction word it read from the
located source. Byte identity alone does not establish that a target is fatal
or that a ROM/loader/application phase has begun; those are the caller's
independently checked diagnostic inputs. No target set is provided here and
this helper does not qualify a run.
"""


class FatalGuard:
    def __init__(self, board, targets):
        if board.instruction_observer is not None:
            raise ValueError('The board already has an instruction observer')
        if not targets:
            raise ValueError('Fatal guard needs explicitly checked phase targets')
        checked = {}
        for phase, rows in targets.items():
            if not isinstance(phase, str) or not phase or not rows:
                raise ValueError('Every phase needs diagnostic fatal targets')
            addresses = set()
            for row in rows:
                address, size, word = row['address'], row['size'], row['word']
                if (type(address) is not int or address < 0 or address % 4 or size != 4 or
                        type(word) is not int or not 0 <= word <= 0xffffffff or not row.get('basis')):
                    raise ValueError('Invalid diagnostic fatal target')
                addresses.add(address)
            if len(addresses) != len(rows):
                raise ValueError('Duplicate fatal target in phase')
            checked[phase] = sorted(addresses)
        self.board = board
        self.targets = checked
        self.phase = None
        self.failure = None
        board.instruction_observer = self.observe

    def set_phase(self, phase):
        """Switch stops only at a host boundary after independently verifying the phase."""
        if self.failure is not None:
            raise RuntimeError('A fatal guard cannot resume after a hit')
        if phase not in self.targets:
            raise ValueError('Unknown diagnostic fatal phase')
        # A refusal partway through is terminal to the caller; never keep running
        # with a partially armed set of cores.
        self.phase = None
        for core in range(len(self.board.cpus)):
            self.board._native.instruction_points(core, self.targets[phase])
        self.phase = phase

    def observe(self, cpu, core, pc):
        if self.phase is None or pc not in self.targets[self.phase]:
            raise RuntimeError('Unexpected instruction observation while fatal guard is active')
        self.failure = dict(phase=self.phase, core=core, pc=pc,
                            instructions=self.board.instructions, tick=self.board.virtual_ticks)
        raise RuntimeError(f'Firmware fatal stop in {self.phase} on core {core} at {pc:#x}')
