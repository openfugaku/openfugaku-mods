"""A guarded isolated call on a strict XP4 board, through the board's driver session."""
import json

from fujimod._native import emulator as native
from fujimod.emulator import registers
from fujimod.emulator.processor import register_name


class Machine:
    """A one-core XP4 board with physical memory access and a guarded driver call."""

    def __init__(self, ram_size=0x4000000):
        self.board = native.Board.from_xp4(json.dumps(dict(
            ram_size=ram_size, cores=1, discovery=False, cbar=0xffff0000,
            cpu_backend='unicorn')))
        self.ram_size = ram_size

    def write(self, address, data):
        self.board.physical_write(address, bytes(data))

    def read(self, address, size):
        return bytes(self.board.physical_read(address, size))

    def reg_write(self, register, value):
        self.board.reg_write(0, register_name(registers.NAMES[register]), value & 0xffffffff)

    def reg_read(self, register):
        return self.board.reg_read(0, register_name(registers.NAMES[register]))

    def call(self, executable, writable, return_address, *, store_limit=4096, max_instructions=10000):
        """Runs from the current registers until `return_address`; returns the guard's result:
        returned, failure and the recorded stores (core, pc, address, width, value)."""
        board = self.board
        board.driver_select_core(0)
        board.driver_begin(json.dumps(dict(
            core=0, inject_interrupts=False, deliver_faults=False,
            memory=dict(aliases=[], observed=[[0, self.ram_size]]), return_address=return_address,
            breakpoints=[], stop_addresses=[], unarmed=[], ranges=[list(r) for r in executable],
            vectors=[], vector_opcode=0xe59ff018, stack=list(writable[-1]),
            allowed_stores=[list(r) for r in writable], record_stores=True, include_stack=True,
            store_limit=store_limit, coverage=False, count_ranges=[], trace=0,
            coprocessor_guard=True, device_policy=dict(mmio=[], model_readable=[], model_writable=[]))),
            4096)
        failure, returned = None, False
        start = sum(board.instructions)
        while not returned and failure is None:
            remaining = max_instructions - (sum(board.instructions) - start)
            if remaining <= 0:
                failure = 'Instruction bound reached'
                break
            board.driver_resume(None)
            count = sum(board.instructions)
            try:
                board.run(remaining, 50, None, None)
            except Exception as error:  # the guard's refusal ends the call
                failure = str(error)
                break
            event = json.loads(board.driver_state())['event']
            if event is not None and event['kind'] == 'return':
                returned = True
            elif event is not None and event['kind'] == 'failure':
                failure = event['message']
            elif event is not None:
                failure = f'unexpected driver event {event}'
            elif self.reg_read('pc') == return_address:
                returned = True
            elif sum(board.instructions) == count:
                failure = 'Isolated driver made no instruction progress'
        state = json.loads(board.driver_state())
        if failure is None and state['guard']['halt'] is not None:
            failure = str(state['guard']['halt'])
        if failure is None and json.loads(board.failure()) is not None:
            failure = json.loads(board.failure())
        board.driver_end()
        stores = [(0, r['pc'], r['physical'], r['width'], r['value']) for r in state['records']]
        return dict(returned=returned, failure=failure, stores=stores)
