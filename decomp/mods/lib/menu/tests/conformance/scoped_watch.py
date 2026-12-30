"""Passive gate observers; the native runtime owns all memory hooks.

``ScopedWatch`` returns the existing access-probe receipt, so checks.py keeps
its store/read policy. ``WriterProbe`` can share Walker's execution breakpoint
handler: union ``targets`` with its UI witnesses and call ``observe`` first.
Neither observer substitutes a callee, skips an instruction or writes guest
state. All records come from the shared runtime.
"""
from __future__ import annotations

from dataclasses import dataclass

from decomp.mods.lib.menu.tests.conformance.compiler_layout import field
from decomp.mods.lib.menu.tests.conformance.checks import BACKUPS, physical


class WatchError(RuntimeError):
    """An incomplete observer cannot establish an invariant."""


def union_ranges(ranges):
    """Canonical half-open DRAM extents; combine overlapping/adjacent watches."""
    result = []
    for start, end in sorted(ranges):
        if type(start) is not int or type(end) is not int or not 0 <= start < end <= 0x40000000:
            raise ValueError('Watch ranges must be canonical half-open DRAM extents')
        if result and start <= result[-1][1]:
            result[-1] = (result[-1][0], max(end, result[-1][1]))
        else:
            result.append((start, end))
    if not result:
        raise ValueError('At least one protected range is required')
    return tuple(result)


@dataclass(frozen=True)
class WatchPlan:
    images: tuple
    custom_slots: tuple
    ranges: tuple


def protected_plan(layout, image_bases=BACKUPS):
    """Use compiler-derived image/slot sizes, never independent byte constants.

    The gate's three existing images are the default. A settings fixture can
    additionally pass its active image at 0xbe0a00; this does not shrink the
    gate's coverage or change checks.py's policy.
    """
    image_bases = tuple(image_bases)
    size = layout['structs']['backup']['bytes']
    blocks = field(layout, 'backup', 'blocks')
    if type(size) is not int or size <= 0 or not 0 <= blocks['offset'] < blocks['offset'] + blocks['bytes'] <= size:
        raise ValueError('Custom slots must lie inside the compiled backup image')
    images = tuple((base, base + size) for base in image_bases)
    custom = tuple((base + blocks['offset'], base + blocks['offset'] + blocks['bytes']) for base in image_bases)
    return WatchPlan(images, custom, union_ranges((*images, *custom)))


class ScopedWatch:
    """One bounded access epoch. Unsupported native scoped mode fails closed.

    Call ``state`` before ``end`` to feed the unchanged gate checks. ``end``
    also retains that final receipt as ``receipt`` and removes native watches,
    including when the surrounding operation raises. Writer-entry probes are
    separate because Walker also needs key/renderer execution witnesses.
    """
    def __init__(self, board, ranges, *, limit=1_000_000):
        if type(limit) is not int or not 0 < limit <= 4_194_304:
            raise ValueError('Observer requires a bounded positive record limit')
        self.board, self.ranges, self.limit = board, union_ranges(ranges), limit
        self.active = False
        self.receipt = None

    def begin(self):
        if self.active:
            raise WatchError('Scoped watch is already active')
        native = self.board.native
        begin = getattr(native, 'memory_watch_begin', None)
        if begin is None:
            raise WatchError('Native runtime lacks memory_watch_begin')
        if native.memory_watch_enabled():
            raise WatchError('Another access observer is active')
        begin(list(self.ranges), limit=self.limit)
        self.active = True
        self.receipt = None
        return self

    def state(self):
        if not self.active:
            raise WatchError('Access receipt requires an active watch')
        receipt = self.board.native.memory_watch_state()
        # Preserve the native sticky violation and record schema. A runtime
        # returning the wrong ranges cannot prove absence for the requested set.
        if not receipt.get('enabled') or tuple(map(tuple, receipt.get('ranges', ()))) != self.ranges:
            receipt = {**receipt, 'violation': receipt.get('violation') or 'Native access watch coverage differs'}
        return receipt

    def end(self, receipt=None):
        if not self.active:
            return self.receipt
        try:
            self.receipt = self.state() if receipt is None else receipt
        finally:
            try:
                self.board.native.memory_watch_end()
            finally:
                self.active = False
        return self.receipt

    def __enter__(self):
        return self.begin()

    def __exit__(self, *_exception):
        self.end()


WRITERS = {
    0x949e54: 'custom-journal-refresh',
    0x8b64f8: 'inline-write-block',
    0x9c91a0: 'device-parameter-write',
    0x948df8: 'parameter-byte-write',
    0x8aabb4: 'profile-setting-write',
    0x8a091c: 'profile-setting-write-forward',
    0x8b5de8: 'copy-profile-settings',
    0x8a09ac: 'copy-profile-settings-forward',
}


