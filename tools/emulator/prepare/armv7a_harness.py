"""Strict MMU-off A32 calls through the shared board's isolated-call session.

Selected by FirmwareHarness from the checked processor ABI. Models require an
explicit typed board definition and per-call device policy. Callee
substitutions and stops are isolated caller instrumentation;
they never change a device model or a full boot's execution.
"""
import functools
import json
import hashlib
from contextlib import contextmanager
from dataclasses import replace

from tools import firmware_registry as registry
from fujimod.emulator import registers as regs
from fujimod._native.emulator import Board
from fujimod.emulator.driver_harness import _merge, _subtract
from fujimod.emulator.processor import Processor


def digest(data):
    return hashlib.sha256(data).hexdigest()


# Selected images are the registry's cached section bytes, shared by every
# caller in a process; hash each once. A functools cache, unlike a dictionary
# here, lets go of the images when a test worker is over its memory limit
# (tools/test_memory.py).
image_digest = functools.cache(digest)


class Armv7aDriverHarness:
    def __init__(self, *, profile, sections, ram_fixture, patches=(), payloads=(),
                 data_overrides=(), fetch_guard=True, cpu=0, quantum=1000,
                 cpu_identity=None, memory_regions=(), board_definition=None, assets=None):
        entry=registry.load(profile.firmware_id)
        if profile.cpu_model!='cortex-a7' or profile.update_sha256!=entry['source']['sha256']:
            raise ValueError('A7 harness requires the checked Cortex-A7 update identity')
        if cpu_identity is not None or not fetch_guard or not 0<=cpu<profile.cores or quantum<1:
            raise ValueError('Unsupported A7 isolated caller configuration')
        self.profile,self.cpu,self.quantum=profile,cpu,quantum
        self._size=profile.ram_size
        if self._size<0x400000:raise ValueError('A7 caller requires room for images and its scratch/stack reservation')
        self._return=self._size-0x10000
        self._stack=self._size-0x100000
        self._next=self._size-0x200000
        if profile.cbar is None:
            raise ValueError('A7 caller requires the checked CBAR reset input')
        self.native_identity=dict(cpu_model='Cortex-A7')
        self.memory_regions=[dict(region) for region in memory_regions]
        self._physical_spans=[(0,self._size)]+[(r['base'],r['base']+r['size']) for r in self.memory_regions]
        self.board_identity=None
        self._board_owner=None
        if board_definition is None:
            if assets:
                raise ValueError('Assets require an explicit XP4 board definition')
            # The isolated caller's guard hooks need Unicorn; FujiMod defaults XP4 to Dynarmic.
            self._machine=Board.from_xp4(json.dumps(dict(
                cpu_backend='unicorn',
                ram_size=self._size,
                cores=profile.cores,
                discovery=False,
                cbar=profile.cbar,
                memory_regions=self.memory_regions,
            )))
        else:
            from fujimod.emulator import make_board
            from fujimod.emulator.definition import Xp4Definition
            if not isinstance(board_definition,Xp4Definition):
                raise TypeError('A7 calls require an XP4 board definition')
            options=json.loads(json.dumps(dict(board_definition.options)))
            options.setdefault('cpu_backend','unicorn')
            if options['cpu_backend']!='unicorn':
                raise ValueError('A7 isolated caller requires Unicorn for guarded guest stores')
            if (options.get('ram_size')!=self._size or options.get('cores')!=profile.cores
                    or options.get('cbar')!=profile.cbar or options.get('discovery') is not False
                    or options.get('memory_regions',[])!=self.memory_regions
                    or board_definition.images):
                raise ValueError('A7 board must match caller identity, use strict models and declare no images')
            self._board_owner=make_board(replace(board_definition,options=options),assets or {})
            self._machine=self._board_owner.native
            self.board_identity=dict(options=options,storage=board_definition.storage,
                assets=[asset.manifest() for asset in board_definition.assets],
                card_files=dict(board_definition.card_files))
        self._cpu=Processor(self,cpu)
        self.images=[];self.payloads=[];self.patches=[];self.data_overrides=[]
        self._patch_bytes=[];self._failed=False
        self._manifest_spans=[(s['address'],s['address']+s['size']) for s in profile.sections]
        self.ram_fixture_spans=[];self.allocations=[];self._stubs={};self._stops={}
        names=tuple(sections)
        if not names or len(set(names))!=len(names):
            raise ValueError('Choose distinct mapped A7 section names')
        for name in names:
            matches=[s for s in profile.sections if s['name']==name]
            if len(matches)!=1:raise ValueError('Unknown mapped A7 section: '+name)
            section=matches[0];data=bytes(profile.section_bytes(section))
            if self._overlaps(self.images,section['address'],len(data)):
                raise ValueError('A7 chosen images overlap')
            self._put(section['address'],data)
            self.images.append((section['address'],data))
        for address,data in payloads:
            if not isinstance(data,(bytes,bytearray,memoryview)):
                raise ValueError('A7 payload data must be bytes-like')
            data=bytes(data)
            if (type(address) is not int or address<0 or not data or address+len(data)>1<<32):
                raise ValueError('A7 payload requires a nonempty nonwrapping 32-bit span')
            if (any(address<hi and lo<address+len(data) for lo,hi in self._manifest_spans)
                    or self._overlaps(self.payloads,address,len(data))):
                raise ValueError('A7 payload overlaps mapped code')
            self._put(address,data);self.payloads.append((address,data))
        # Keep immutable original declarations; executable checks apply the
        # explicit overlays separately. These tuples carry no expected preimage:
        # checked mod-plan admission belongs to the caller, not this tuple API.
        sources=[(kind,base,body) for kind,spans in
                 (('image',self.images),('payload',self.payloads)) for base,body in spans]
        for address,data in patches:
            if not isinstance(data,(bytes,bytearray,memoryview)):
                raise ValueError('A7 patch data must be bytes-like')
            data=bytes(data)
            if (type(address) is not int or address<0 or not data or address+len(data)>1<<32
                    or self._overlaps(self._patch_bytes,address,len(data))):
                raise ValueError('A7 patch must lie inside exactly one chosen image or original payload without overlap')
            owners=[(kind,base,body) for kind,base,body in sources
                    if base<=address and address+len(data)<=base+len(body)]
            if len(owners)!=1:
                raise ValueError('A7 patch must lie inside exactly one chosen image or original payload without overlap')
            kind,base,body=owners[0]
            old=body[address-base:address-base+len(data)]
            self._put(address,data)
            self._patch_bytes.append((address,data))
            self.patches.append(dict(address=address,size=len(data),source_kind=kind,
                source_base=base,source_sha256=digest(body),original_sha256=digest(old),sha256=digest(data)))
        for address,data,reason in data_overrides:self.data_override(address,data,reason)
        for address,data in ram_fixture:
            if self._overlaps(self._patch_bytes,address,len(data)):
                raise ValueError('A7 RAM fixture overlaps an explicit patch')
            if self._overlaps(self.images+self.payloads,address,len(data)) and self.read(address,len(data))!=data:
                raise ValueError('A7 RAM fixture changes image/payload bytes')
            self._put(address,data);self.ram_fixture_spans.append((address,bytes(data)))

    @property
    def native(self):
        return self._machine

    @staticmethod
    def _inside(spans,address,size):
        return any(base<=address and address+size<=base+len(data) for base,data in spans)

    @staticmethod
    def _overlaps(spans,address,size):
        return any(address<base+len(data) and base<address+size for base,data in spans)

    def _put(self,address,data):
        if not any(lo<=address and address+len(data)<=hi for lo,hi in self._physical_spans):
            raise ValueError('A7 span outside declared physical backing')
        self._machine.physical_write(address,bytes(data))

    def read(self,address,size):
        return bytes(self._machine.physical_read(address,size))

    @contextmanager
    def cpu_reads(self,ranges,*,limit=64):
        """Collect the processor loads inside physical `ranges` made while the
        block runs, as (physical, size), once it ends."""
        reads=[]
        self._machine.memory_watch_begin([tuple(span) for span in ranges],limit=limit)
        try:
            yield reads
            reads.extend((row['physical'],row['size']) for row in self._machine.memory_watch_state()['records']
                         if row['source']=='cpu-read')
        finally:
            self._machine.memory_watch_end()

    def device_states(self):
        """Each device model's state, by device node name (`kind` or `kind#n`)."""
        devices=json.loads(self._machine.state())['bus']['devices']
        seen={}
        states={}
        for device in devices:
            n=seen[device['kind']]=seen.get(device['kind'],-1)+1
            states[device['kind'] if n==0 else f"{device['kind']}#{n}"]=device['state']
        return states

    def write(self,address,data):
        if self._overlaps(self.images+self.payloads,address,len(data)):
            raise ValueError('Use an explicit A7 code patch or data override for mapped bytes')
        self._put(address,data)

    def data_override(self,address,data,reason):
        if (not data or not reason or not self._inside(self.images,address,len(data)) or
                self._overlaps(self._patch_bytes,address,len(data)) or
                any(address<d['address']+d['size'] and d['address']<address+len(data) for d in self.data_overrides)):
            raise ValueError('A7 data override requires mapped data and a reason')
        old=self.read(address,len(data));self._put(address,data)
        self.data_overrides.append(dict(address=address,size=len(data),reason=reason,
                                       original_sha256=digest(old),sha256=digest(data)))

    def alloc(self,size,*,align=8,data=None):
        if align<1 or align&(align-1):raise ValueError('A7 allocation alignment must be a power of two')
        address=(self._next+align-1)//align*align
        if size<1 or address+size>self._stack-0x1000:
            raise ValueError('A7 scratch allocation exceeds caller reservation')
        body=bytes(size) if data is None else bytes(data)
        if len(body)!=size or self._overlaps(self.images+self.payloads+self.ram_fixture_spans,address,size):
            raise ValueError('Invalid A7 scratch allocation')
        self._put(address,body);self.allocations.append((address,body));self._next=address+size
        return address

    def stub(self,target,returns=0,*,label=None):
        if (type(target) is not int or target&3 or type(returns) is not int or
                not -(1<<31)<=returns<1<<32 or not self._inside(self.images+self.payloads,target,4) or
                target in self._stubs or target in self._stops):
            raise ValueError('A7 callee stubs require explicit integer targets/returns')
        self._stubs[target]=dict(address=target,returns=returns&0xffffffff,label=label or hex(target))

    def stop_at(self,target,fn=None,*,label=None):
        if fn is not None:raise ValueError('A7 stops are observational; callbacks are unsupported')
        if (type(target) is not int or target&3
                or not any(lo<=target and target+4<=hi for lo,hi in self._physical_spans)
                or target in self._stubs or target in self._stops):
            raise ValueError('A7 stop requires a distinct aligned declared physical address')
        self._stops[target]=label or hex(target)

    def call(self,entry,args=(),*,max_instructions=10000,registers=None,stack_pointer=None,
             lr=None,cpsr=0xd3,allowed_code=None,allowed_stores=None,coverage=False,
             record_stores=False,store_limit=1<<20,stack_bytes=0x1000,device_policy=None,
             coprocessor_guard=True):
        # The guard also refuses VFP and NEON. Code that uses them needs it off, with
        # cpacr and fpexc in `registers`.
        if self._failed:raise RuntimeError('A failing A7 harness must be replaced')
        if not allowed_code or max_instructions<1 or len(args)>4:
            raise ValueError('A7 calls require explicit code spans, a positive bound and at most four register arguments')
        sp=self._stack if stack_pointer is None else stack_pointer
        sentinel=self._return if lr is None else lr
        if sp&7 or not stack_bytes<=sp<self._size-64:
            raise ValueError('Invalid A7 caller stack')
        executable=_merge(allowed_code)
        if any(not self._inside(self.images+self.payloads,lo,hi-lo) for lo,hi in executable):
            raise ValueError('A7 executable range escapes declared images/payloads')
        overridden=[(d['address'],d['address']+d['size']) for d in self.data_overrides]
        if any(lo<b and a<hi for lo,hi in executable for a,b in overridden):
            raise ValueError('A7 data override overlaps executable bytes')
        for lo,hi in executable:
            base,data=next((base,data) for base,data in self.images+self.payloads if base<=lo and hi<=base+len(data))
            expected=bytearray(data[lo-base:hi-base])
            for address,body in self._patch_bytes:
                start,end=max(lo,address),min(hi,address+len(body))
                if start<end:expected[start-lo:end-lo]=body[start-address:end-address]
            if self.read(lo,hi-lo)!=expected:
                raise ValueError('A7 executable bytes differ from the declared image and code patches')
        declared=self.images+self.payloads+self.ram_fixture_spans+self.allocations
        readable=_merge([(base,base+len(data)) for base,data in declared]+[(sp-stack_bytes,sp+64)])
        writable=_subtract(readable,executable+[(sentinel,sentinel+4)])
        if allowed_stores is not None:
            from fujimod.emulator.driver_harness import _intersect
            writable=_intersect(writable,allowed_stores)
        m=self._machine;core=self.cpu;cpu=self._cpu
        for name in ('r'+str(n) for n in range(13)):cpu.reg_write(regs.NAMES[name],0)
        cpu.reg_write(regs.CPSR,cpsr);cpu.reg_write(regs.SP,sp)
        cpu.reg_write(regs.LR,sentinel)
        for n,value in enumerate(args):cpu.reg_write(regs.NAMES['r'+str(n)],value&0xffffffff)
        for name,value in (registers or {}).items():cpu.reg_write(regs.NAMES[name],value&0xffffffff)
        cpu.reg_write(regs.PC,entry)
        register_names=[*('r'+str(n) for n in range(13)),'sp','lr','pc','cpsr']
        initial={name:cpu.reg_read(regs.NAMES[name]) for name in register_names}
        before=sum(m.instructions);hits=[];stopped=None
        policy=None if device_policy is None else json.loads(json.dumps(device_policy))
        # No policy declares no device access: every register access refuses.
        options=dict(core=core,inject_interrupts=False,deliver_faults=False,
            memory=dict(aliases=[],observed=list(self._physical_spans)),return_address=sentinel,
            breakpoints=sorted({*self._stops,*self._stubs}),stop_addresses=sorted(self._stops),
            unarmed=[],
            # Stops and stubs intercept their fetch; they never execute.
            ranges=_merge(executable+[(a,a+4) for a in (*self._stops,*self._stubs)]),vectors=[],
            vector_opcode=0xe59ff018,stack=(sp-stack_bytes,sp+64),allowed_stores=writable,
            record_stores=record_stores,include_stack=True,store_limit=store_limit,coverage=coverage,
            count_ranges=[],trace=0,coprocessor_guard=coprocessor_guard,
            device_policy=policy or dict(mmio=[],model_readable=[],model_writable=[]))
        failure=None;returned=False;skip=None
        m.driver_select_core(core)
        m.driver_begin(json.dumps(options),4096)
        if entry in self._stops:stopped=dict(address=entry,label=self._stops[entry])
        try:
            while stopped is None:
                remaining=max_instructions-(sum(m.instructions)-before)
                if remaining<=0:
                    returned=cpu.reg_read(regs.PC)==sentinel
                    break
                m.driver_resume(skip);skip=None
                count=sum(m.instructions)
                try:
                    m.run(remaining,self.quantum,None,None)
                except Exception as error:
                    failure=str(error);break
                event=json.loads(m.driver_state())['event']
                if event is None:
                    if cpu.reg_read(regs.PC)==sentinel:returned=True;break
                    if sum(m.instructions)==count:failure='Isolated driver made no instruction progress';break
                    continue
                if event['kind']=='return':returned=True;break
                if event['kind']=='failure':failure=event['message'];break
                pc=event['pc']
                if pc in self._stops:
                    stopped=dict(address=pc,label=self._stops[pc]);break
                if len(hits)>=max_instructions:raise RuntimeError('A7 callee substitution bound reached')
                stub=self._stubs[pc]
                hits.append(dict(stub,arguments=[cpu.reg_read(regs.NAMES['r'+str(n)]) for n in range(4)]))
                cpu.reg_write(regs.R0,stub['returns']);cpu.reg_write(regs.PC,cpu.reg_read(regs.LR))
            state=json.loads(m.driver_state())
            registers={name:cpu.reg_read(regs.NAMES[name]) for name in register_names}
            if failure is None and state['guard']['halt'] is not None:failure=str(state['guard']['halt'])
            if failure is None and json.loads(m.failure()) is not None:failure=json.loads(m.failure())
            if not failure and not returned and stopped is None:failure='Instruction bound reached'
            self._failed=failure is not None
            devices=state['devices'] or dict(mmio=[],model_writes=[])
            stores=[(core,r['pc'],r['physical'],r['width'],r['value']) for r in state['records']]
            return dict(returned=returned,return_value=registers['r0'],registers=registers,
                failure=failure,stopped_at=stopped,instructions=sum(m.instructions)-before,
                executed=sorted(state['executed']) if coverage else None,stores=stores if record_stores else None,
                device_policy=policy,mmio=[] if policy is None else policy['mmio'],
                mmio_accesses=[tuple(a) for a in devices['mmio']],
                model_writes=[tuple(w) for w in devices['model_writes']],
                stubs=list(self._stubs.values()),stub_hits=hits,patches=list(self.patches),
                stops=[dict(address=a,label=label) for a,label in self._stops.items()],
                caller=dict(entry=entry,args=list(args),registers=initial,cpu=core,
                            max_instructions=max_instructions,coverage=coverage),
                payloads=[dict(address=a,size=len(d),sha256=digest(d)) for a,d in self.payloads],
                data_overrides=list(self.data_overrides),
                ram_fixture=[dict(address=a,size=len(d),sha256=digest(d)) for a,d in self.ram_fixture_spans],
                allocations=[dict(address=a,size=len(d),sha256=digest(d)) for a,d in self.allocations],
                source_identity=self.profile.identity,
                native_identity=self.native_identity,store_limit=store_limit,record_stores=record_stores,
                profile=dict(firmware_id=self.profile.firmware_id,source_sha256=self.profile.update_sha256,
                             ram_size=self._size,cbar=self.profile.cbar,cores=self.profile.cores,
                             board_definition=self.board_identity,
                             memory_regions=[dict(region) for region in self.memory_regions]),
                images=[dict(address=a,size=len(d),sha256=image_digest(d)) for a,d in self.images],
                allowed_code=executable,allowed_stores=writable,
                limits=['Isolated Cortex-A7 MMU-off A32 caller; no ROM boot or hardware initialization',
                        'Every model definition, asset identity and device policy is explicit',
                        'Every callee stub/stop, patch, payload, fixture and data override is explicit'])
        except BaseException:
            self._failed=True
            raise
        finally:m.driver_end()
