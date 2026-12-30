"""Bounded NAND, memory/peripheral DMA and Fuji LZ engine models.

These implement transactions observed in stock instruction sequences, not a
complete SoC. Unknown commands stop execution. NAND spare/ECC bytes and the
unpopulated flash-storage tail are explicit ideal-device fixtures; DAT does not contain
physical spare bytes. Transfer timing uses deterministic virtual ticks, not
measured hardware cycles.
Legacy X70 caller addresses below scope the original model contracts. X-M1
profiles supply target flash-storage bytes and an explicit bounded audio-TX sink.
"""

from pathlib import Path
import json
from dataclasses import dataclass

from .hardware import UnsupportedDevice

MOVRSZ_PROFILE = 'declared-packed-yycbcr-pyramid-unmeasured'


def firmware_flash_storage_from_dat(path):
    """Return every firmware flash storage byte in the supplied X70 DAT.

    The final 972 bytes matter: stock boot reads metadata at flash-storage offset 0x32a0000.
    """
    data = Path(path).read_bytes()
    if len(data) < 0x25c:
        raise ValueError("Firmware flash-storage model requires a complete X70 DAT")
    return data[0x25c:].translate(bytes(255 - n for n in range(256)))


class _Registers:
    def __init__(self, *, read_bytes, write_bytes, schedule, record=None):
        self.read_bytes, self.write_bytes = read_bytes, write_bytes
        self.schedule = schedule
        self.record = record if record is not None else lambda *a, **kw: None
        self.regs = {}
        self.jobs_started = 0
        self.jobs_completed = 0
        self.last_job = None

    def _offset(self, address, size):
        offset = address - self.BASE
        if size != 4 or offset & 3:
            raise UnsupportedDevice(f"{type(self).__name__}: unsupported access {address:#x}/{size}")
        if offset not in self.OFFSETS:
            raise UnsupportedDevice(f"{type(self).__name__}: unknown register {address:#x}")
        return offset

    def read(self, cpu_id, address, size):
        return self.regs.get(self._offset(address, size), 0)

    def snapshot(self):
        return {"device": type(self).__name__,
                "registers": {hex(self.BASE + offset): hex(value)
                              for offset, value in sorted(self.regs.items())},
                "jobs_started": self.jobs_started, "jobs_completed": self.jobs_completed,
                "busy": self.busy, "last_job": self.last_job}