class CopyProbe:
    """Exact app_copy_bytes entry observations for a single Apply key."""
    entry=0x9bf68c
    end=0x9bf824
    returns=(0x8a3970,0x8a39ac)
    targets=tuple(pc+alias for pc in (entry,*returns) for alias in (0,0x40000000))

    def __init__(self,board,images,*,limit=4096):
        for pc,word in ((self.entry,'f0082de9'),(0x8a396c,'466f04eb'),(0x8a39a8,'376f04eb')):
            if board.read_memory(pc,4,0)!=bytes.fromhex(word):
                raise WatchError('Stock copy observer instruction differs at '+hex(pc))
        self.board,self.images,self.limit=board,images,limit
        self.calls=[]
        self.active={}

    def observe(self,cpu,core,pc):
        from fujimod.emulator.registers import GENERAL, LR
        pc=physical(pc)
        if pc in self.returns:
            call=self.active.get(core)
            if call and physical(call['lr'])==pc:
                call['returned_instructions']=self.board.instructions
                self.active.pop(core)
            return True
        if pc!=self.entry:return False
        destination,source,count=(cpu.reg_read(register) for register in GENERAL[:3])
        source_physical=physical(source)
        if any(source_physical<end and start<source_physical+count for start,end in self.images):
            if len(self.calls)>=self.limit:raise WatchError('Copy entry probe exceeded its record bound')
            call=dict(core=core,pc=pc,destination=destination,source=source,
                                   count=count,lr=cpu.reg_read(LR),instructions=self.board.instructions,
                                   ticks=self.board.virtual_ticks)
            self.calls.append(call);self.active[core]=call
        return True

    def receipt(self,probe):
        result=[]
        for call in self.calls:
            start=physical(call['source']);end=start+call['count']
            reads=[r for r in probe['records'] if r['source'] in ('cpu-read','cpu-exclusive-read')
                   and r['core']==call['core'] and start<=r['physical'] and r['physical']+r['size']<=end
                   and self.entry<=physical(r['pc'])<self.end
                   and call['instructions']<=r['instructions']<call.get('returned_instructions',call['instructions'])]
            spans=union_ranges([(r['physical'],r['physical']+r['size']) for r in reads]) if reads else ()
            result.append(dict(call,read_spans=spans,read_count=len(reads),
                               read_pcs=sorted({r['pc'] for r in reads})))
        return result


class WriterProbe:
    """Bounded passive execution-entry receipts compatible with forbidden_writers.

    Walker owns installing/clearing the union of ``targets`` and its other
    breakpoints. Returning False from ``observe`` delegates a non-writer hit
    to that existing handler. Reads of request fields are observer/model reads,
    distinguished from CPU reads by the native access receipt.
    """
    targets = tuple(sorted(address + alias for address in WRITERS for alias in (0, 0x40000000)))

    def __init__(self, board, layout, *, limit=100_000, regions=()):
        if type(limit) is not int or not 0 < limit <= 4_194_304:
            raise ValueError('Writer probe requires a bounded positive record limit')
        self.board, self.layout, self.limit = board, layout, limit
        self.calls = []
        self.violation = None
        self.branches = {}
        self.pending_callers = {}
        # Mods are compiled with -marm. Observe their actual B/BL and register
        # branch instructions as well as writer entries, so tail calls retain
        # their source even when the architectural LR belongs to stock code.
        for lo, hi in regions:
            start,end=(lo+3)&~3,hi&~3
            code = board.read_memory(start, end-start, 0) if start<end else b''
            for offset in range(0, len(code), 4):
                word = int.from_bytes(code[offset:offset+4], 'little')
                if word & 0x0e000000 == 0x0a000000 or word & 0x0ffffff0 in (0x012fff10,0x012fff30):
                    self.branches[start+offset] = word
        self.targets = tuple(sorted(set(self.targets) | {pc+alias for pc in self.branches for alias in (0,0x40000000)}))

    def observe(self, cpu, core, pc):
        from fujimod.emulator.registers import GENERAL, LR, SP, CPSR
        entry = physical(pc)
        if entry in self.branches:
            word = self.branches[entry]
            flags = cpu.reg_read(CPSR)
            n,z,c,v = (bool(flags & 1<<bit) for bit in (31,30,29,28))
            condition = word >> 28
            passed = (z,not z,c,not c,n,not n,v,not v,c and not z,
                      not c or z,n==v,n!=v,not z and n==v,z or n!=v,True,False)[condition]
            self.pending_callers.pop(core,None)
            if passed:
                if word & 0x0e000000 == 0x0a000000:
                    delta=word & 0xffffff
                    if delta & 0x800000:delta-=1<<24
                    target=physical((pc+8+delta*4)&0xffffffff)
                else:
                    target=physical(cpu.reg_read((*GENERAL,SP,LR)[word&15])&~1) if word&15<15 else None
                if target in WRITERS:self.pending_callers[core]=(target,pc)
            return True
        if entry not in WRITERS:
            return False
        if self.violation:
            raise WatchError(self.violation)
        if len(self.calls) == self.limit:
            self.violation = f'Writer probe exceeded its {self.limit} record bound'
            raise WatchError(self.violation)
        args = [cpu.reg_read(register) for register in GENERAL[:4]]
        detail = {}
        flash = entry in (0x949e54, 0x8b64f8, 0x9c91a0, 0x948df8)
        if entry in (0x949e54, 0x8b64f8):
            custom = True
        elif entry in (0x8aabb4, 0x8a091c):
            custom = 0 <= args[3] <= 6
        elif entry in (0x8b5de8, 0x8a09ac):
            custom = 0 <= args[1] <= 6
        else:
            if entry == 0x9c91a0:
                request = self.layout['structs']['request']['fields']
                values = []
                for name in ('first', 'second'):
                    member = request[name]
                    values.append(int.from_bytes(self.board.read_memory(args[0] + member['offset'], member['bytes'], core), 'little'))
                length, offset = values
            else:
                length, offset = args[1:3]
            blocks = field(self.layout, 'backup', 'blocks')
            custom = offset < blocks['offset'] + blocks['bytes'] and offset + length > blocks['offset']
            detail = {'length': length, 'offset': offset}
        lr = cpu.reg_read(LR)
        pending = self.pending_callers.pop(core,None)
        source = {'caller_pc':pending[1]} if pending and pending[0]==entry else {}
        self.calls.append(dict(pc=pc, name=WRITERS[entry], core=core, lr=lr, args=args, **source,
                               instructions=self.board.instructions, custom_slot_path=custom,
                               flash_path=flash, **detail))
        return True
