"""Read-only native construction witness; selected LCD copies use _published.

REC may already be constructing another refresh when a full copy is selected.
Observe the return from stock's render call instead of requiring global idle.
No callee is replaced and no register, RAM, pixel or device state is changed.
"""
import struct
import json
import subprocess
from fujimod.emulator.registers import GENERAL, LR, SP
from tools.emulator.prepare.core_devices import graphics_snapshot


def configure_layout(gate,root,out):
    """Compile the header contract from the current checkout."""
    from decomp.mods.lib.menu.tests.conformance.working_source import WorkingSource
    directory=out.resolve()/'compiler-layout'
    source=WorkingSource(root)
    script=source.root/'decomp/mods/lib/menu/tests/conformance/compiler_layout.py'
    with (out/'compiler-layout.log').open('w') as log:
        subprocess.run(source.command(script,'--out',directory),cwd=source.root,
            env=source.environment(),stdout=log,stderr=subprocess.STDOUT,check=True)
    provenance=source.provenance
    contract=json.loads((directory/'contract.json').read_text())
    gate.check_policy.configure(contract['layout'])
    return dict(contract=contract,source=provenance)


class PublicationWitness:
    # overlay_prepare_event_view, after its alternate/ordinary renderer calls.
    # Stock instructions at both sites are ldmia sp!,{r4-r7,r11,pc}.
    RETURNS=(0x19d6cb8,0x19d6cc8)
    CONTROL=0xf73bb8

    def __init__(self,board,extra_sites=(),listener=None):
        self.board=board;self.returns=[];self.controls=[];self.enabled=False
        self.extra_sites=extra_sites;self.listener=listener;self.copies=[]
        self.graphics=lambda:graphics_snapshot(board)
        self._seen_gpu_jobs=self.graphics()['jobs_completed']
        for pc in self.RETURNS:
            assert board.read_memory(pc,4,0)==struct.pack('<I',0xe8bd88f0),hex(pc)

    def word(self,address,core=0):
        return int.from_bytes(self.board.read_memory(address,4,core),'little')

    def branch(self,ret,core):
        site=ret-4;physical=site&~0x40000000
        if not 0x1000<=physical<0x20000000:return None
        word=self.word(site,core)
        if word&0x0ffffff0==0x012fff30:
            return dict(site=hex(site),word=hex(word),indirect_register=word&15)
        if word&0x0f000000!=0x0b000000:return None
        offset=word&0xffffff
        if offset&0x800000:offset-=1<<24
        return dict(site=hex(site),word=hex(word),target=hex((site+8+offset*4)&0xffffffff))

    def observe(self,cpu,core,address):
        gpu=self.graphics()
        if gpu['jobs_completed']>self._seen_gpu_jobs:
            job=gpu['last_job'] or {}
            if job.get('operation')=='copy' and job.get('completed') is True:
                self.copies.append(dict(completed_job=gpu['jobs_completed'],
                    observation='retained native copy',observed_instructions=self.board.instructions,
                    **{key:job[key] for key in ('destination','bytes','sha256')}))
                if len(self.copies)>4096:raise RuntimeError('Publication copy observer limit exceeded')
            self._seen_gpu_jobs=gpu['jobs_completed']
        pc=address&~0x40000000
        event=dict(pc=hex(address),core=core,instructions=self.board.instructions,
                   tick=self.board.virtual_ticks)
        if pc in self.RETURNS:
            event.update(scene=cpu.reg_read(GENERAL[4]),
                completed_job=self.graphics()['jobs_completed'],
                packet_token=self.board.read_memory(0x18d0ca6,1,core)[0],
                copied_command=self.word(0x18d0ca4,core)&0xffff)
            self.returns.append(event)
        elif pc==self.CONTROL:
            lr=cpu.reg_read(LR);fp=cpu.reg_read(GENERAL[11]);seen=set()
            event.update(lr=hex(lr),sp=hex(cpu.reg_read(SP)),fp=hex(fp),
                setting=hex(self.word(0xcb05d8,core)),
                execution=[hex(self.word(0xcb05d8+0xc0dc+4*i,core)) for i in range(5)],
                direct_call=self.branch(lr,core),frames=[])
            for _ in range(16):
                physical=fp&~0x40000000
                if fp in seen or not 0x1004<=physical<0x20000000-4:break
                seen.add(fp)
                prev,ret=struct.unpack('<2I',self.board.read_memory(fp-4,8,core))
                event['frames'].append(dict(fp=hex(fp),previous_fp=hex(prev),
                    return_pc=hex(ret),call=self.branch(ret,core)))
                if prev<=fp or prev-fp>0x10000:break
                fp=prev
            self.controls.append(event)
        if self.listener:self.listener(cpu,core,address)
        if len(self.returns)+len(self.controls)>4096:raise RuntimeError('Publication observer limit exceeded')

    def start(self):
        assert not self.enabled and self.board.instruction_observer is None
        self._seen_gpu_jobs=self.graphics()['jobs_completed']
        self.board.instruction_observer=self.observe
        sites=(*self.RETURNS,self.CONTROL,*self.extra_sites)
        for core in range(2):
            self.board._native.instruction_points(core,[pc|alias for pc in sites for alias in (0,0x40000000)])
        self.enabled=True

    def stop(self):
        if not self.enabled:return
        for core in range(2):self.board._native.instruction_points(core,[])
        self.board.instruction_observer=None;self.enabled=False

    def rewind(self):
        self.returns.clear();self.controls.clear();self.copies.clear()


    def retain_copies(self,probe):
        # Preserve only observed native copy receipts. An observation has a
        # completed-job sequence, not an invented completion tick. A missed
        # intermediate receipt cannot establish publication.
        probe['publications']+=self.copies
        return probe

    def completed(self,before,after,publication=None):
        for event in reversed(self.returns):
            if event['instructions']<=before['instructions'] or event['scene']!=after['current_page']:continue
            if publication is None:return event
            # _published already proved a completed whole copy whose payload
            # hash equals the currently selected full LCD plane. Its DMA may
            # finish before the renderer's final bookkeeping/return; requiring
            # the opposite order loses legitimate unchanged completed frames.
            # Still require the native scene return after this action, and
            # the caller's semantic pixels (exact full REC on close).
            return event
        return None