class FujiLZStream:
    """Method-4 tokens, retaining match history and split tokens across jobs."""
    def __init__(self):
        self.history = bytearray()
        self.pending = bytearray()

    def feed(self, source):
        pending, history = self.pending, self.history
        pending.extend(source)
        end = len(pending)
        position, start = 0, len(history)
        size = start
        extend = history.extend
        while position < end:
            token = pending[position]
            if token == 0:
                raise ValueError("Zero-length Fuji literal")
            if token < 0x80:
                stop = position + 1 + token
                if stop > end:
                    break
                extend(pending[position + 1:stop])
                size += token
                position = stop
            else:
                if position + 2 > end:
                    break
                second = pending[position + 1]
                distance = ((token & 0x7f) << 4) | (second >> 4)
                length = second & 15
                if not 0 < distance <= size or not length:
                    raise ValueError("Invalid Fuji LZ match")
                match_start = size - distance
                match = history[match_start:match_start + length]
                if length > distance:
                    # Overlap repeats the original distance-byte seed.
                    match = (match * ((length + distance - 1) // distance))[:length]
                extend(match)
                size += length
                position += 2
        del pending[:position]
        return bytes(history[start:])


class FujiDecompressor(_Registers):
    BASE = 0xfff43000
    MOVRSZ_PROFILE = MOVRSZ_PROFILE
    # The shared block also implements the stock MOVRSZ mode1 submission.
    # These words are desired configuration, not LZ data/count registers.
    MOVRSZ_CONFIG = {0x08:0x00011113,0x10:0xffffffff,0x14:0x00007ff0,
        0x18:0x1fff1fff,0x20:0xffffffff,0x24:0x00007ff0,0x28:0x1fff1fff,
        0x30:0x000003ff,0x34:0x007f7f7f,0x38:0xffffffff,
        0x3c:0x03ff03ff,0x80:0x31ff31ff}
    MOVRSZ_ORDER = tuple(MOVRSZ_CONFIG)
    #1359BA0 /1443384 /14433D4 submit these four pyramid stages. Their
    #software packing is known; the physical filter/format law is not.
    MOVRSZ_STAGES = (
        (0x500,0x01e00280,0x280,0x00f00140,0x00a00140,0x10001000),
        (0x280,0x00f00140,0x140,0x007800a0,0x00a00140,0x10001000),
        (0x140,0x007800a0,0x0a0,0x003c0050,0x005000a0,0x00001000),
        (0x0a0,0x003c0050,0x050,0x001e0028,0x00280050,0x00000000))
    OFFSETS = {0x00, 0x04, 0x40, 0x44, 0x48, 0x4c, 0x80, 0x88, 0x8c} | set(MOVRSZ_CONFIG)
    IRQ = 0x45  # Logical100 table0xaeafe0: physical69, priority13, mode1.

    def __init__(self, *, bytes_per_tick=512, raise_irq=None, irq_targets=None,
                 movrsz_profile=None, movrsz_ticks=400000, **callbacks):
        super().__init__(**callbacks)
        if isinstance(bytes_per_tick, bool) or not isinstance(bytes_per_tick, int) or bytes_per_tick <= 0:
            raise ValueError("Decompressor virtual throughput must be a positive integer")
        if (raise_irq is None) != (irq_targets is None):
            raise ValueError("Decompressor IRQ requires both delivery and firmware-enabled routing callbacks")
        if movrsz_profile not in (None,MOVRSZ_PROFILE):
            raise ValueError('Unknown MOVRSZ completion profile')
        if type(movrsz_ticks) is not int or movrsz_ticks<1:
            raise ValueError('MOVRSZ delay must be a positive actual integer')
        if movrsz_profile is not None and raise_irq is None:
            raise ValueError('MOVRSZ completion requires firmware-enabled IRQ routing')
        self.raise_irq, self.irq_targets = raise_irq, irq_targets
        self.irqs_raised = 0
        self.completion_acknowledgments = 0
        self.bytes_per_tick = bytes_per_tick
        self.generation = 0
        self.busy = False
        self.stream = FujiLZStream()
        self.next_destination = None
        self.total_input_bytes = 0
        self.total_output_bytes = 0
        self.movrsz_requests = 0
        self.movrsz_request = None
        self.movrsz_profile,self.movrsz_ticks=movrsz_profile,movrsz_ticks
        self.movrsz_jobs_completed=0
        self.movrsz_output_bytes=0
        self.movrsz_irqs_raised=0
        self.movrsz_last_job=None

    def contains(self, address, size):
        return self.BASE <= address and address + size <= self.BASE + 0x100

    def mmio_ranges(self):
        """Declared superset of the start addresses contains() accepts."""
        return ((self.BASE, self.BASE + 0x100),)

    def snapshot(self):
        return {**super().snapshot(), "history_bytes": len(self.stream.history),
                "pending_token_bytes": len(self.stream.pending),
                "pending_token_prefix": self.stream.pending[:16].hex(),
                "next_destination": None if self.next_destination is None else hex(self.next_destination),
                "total_input_bytes": self.total_input_bytes,
                "total_output_bytes": self.total_output_bytes,
                "physical_irq": hex(self.IRQ), "irqs_raised": self.irqs_raised,
                "completion_acknowledgments": self.completion_acknowledgments,
                "irq_routing": "Exactly one firmware-enabled bank at trigger; no enabled bank retains loader polling" if self.irq_targets is not None else "Legacy explicit polling interface; no IRQ callback configured",
                "irq_limits": ["Physical routing and completion timing are inferred from stock registration/status/acknowledge code, not measured hardware",
                               "Only successful method4 completion emits an IRQ; error-bit interrupt semantics are unmodeled",
                               "A bank enabled only after a completed polling job is not retroactively asserted; routing changes during an IRQ job stop explicitly"],
                "encoded_zero_length": "inferred 0x80000-byte counter wrap; not hardware validated",
                "virtual_bytes_per_tick": self.bytes_per_tick,
                "timing": "deterministic virtual ticks; hardware latency unvalidated",
                "movrsz_requests":self.movrsz_requests,
                "movrsz_request":self.movrsz_request,
                "movrsz_profile":self.movrsz_profile,"movrsz_ticks":self.movrsz_ticks,
                "movrsz_jobs_completed":self.movrsz_jobs_completed,
                "movrsz_output_bytes":self.movrsz_output_bytes,
                "movrsz_irqs_raised":self.movrsz_irqs_raised,
                "movrsz_last_job":self.movrsz_last_job,
                "movrsz_limits":["93278C desired12-WORD configuration plus8C=1/04=1 submission only",
                    "Default mode1 awaits an external result; it produces no raster, status/count, completion, IRQ or callback",
                    "Logical34 and loaderlogical100 share physicalIRQ45 but have separate firmware owners",
                    "Explicit pyramid profile assumes packed YYCbCr format1, little-endian U16 luma format0, two-to-one box averaging and source latching at arm; physical filter/phase/format/latency are unmeasured",
                    "Only the four stock4103 stage configurations complete; no callback or queue event is injected, and MOVRSZ count4C remains unsupported"]}

    def read(self,cpu_id,address,size):
        offset=self._offset(address,size)
        if offset in self.MOVRSZ_CONFIG and offset!=0x80:
            raise UnsupportedDevice("MOVRSZ desired configuration has no proven MMIO getter")
        if self.movrsz_request is not None:
            self._movrsz_valid()
            if offset==0x4c:
                raise UnsupportedDevice("MOVRSZ output/count semantics are not modeled")
        return self.regs.get(offset,0)

    @classmethod
    def _movrsz_word(cls,offset,value,words):
        if type(value) is not int or not 0<=value<=0xffffffff or value & ~cls.MOVRSZ_CONFIG[offset]:
            raise UnsupportedDevice("MOVRSZ unknown typed/masked desired configuration")
        if offset in (0x10,0x20) and value & 15:
            raise UnsupportedDevice("MOVRSZ desired pointer must preserve stock16-byte alignment")
        if offset in (0x18,0x28) and value & 7:
            raise UnsupportedDevice("MOVRSZ desired low dimension must preserve stock8-unit alignment")
        if offset==0x34 and words.get(0x08,0)&0x1000:
            if (value&127)+2*((value>>8&127)+(value>>16&127))!=0x80:
                raise UnsupportedDevice("MOVRSZ selected filter coefficients do not sum to stock0x80")
        if offset==0x38:
            if (value&255)+2*sum(value>>shift&255 for shift in (8,16,24))!=0x100:
                raise UnsupportedDevice("MOVRSZ filter coefficients do not sum to stock0x100")
        if offset==0x3c and any(v>0x200 or v&7 for v in (value&0x3ff,value>>16&0x3ff)):
            raise UnsupportedDevice("MOVRSZ desired phase pair exceeds stock domain/alignment")

    def _movrsz_valid(self):
        request=self.movrsz_request
        if (not isinstance(request,dict) or type(request.get('step')) is not int
                or not 1<=request['step']<=len(self.MOVRSZ_ORDER)
                or request.get('state') not in ('configuring','configured','armed-awaiting-result',
                    'active','completed-awaiting-ack','acknowledged','released')
                or type(request.get('cpu')) is not int or request['cpu'] not in (0,1)
                or type(request.get('interrupt_enable_written')) is not bool
                or not isinstance(request.get('configuration'),dict)
                or list(request['configuration'])!=[hex(o) for o in self.MOVRSZ_ORDER[:request['step']]]):
            raise UnsupportedDevice("MOVRSZ request has an invalid typed configuration prefix")
        words={}
        for offset in self.MOVRSZ_ORDER[:request['step']]:
            word=request['configuration'][hex(offset)]
            self._movrsz_word(offset,word,words)
            if type(self.regs.get(offset)) is not int or self.regs[offset]!=word:
                raise UnsupportedDevice("MOVRSZ retained configuration differs from its request")
            words[offset]=word
        if request['state']=='configuring' and (request['step']==len(self.MOVRSZ_ORDER)
                or request['interrupt_enable_written']):
            raise UnsupportedDevice("MOVRSZ configuration phase was changed")
        if request['state']!='configuring' and request['step']!=len(self.MOVRSZ_ORDER):
            raise UnsupportedDevice("MOVRSZ configured/armed request is incomplete")
        if request['state'] not in ('configuring','configured'):
            interrupt_enable=self.regs.get(0x8c)
            valid_interrupt_enable=(interrupt_enable in (0,0xffffffff) if request['state']=='released'
                else interrupt_enable==1)
            if not request['interrupt_enable_written'] or self.regs.get(0x04)!=1 or not valid_interrupt_enable:
                raise UnsupportedDevice("MOVRSZ arm lacks its exact enable/trigger")
        if request['state'] in ('active','completed-awaiting-ack','acknowledged','released'):
            if self.movrsz_profile!=MOVRSZ_PROFILE or self.busy!=(request['state']=='active'):
                raise UnsupportedDevice('MOVRSZ completion state/profile/busy ownership changed')

    def _movrsz_configure(self,cpu_id,offset,value):
        if type(cpu_id) is not int or cpu_id not in (0,1):
            raise UnsupportedDevice("MOVRSZ configuration owner must be a real CPU index")
        if self.busy or type(self.regs.get(0)) is not int or self.regs[0]!=1:
            raise UnsupportedDevice("MOVRSZ configuration requires reset-ready shared hardware")
        request=self.movrsz_request
        if request is None:
            if offset!=self.MOVRSZ_ORDER[0]:
                raise UnsupportedDevice("MOVRSZ configuration must start at08")
            words={};step=0
        else:
            self._movrsz_valid()
            if request['state']!='configuring' or request['cpu']!=cpu_id:
                raise UnsupportedDevice("MOVRSZ request configuration is closed or has a different owner")
            step=request['step'];words={int(o,16):v for o,v in request['configuration'].items()}
            if offset!=self.MOVRSZ_ORDER[step]:
                raise UnsupportedDevice("MOVRSZ desired configuration is out of stock order")
        self._movrsz_word(offset,value,words)
        if request is None:
            request=dict(cpu=cpu_id,state='configuring',step=0,configuration={},
                interrupt_enable_written=False,physical_irq=hex(self.IRQ),completion_irq_cpu=None,
                source=None,destination=None)
            self.movrsz_request=request
        self.regs[offset]=value;request['configuration'][hex(offset)]=value
        request['step']+=1
        if request['step']==len(self.MOVRSZ_ORDER):request['state']='configured'

    def _movrsz_start(self,cpu_id):
        self._movrsz_valid();request=self.movrsz_request
        if (self.busy or self.regs.get(0)!=1 or request['state']!='configured'
                or not request['interrupt_enable_written'] or self.regs.get(0x8c)!=1
                or request['cpu']!=cpu_id):
            raise UnsupportedDevice("MOVRSZ start requires a complete same-owner request and exact enable")
        route=None
        if self.irq_targets is not None:
            targets=list(self.irq_targets(self.IRQ))
            if len(targets)!=1 or type(targets[0]) is not int or targets[0] not in (0,1):
                raise UnsupportedDevice("MOVRSZ request requires one enabled physicalIRQ45 route")
            route=targets[0]
        plan=None
        if self.movrsz_profile is not None:
            plan=self._movrsz_plan()
            data=bytes(self.read_bytes(plan['source'],plan['source_bytes'],cpu_id=cpu_id))
            if len(data)!=plan['source_bytes']:
                raise UnsupportedDevice('MOVRSZ source read differs from its bounded DRAM span')
        self.regs[0x04]=1
        request.update(state='armed-awaiting-result',completion_irq_cpu=route,
            source=hex(self.regs[0x10]),destination=hex(self.regs[0x20]))
        self.movrsz_requests+=1
        self.record("MOVRSZ desired request armed awaiting result",cpu=cpu_id,
            source=request['source'],destination=request['destination'],physical_irq=hex(self.IRQ),
            limits=('No raster transfer/status/completion/IRQ; pitch/filter meanings unmodeled'
                    if plan is None else 'Explicit unmeasured pyramid profile; result and IRQ are scheduled'))
        if plan is not None:
            self._movrsz_schedule(plan,data,route)

    def _movrsz_plan(self):
        from .virtual_source import ram_span
        r=self.regs
        stage=tuple(r[o] for o in (0x14,0x18,0x24,0x28,0x3c,0x80))
        pyramid = (stage in self.MOVRSZ_STAGES and r[0x08]==0 and r[0x30]==0x40
                   and r[0x34]==0x2040 and r[0x38]==0x4080)
        filtered_copy = (stage == (0x280,0x00f00140,0x340,0x00f00140,0x01400140,0x213c2000)
                         and r[0x08]==0x10000 and r[0x30]==0x40
                         and r[0x34]==0x082030 and r[0x38]==0x020a3e6c)
        filtered_scale = (stage in ((0x340,0x015001c0,0x340,0x00a80100,0x00800100,0x20002000),
                                    (0x340,0x00a80100,0x340,0x00540080,0x00800100,0x20002000),
                                    (0x340,0x00540080,0x340,0x002a0040,0x00400080,0x10001000),
                                    (0x340,0x002a0040,0x340,0x00150020,0x00200040,0))
                          and r[0x08] == (0x1010 if stage[1]==0x015001c0 else 0x1011) and r[0x30]==0x40
                          and r[0x34]==0x141c20 and r[0x38]==0x00223c44)
        if not (pyramid or filtered_copy or filtered_scale):
            raise UnsupportedDevice('MOVRSZ completion supports qualified stock pyramid and filtered-copy configurations only')
        source_width,source_height=r[0x18]&0x1fff,r[0x18]>>16&0x1fff
        width,height=r[0x28]&0x1fff,r[0x28]>>16&0x1fff
        source_bytes,output_bytes=r[0x14]*source_height,r[0x24]*height
        source_span=ram_span(r[0x10],source_bytes)
        output_span=ram_span(r[0x20],output_bytes)
        if not filtered_scale and source_span[0]<output_span[1] and output_span[0]<source_span[1]:
            raise UnsupportedDevice('MOVRSZ completion source/destination DRAM spans overlap')
        plan = dict(stage=self.MOVRSZ_STAGES.index(stage) if pyramid else ('filtered-copy' if filtered_copy else 'filtered-scale'),source=r[0x10],destination=r[0x20],
            source_width=source_width,source_height=source_height,source_pitch=r[0x14],
            width=width,height=height,pitch=r[0x24],source_bytes=source_bytes,
            output_bytes=output_bytes,source_format=r[0x80]>>12&3,format=r[0x80]>>28&3)
        if filtered_copy:
            plan.update(filtered_copy=True, output_bytes=width*height*2,
                        output_span_bytes=output_bytes,
                        horizontal=(2,10,62,108,62,10,2),vertical=(8,32,48,32,8))
        if filtered_scale:
            plan.update(filtered_scale=True, output_bytes=width*height*2,
                        output_span_bytes=output_bytes, source_active_width=min(source_width,r[0x14]//2),
                        horizontal=(0,34,60,68,60,34,0),vertical=(20,28,32,28,20),
                        numerator=r[0x3c]&0x3ff,denominator=r[0x3c]>>16&0x3ff)
        return plan

    @staticmethod
    def _movrsz_raster(plan,data):
        """Declared packed-pixel filters, not measured Fuji pixel/precision laws."""
        if plan.get('filtered_copy') or plan.get('filtered_scale'):
            from .raster_filter import filter_scale_packed_rows, filter_scale_scalar_rows
            raster = (filter_scale_scalar_rows if plan['source_format'] == plan['format'] == 0
                      else filter_scale_packed_rows)
            return raster(data,width=plan.get('source_active_width',plan['width']),height=plan['source_height'],
                source_pitch=plan['source_pitch'],destination_pitch=plan['pitch'],
                horizontal=plan['horizontal'],vertical=plan['vertical'],
                output_width=plan['width'],output_height=plan['height'],
                numerator=plan.get('numerator',1),denominator=plan.get('denominator',1))
        import numpy as np
        h,w=plan['height'],plan['width']
        rows=np.frombuffer(data,dtype=np.uint8).reshape(plan['source_height'],plan['source_pitch'])
        if plan['source_format']==1:
            pairs=rows.reshape(2*h,w,4).astype(np.uint16)
            luma=pairs[:,:,:2].reshape(2*h,2*w)
            reduced=(luma[0::2,0::2]+luma[0::2,1::2]
                     +luma[1::2,0::2]+luma[1::2,1::2]+2)//4
            if plan['format']==0:
                return reduced.astype('<u2').tobytes()
            chroma=(pairs[0::2,0::2,2:]+pairs[0::2,1::2,2:]
                    +pairs[1::2,0::2,2:]+pairs[1::2,1::2,2:]+2)//4
            output=np.empty((h,w//2,4),dtype=np.uint8)
            output[:,:,:2]=reduced.reshape(h,w//2,2)
            output[:,:,2:]=chroma
            return output.tobytes()
        luma=np.frombuffer(data,dtype='<u2').reshape(2*h,2*w).astype(np.uint32)
        return ((luma[0::2,0::2]+luma[0::2,1::2]
                 +luma[1::2,0::2]+luma[1::2,1::2]+2)//4).astype('<u2').tobytes()

    def _movrsz_schedule(self,plan,data,route):
        request=self.movrsz_request
        request.update(state='active',profile=self.movrsz_profile,stage=plan['stage'],
            source_bytes=plan['source_bytes'],output_bytes=plan['output_bytes'],irq_raised=False)
        self.busy=True
        self.movrsz_last_job=dict(request)
        self.record('MOVRSZ approximate resize start',cpu=request['cpu'],stage=plan['stage'],
            profile=self.movrsz_profile,source_bytes=plan['source_bytes'],output_bytes=plan['output_bytes'])
        generation=self.generation
        def complete():
            if generation!=self.generation:
                return
            self._movrsz_valid()
            # irq_targets reports enabled CPU banks, not a new DMA descriptor.
            # Masking an already selected bank must not cancel an in-flight
            # hardware result: raise_irq retains its pending line while masked.
            # A different enabled destination is still an unresolved reroute.
            targets=list(self.irq_targets(self.IRQ))
            same_or_masked=(not targets or len(targets)==1
                            and type(targets[0]) is int and targets[0]==route)
            if (self.movrsz_request is not request or request['state']!='active'
                    or self._movrsz_plan()!=plan or not same_or_masked):
                raise UnsupportedDevice('MOVRSZ active descriptor or IRQ route changed')
            output=self._movrsz_raster(plan,data)
            chunks = output if plan.get('filtered_copy') or plan.get('filtered_scale') else [(0,output)]
            written = sum(len(payload) for _, payload in chunks)
            if written!=plan['output_bytes']:
                raise UnsupportedDevice('MOVRSZ approximate raster differs from its destination span')
            for offset,payload in chunks:
                self.write_bytes(plan['destination']+offset,payload,cpu_id=request['cpu'])
            self.regs[0x88]=1
            request['state']='completed-awaiting-ack'
            self.busy=False
            self.movrsz_jobs_completed+=1
            self.movrsz_output_bytes+=written
            self.raise_irq(route,self.IRQ)
            self.irqs_raised+=1
            self.movrsz_irqs_raised+=1
            request['irq_raised']=True
            self.movrsz_last_job=dict(request)
            self.record('MOVRSZ approximate resize complete',cpu=request['cpu'],stage=plan['stage'],
                output_bytes=written,irq_cpu=route,physical_irq=hex(self.IRQ))
        self.schedule(self.movrsz_ticks,complete)

    def write(self, cpu_id, address, size, value):
        offset = self._offset(address, size)
        if type(value) is not int or not 0<=value<=0xffffffff:
            raise UnsupportedDevice("Fuji shared engine requires a typed unsigned WORD")
        if offset == 0x4c:
            raise UnsupportedDevice("Fuji decompressor output count is read-only")
        if offset == 0x88:
            #9326C8 MVN r2,#0;9326D0 STR to88 uses all-ones W1C.
            #It clears already present bits only; it never creates a result.
            if value!=0xffffffff and value & ~0xf01:
                raise UnsupportedDevice(f"Unknown Fuji decompressor acknowledge bits {value:#x}")
            request=self.movrsz_request
            if request is not None and self.movrsz_profile is not None:
                self._movrsz_valid()
                if cpu_id!=request['cpu'] or request['state'] not in ('completed-awaiting-ack','acknowledged','released'):
                    raise UnsupportedDevice('MOVRSZ completion acknowledgment before result or by different owner')
                if value not in (1,0xffffffff):
                    raise UnsupportedDevice('MOVRSZ unsupported completion acknowledgment')
            if self.regs.get(0x88,0) & value & 1:
                self.completion_acknowledgments += 1
                if request is not None and self.movrsz_profile is not None:
                    request['state']='acknowledged'
            self.regs[0x88] = self.regs.get(0x88, 0) & ~value
            return
        if offset in self.MOVRSZ_CONFIG and (offset!=0x80 or self.movrsz_request is not None):
            self._movrsz_configure(cpu_id,offset,value)
            return
        if self.movrsz_request is not None:
            self._movrsz_valid()
            request=self.movrsz_request
            if self.movrsz_profile is not None and cpu_id==request['cpu']:
                if offset==0x8c and value==1 and request['state'] in ('completed-awaiting-ack','acknowledged'):
                    return #1211808 reads8C and writes the retained1 unchanged.
                if offset==0x8c and value==0xffffffff and request['state']=='acknowledged':
                    self.regs[0x8c]=value;request['state']='released'
                    self.movrsz_last_job=dict(request)
                    return #9326D8 release follows the IRQ acknowledgment.
                if offset==0x8c and value==0 and request['state']=='released':
                    self.regs[0x8c]=0
                    return #The stock loader masks the shared IRQ before reset.
                if offset==0 and value==0 and request['state']=='released':
                    self.movrsz_request=None #Next1212550 starts a new reset/configuration.
                else:
                    if request['state'] not in ('configuring','configured'):
                        raise UnsupportedDevice('MOVRSZ active/completed shared-engine mutation is unsupported')
            if self.movrsz_request is None:
                pass #Continue into the ordinary reset implementation below.
            elif (offset==0x8c and value==1 and self.movrsz_request['state']=='configured'
                    and cpu_id==self.movrsz_request['cpu']):
                self.regs[0x8c]=1;self.movrsz_request['interrupt_enable_written']=True
                return
            elif offset==0x04 and value==1:
                self._movrsz_start(cpu_id)
                return
            else:
                raise UnsupportedDevice("MOVRSZ active/configured shared-engine mutation is not modeled")
        if offset == 0x8c and value not in (0,1):
            raise UnsupportedDevice(f"Unknown Fuji decompressor interrupt-enable bits {value:#x}")
        if offset == 0x00:
            if value != 0:
                raise UnsupportedDevice(f"Unknown Fuji decompressor reset {value:#x}")
            self.generation += 1
            generation = self.generation
            self.regs[0x00] = 0
            self.regs[0x88] = 0
            self.regs[0x4c] = 0
            self.busy = False
            self.stream = FujiLZStream()
            self.next_destination = None
            def reset_complete():
                if generation == self.generation:
                    self.regs[0x00] = 1
                    self.record("Fuji decompressor reset complete", cpu=cpu_id)
            self.schedule(2, reset_complete)
            return
        self.regs[offset] = value
        if offset == 0x04:
            if value != 2:
                raise UnsupportedDevice(f"Unknown Fuji decompressor trigger {value:#x}")
            self._start(cpu_id)

    def _start(self, cpu_id):
        if self.busy or self.regs.get(0x00) != 1:
            raise UnsupportedDevice("Fuji decompressor start while busy or not reset")
        if self.regs.get(0x80) != 0x30003000 or self.regs.get(0x8c) != 1:
            raise UnsupportedDevice("Unknown Fuji decompressor setup")
        control = self.regs.get(0x44, 0)
        if control & ~0x7ffff:
            raise UnsupportedDevice(f"Unsupported Fuji decompressor method/length {control:#x}")
        # 0x3edc can submit0x80000;0x3c90 deliberately stores low19bits.
        # Treat encoded0as a full512KiB counter. This is an explicit inferred
        # counter convention, confirmed as necessary by an unmodified loader
        # trace, not an independently measured decompressor register contract.
        count = (control & 0x7ffff) or 0x80000
        source, destination = self.regs.get(0x40, 0), self.regs.get(0x48, 0)
        if self.next_destination is not None and destination != self.next_destination:
            raise UnsupportedDevice("Noncontiguous Fuji decompressor job")
        data = self.read_bytes(source, count, cpu_id=cpu_id)
        irq_cpu = None
        if self.irq_targets is not None:
            targets = list(self.irq_targets(self.IRQ))
            if any(n not in (0,1) for n in targets) or len(set(targets)) != len(targets) or len(targets)>1:
                raise UnsupportedDevice("Ambiguous Fuji decompressor completion IRQ route")
            irq_cpu = targets[0] if targets else None
        self.busy = True
        self.regs[0x88] = 0
        self.regs[0x4c] = 0
        self.jobs_started += 1
        self.total_input_bytes += count
        self.last_job = {"cpu": cpu_id, "source": hex(source),
                         "destination": hex(destination), "compressed_bytes": count,
                         "completion_irq_cpu": irq_cpu,
                         "physical_irq": hex(self.IRQ) if irq_cpu is not None else None}
        job = self.last_job
        generation = self.generation
        self.record("Fuji decompressor start", cpu=cpu_id, source=hex(source),
                    destination=hex(destination), compressed_bytes=count)
        def complete():
            if generation != self.generation:
                return
            if irq_cpu is not None and self.regs.get(0x8c,0) & 1:
                if list(self.irq_targets(self.IRQ)) != [irq_cpu]:
                    raise UnsupportedDevice("Fuji decompressor IRQ routing changed during active job")
            try:
                output = self.stream.feed(data)
            except ValueError as exc:
                # Error bit 8 is an explicit model fixture: stock checks the
                # entire 0xf00 error field, its precise hardware cause is unknown.
                self.regs[0x88] = 0x101
                self.busy = False
                self.record("Fuji decompressor malformed stream", error=str(exc))
                return
            self.write_bytes(destination, output, cpu_id=cpu_id)
            self.next_destination = destination + len(output)
            self.regs[0x4c] = len(output)
            self.regs[0x88] = 1
            self.busy = False
            self.jobs_completed += 1
            self.total_output_bytes += len(output)
            self.record("Fuji decompressor complete", cpu=cpu_id,
                        output_bytes=len(output), pending_token_bytes=len(self.stream.pending))
            if irq_cpu is not None and self.regs.get(0x8c,0) & 1:
                self.raise_irq(irq_cpu,self.IRQ)
                self.irqs_raised += 1
                job["irq_raised"] = True
                self.record("Fuji decompressor completion IRQ raised", cpu=irq_cpu,
                            line=hex(self.IRQ), output_bytes=len(output),
                            provenance="Actual0x919510 logical100 maps physical0x45; stock0x932be8 acknowledges statusbit0")
        # Approximate byte budget, matched to virtual NAND so the scheduler
        # does not manufacture oversized backlogs absent in the faster physical
        # LZ engine. Actual hardware latency has not been measured.
        self.schedule(max(2, count // self.bytes_per_tick), complete)


@dataclass
class PeripheralDmaState:
    generation: int = 0
    active: bool = False
    scheduled: bool = False
    cpu: int = 0
    alternate: bool = False


class LoaderMemoryDMA(_Registers):
    """Channel0 loader/application memory transfers and bounded channel1 audio TX."""
    BASE = 0xfff02000
    OFFSETS = {channel * 0x40 + offset for channel in range(2) for offset in (0x00, 0x04, 0x08, 0x0c, 0x10, 0x14, 0x24, 0x28, 0x2c, 0x30, 0x34)} | {0x300}

    def __init__(self, *, raise_irq=None, irq_targets=None, **callbacks):
        super().__init__(**callbacks)
        self.raise_irq,self.irq_targets=raise_irq,irq_targets
        self.generation = 0
        self.busy = False
        self.bytes_completed = 0
        self.jobs_aborted = 0
        self.peripheral_channels = {channel: PeripheralDmaState() for channel in range(1, 2)}
        self.audio_endpoint = None

    def contains(self, address, size):
        end = self.BASE + (0x80 if self.audio_endpoint is not None else 0x40)
        return ((self.BASE <= address and address + size <= end)
                or (self.BASE + 0x300 <= address and address + size <= self.BASE + 0x304))

    def mmio_ranges(self):
        """Declared superset of the start addresses contains() accepts."""
        end = self.BASE + (0x80 if self.audio_endpoint is not None else 0x40)
        return ((self.BASE, end), (self.BASE + 0x300, self.BASE + 0x304))

    def _offset(self, address, size):
        offset = super()._offset(address, size)
        if 0x40 <= offset < 0x80 and self.audio_endpoint is None:
            raise UnsupportedDevice('Peripheral DMA requires the selected audio endpoint')
        return offset

    def snapshot(self):
        return {**super().snapshot(), "bytes_completed": self.bytes_completed,
                "jobs_aborted": self.jobs_aborted,
                "supported_mode": "channel0 loader/application fill and copy; X-M1 channel1 audio TX to the declared sink",
                "limits": ["Legacy application mode interpretation comes from X70 0x924f74/0x925108 callers, not measured DMA hardware",
                           "Alternate descriptor words+0xc/+0x10/+0x14 are retained but inactive for these exact nonlinked modes",
                           "Application completion IRQ0x5b routing follows exactly one enabled firmware bank; loader IRQ suppression is inferred",
                           "X-M1 channel1 audio TX consumes bounded, even-length DRAM byte streams; paired descriptors and physical IRQ0x5c are modeled, not DAC output or measured latency"],
                "timing": "deterministic virtual ticks; hardware latency unvalidated"}

    def write(self, cpu_id, address, size, value):
        offset = self._offset(address, size)
        channel, relative = divmod(offset, 0x40)
        if offset < 0x80 and channel:
            return self._write_audio_channel(cpu_id, channel, relative, value)
        value &= 0xffffffff
        if offset == 0x300:
            # Actual INIT0x9246dc stores0after clearing its software registry;
            # it does not reset each channel or poll a peripheral ready bit.
            if value:
                raise UnsupportedDevice("Unknown global memory DMA configuration")
            self.regs[offset] = value
            self.record("Memory DMA global configuration", cpu=cpu_id, value=hex(value))
            return
        if offset == 0x24:
            raise UnsupportedDevice("Loader DMA completion status is read-only")
        self.regs[offset] = value
        if offset != 0x28:
            return
        if value == 8:
            if self.busy:
                self.jobs_aborted += 1
            self.generation += 1
            self.busy = False
            self.regs[0x24] = 0
            return
        if value not in (1, 5) or self.busy:
            raise UnsupportedDevice(f"Unknown loader DMA control {value:#x}")
        config = self.regs.get(0x2c, 0)
        source_width, destination_width = (config >> 12) & 15, (config >> 16) & 15
        mode=config & ~0xff000
        if mode not in (0x1500400,0x500400,0x400400) or not 2 <= source_width <= 5 or source_width != destination_width:
            raise UnsupportedDevice(f"Unknown loader DMA mode {config:#x}")
        application=mode!=0x1500400
        linear_copy=mode==0x400400
        if (any(self.regs.get(n,0) for n in (0x30,0x34)) or
                (not application and any(self.regs.get(n,0) for n in (0x0c,0x10,0x14)))):
            raise UnsupportedDevice("Unsupported loader DMA strides")
        irq_cpu=None
        if application:
            if self.raise_irq is None or self.irq_targets is None:
                raise UnsupportedDevice("Application memory DMA completion IRQ routing is not configured")
            targets=list(self.irq_targets(0x5b))
            if len(targets)!=1 or targets[0] not in (0,1):
                raise UnsupportedDevice("Application memory DMA IRQ bank missing or ambiguous")
            irq_cpu=targets[0]
        source, destination, count = (self.regs.get(n, 0) for n in (0x00, 0x04, 0x08))
        if not 0 < count <= 0x08000000:
            raise UnsupportedDevice("Invalid loader DMA byte count")
        pattern = self.read_bytes(source, count if linear_copy else 32, cpu_id=cpu_id)
        if len(pattern) != (count if linear_copy else 32):
            raise UnsupportedDevice("Truncated loader DMA source")
        if not linear_copy and pattern != pattern[:4] * 8:
            raise UnsupportedDevice("Nonuniform source is outside loader DMA fill mode")
        generation = self.generation
        self.busy = True
        # Stock0x924a5c polls bit0 until clear; do not let a pending
        # application transaction return as if its RAM write had completed.
        self.regs[0x24] = 1
        self.jobs_started += 1
        self.last_job = {"cpu": cpu_id, "source": hex(source),
                         "destination": hex(destination), "bytes": count, "config": hex(config),
                         "operation":"linear copy" if linear_copy else "uniform fill", "irq_cpu":irq_cpu}
        self.record("Loader memory DMA start", cpu=cpu_id, source=hex(source),
                    destination=hex(destination), bytes=count, config=hex(config))
        def complete():
            if generation != self.generation:
                return
            data = pattern if linear_copy else (pattern * ((count + 31) // 32))[:count]
            self.write_bytes(destination, data, cpu_id=cpu_id)
            self.regs[0x24] = 0x40
            self.busy = False
            self.jobs_completed += 1
            self.bytes_completed += count
            self.record("Loader memory DMA complete", cpu=cpu_id, bytes=count)
            if application:
                self.raise_irq(irq_cpu,0x5b)
        self.schedule(max(2, count // 32), complete)

    def _write_audio_channel(self, cpu_id, channel, relative, value):
        base = channel * 0x40
        state = self.peripheral_channels[channel]
        if relative == 0x24:
            raise UnsupportedDevice('Peripheral DMA status is read-only')
        self.regs[base + relative] = value & 0xffffffff
        if relative != 0x28:
            return
        if value & 8:
            state.generation += 1
            state.active = state.scheduled = state.alternate = False
            self.regs[base + 0x24] = 0
            return
        if value & 0x100:
            state.generation += 1
            state.active = state.scheduled = False
            self.regs[base + 0x24] = 0
            return
        if value not in (1, 5) or state.active:
            raise UnsupportedDevice(f'Unsupported peripheral DMA control {channel}:{value:#x}')
        if channel != 1:
            raise UnsupportedDevice('Only target-bound audio DMA channel1 transfer is modeled')
        config = self.regs.get(base + 0x2c, 0)
        if config & ~0x100ff007 != 0x40200010 or config & 7 != channel:
            raise UnsupportedDevice(f'Unsupported audio DMA configuration {channel}:{config:#x}')
        if any(self.regs.get(base + offset, 0) for offset in (0x30, 0x34)):
            raise UnsupportedDevice('Strided audio DMA is unsupported')
        state.active, state.cpu = True, cpu_id
        self.regs[base + 0x24] = 5
        self.wake_audio_channels()

    def wake_audio_channels(self):
        if self.audio_endpoint is None:
            return
        for channel, state in self.peripheral_channels.items():
            base = channel * 0x40
            destination = self.regs.get(base + (0x10 if state.alternate else 0x04), 0)
            if not state.active or state.scheduled or not self.audio_endpoint.can_transmit(destination):
                continue
            state.scheduled = True
            generation = state.generation
            def begin(channel=channel, generation=generation):
                current = self.peripheral_channels[channel]
                if current.generation != generation or not current.active:
                    return
                current.scheduled = False
                self._begin_audio_transfer(channel, generation)
            self.schedule(1000, begin)

    def _begin_audio_transfer(self, channel, generation):
        state, base = self.peripheral_channels[channel], channel * 0x40
        offsets = (0x0c, 0x10, 0x14) if state.alternate else (0x00, 0x04, 0x08)
        source, destination, count = (self.regs.get(base + offset, 0) for offset in offsets)
        if not self.audio_endpoint.can_transmit(destination):
            return
        config = self.regs.get(base + 0x2c, 0)
        if not 0 < count <= 0x100000 or count & 1:
            raise UnsupportedDevice(f'Unsupported audio DMA count {count:#x}')
        if not (0 < source < 0x20000000 or 0x40000000 < source < 0x60000000):
            raise UnsupportedDevice(f'Audio DMA source is not DRAM: {source:#x}')
        if (config >> 12) & 15 not in (0, 1, 2) or (config >> 16) & 15 != 2:
            raise UnsupportedDevice(f'Unsupported audio DMA widths {config:#x}')
        targets = list(self.irq_targets(0x5c)) if self.irq_targets is not None else []
        if len(targets) != 1 or self.raise_irq is None:
            raise UnsupportedDevice('X-M1 audio DMA physical IRQ0x5c requires one configured bank')
        irq_cpu = targets[0]
        payload = bytes(self.read_bytes(source, count, cpu_id=state.cpu))
        if len(payload) != count:
            raise UnsupportedDevice('Truncated audio DMA payload')
        state.scheduled = True
        self.jobs_started += 1
        job = dict(operation='audio transmit', channel=channel, source=hex(source),
                   destination=hex(destination), bytes=count, irq_cpu=irq_cpu, completed=False)
        self.last_job = job
        def complete():
            current = self.peripheral_channels[channel]
            if current.generation != generation or not current.active:
                return
            current.scheduled = False
            self.audio_endpoint.transmit_dma(destination, payload)
            self.jobs_completed += 1
            self.bytes_completed += count
            job['completed'] = True
            repeat = bool(self.regs.get(base + 0x2c, 0) & 0x40000000)
            current.active, current.alternate = repeat, repeat
            self.regs[base + 0x24] = 5 if repeat else 0x40
            self.record('Audio DMA payload consumed', channel=channel, bytes=count,
                        limits='Atomic byte-stream sink; DMA handshake and latency are declared, unmeasured laws')
            self.raise_irq(irq_cpu, 0x5c)
            self.wake_audio_channels()
        self.schedule(max(1000, count * 64), complete)
