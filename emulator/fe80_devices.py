"""FE80 reset, descriptor upload, and companion route setup.

Program bytes are opaque transport data and are never recognized or executed.
"""
import struct

from .hardware import UnsupportedDevice


class FE80Control:
    native_dependencies = frozenset()

    stream=None  # Plain state of the opt-in continuous FE80 stream (class default keeps old checkpoints loadable).
    PAGE_RANGES=((0xfe318000,0x1000),(0xfe3b0000,0x1000),
                 (0xfe80c000,0x1000),(0xfe80d000,0x1000))
    OFFSETS={0xfe80d840,0xfe80d844,0xfe80d848,0xfe80d84c,0xfe80d800,
             0xfe80cc20,0xfe80c540,0xfe80c1c8,0xfe80c1c0,0xfe80c000,
             0xfe3b0000,0xfe318040,0xfe318048,0xfe318010,0xfe318008}
    PROGRAMS={
        0xbdf870:dict(period=12,descriptor='000000038072b500e048000000000000',
            source=0xb57280,bytes=18656,sha256='34131494b53051b95fe32c3a672fe606a5f0eed75d85f1533eb5a25ff1f0db18'),
        0xbdf880:dict(period=13,descriptor='00000003c0e9ad00406e000000000000',
            source=0xade9c0,bytes=28224,sha256='72476fe1dbc845ca8c8877ac24da97a44d8bba3264038d1b335282795729fd8d'),
        0xbdf890:dict(period=16,descriptor='0000000350ebac0068fe000000000000',
            source=0xaceb50,bytes=65128,sha256='3a9118e784fc775a22831b0e97cd1167e541f03380cea8a95406b64c7a120b25'),
        0xb57270:dict(period=12,descriptor='0000000370c6ab00d824010000000000',
            source=0xabc670,bytes=74968,sha256='e6c8c3095d920a4f0a1ec055ed5d801f4ddbd39af5535d51fefe7f84f50c4ce8'),
    }
    ROUTE_SEQUENCE=((0xfe318040,1),(0xfe318040,0),(0xfe318048,1),
                    (0xfe318010,0),(0xfe318008,1))
    UPLOAD_SETUP_PHASES = frozenset(('routed',))
    PERIOD_VALUES = frozenset((0xb0000,0xc0000,0xf0000))

    def __init__(self, board, *, handshake_ticks=2, upload_bytes_per_tick=256, programs=None, upload_setup_phases=None, periods=None):
        if isinstance(handshake_ticks,bool) or not isinstance(handshake_ticks,int) or handshake_ticks<1 or isinstance(upload_bytes_per_tick,bool) or not isinstance(upload_bytes_per_tick,int) or upload_bytes_per_tick<1:
            raise ValueError('FE80 handshake delay and upload throughput must be positive integers')
        if programs is not None:
            from .fe80_contracts import FE80Program
            if (type(programs) is not tuple or
                    any(not isinstance(row,FE80Program) for row in programs) or
                    len({row.descriptor.address for row in programs}) != len(programs)):
                raise ValueError('FE80 programs require unique immutable firmware contracts')
            self.PROGRAMS = {row.descriptor.address:dict(period=row.period,
                descriptor=row.descriptor.data.hex(),source=row.program.address,
                bytes=len(row.program.data),sha256=row.program.sha256) for row in programs}
            for row in programs:
                if row.setup_phase != 'routed':self.PROGRAMS[row.descriptor.address]['setup_phase']=row.setup_phase
        if upload_setup_phases is not None:
            phases = frozenset(upload_setup_phases)
            if not phases or not phases <= {'routed', 'disabled'}:
                raise ValueError('Unknown FE80 transport setup phase')
            if phases != self.UPLOAD_SETUP_PHASES:
                self.UPLOAD_SETUP_PHASES = phases
        if periods is not None:
            if not periods or any(type(p) is not int or not 1 <= p <= 0x10000 for p in periods):
                raise ValueError('Invalid FE80 transport period')
            values = frozenset((p - 1) << 16 for p in periods)
            if values != self.PERIOD_VALUES:
                self.PERIOD_VALUES = values
        self.board=board
        self.handshake_ticks,self.upload_bytes_per_tick=handshake_ticks,upload_bytes_per_tick
        self.registers={};self.phase='idle';self.upload_phase='idle';self.owner=None
        self.busy=False;self.uploaded=False;self.route_index=None;self.route_ready=False
        self.handshakes_started=self.handshakes_completed=self.uploads_started=self.uploads_completed=0
        self.last_upload=None;self.program_data=b''
        board.record('FE80 controller explicit reset fixture',
            limit='Only known setup/program upload acknowledgment; no engine execution or output effects')

    def enable_stream(self,**options):
        from . import fe80_stream
        return fe80_stream.enable(self,**options)

    def contains(self,address,size):
        if self.stream is not None:
            from . import fe80_stream
            return size==4 and fe80_stream.in_pages(address)
        return size==4 and address in self.OFFSETS

    def tick(self,board):
        if self.stream is not None:
            from . import fe80_stream
            fe80_stream.tick(self,board)

    def next_event_tick(self,now):
        if self.stream is not None:
            from . import fe80_stream
            return fe80_stream.due(self)
        return None

    def _access(self,core,address,size):
        if not self.contains(address,size):
            raise UnsupportedDevice(f'Unknown FE80 controller register/access {address:#x}/{size}')
        if self.owner is not None and core!=self.owner:
            raise UnsupportedDevice('Cross-CPU FE80 setup transaction is unvalidated')

    def read(self,core,address,size):
        if self.stream is not None:
            from . import fe80_stream
            return fe80_stream.read(self,core,address)
        self._access(core,address,size)
        if address not in (0xfe80d84c,0xfe80c000):
            raise UnsupportedDevice(f'Unproved FE80 controller register read {address:#x}')
        return self.registers.get(address,0)

    def _handshake(self,core,kind):
        self.busy=True;self.registers[0xfe80d84c]=0
        self.handshakes_started+=1
        self.phase=kind+'-pending'
        self.board.record('FE80 exact setup handshake start',cpu=core,kind=kind,
            virtual_delay=self.handshake_ticks,limit='Bit0 acknowledgment only; no engine/output effect')
        def complete():
            self.registers[0xfe80d84c]=1;self.busy=False
            self.phase='reset-acknowledged' if kind=='reset' else 'enabled'
            self.handshakes_completed+=1
            self.board.record('FE80 exact setup handshake complete',cpu=core,kind=kind,status='0x1')
        self.board.schedule(self.handshake_ticks,complete)

    def _pointer(self,value):
        from .virtual_source import ram_span
        if value & 3:
            raise UnsupportedDevice('FE80 descriptor must be word aligned')
        return ram_span(value,16)[0]

    def _upload(self,core):
        from .virtual_source import ram_span
        pointer=self.registers[0xfe80c1c8];physical=self._pointer(pointer)
        descriptor=bytes(self.board.read_memory(pointer,16,cpu_id=core))
        flags,source,count,reserved=struct.unpack('<4I',descriptor)
        if flags!=0x03000000 or reserved or not 0<count<=16*1024*1024 or source&3:
            raise UnsupportedDevice('Unsupported FE80 DMA descriptor flags, size or alignment')
        ram_span(source,count)
        data=bytes(self.board.read_memory(source,count,cpu_id=core))
        if len(data)!=count:
            raise UnsupportedDevice('FE80 DMA source was truncated')
        self.busy=True;self.upload_phase='pending';self.uploaded=False
        self.registers[0xfe80c000]=0;self.uploads_started+=1
        delay=max(self.handshake_ticks,(len(data)+self.upload_bytes_per_tick-1)//self.upload_bytes_per_tick)
        job=dict(cpu=core,descriptor_pointer=hex(pointer),descriptor_physical=hex(physical),
            descriptor_hex=descriptor.hex(),source=hex(source),bytes=len(data),
            prefix_hex=data[:256].hex(),latency_ticks=delay,
            completed=False,effect='Opaque internal program retained; no program execution/RAM/pixel/IRQ effect')
        self.last_upload=job
        self.board.record('FE80 exact program upload start',**job)
        def complete():
            self.program_data=data;self.registers[0xfe80c000]=0x10
            self.upload_phase='completed';self.uploaded=True;self.busy=False
            self.uploads_completed+=1;job['completed']=True
            self.board.record('FE80 exact program upload complete',**job)
        self.board.schedule(delay,complete)

    def write(self,core,address,size,value):
        if self.stream is not None:
            if not 0<=value<=0xffffffff:raise UnsupportedDevice('FE80 write exceeds a32-bit word')
            from . import fe80_stream
            fe80_stream.write(self,core,address,value);return
        self._access(core,address,size)
        if not 0<=value<=0xffffffff:
            raise UnsupportedDevice('FE80 write exceeds a32-bit word')
        if self.busy:
            raise UnsupportedDevice('FE80 setup mutation while acknowledgment is pending')
        if address==0xfe80d84c:
            raise UnsupportedDevice('FE80 handshake status is read-only')
        if address==0xfe80d840:
            if value!=0:raise UnsupportedDevice('Only stock FE80 reset-preparation value0 is supported')
            self.owner=core;self.phase='reset-prepared';self.upload_phase='idle';self.uploaded=False
            self.registers[0xfe80d84c]=0;self.route_ready=False;self.route_index=None
        elif address==0xfe80d844:
            if value==1 and self.phase=='reset-prepared':self._handshake(core,'reset')
            elif value==1 and self.phase=='enable-requested' and self.uploaded and self.route_ready:self._handshake(core,'enable')
            elif value==0 and self.phase=='period-programmed':self.phase='reset-released'
            else:raise UnsupportedDevice(f'Unknown FE80 handshake request/order phase={self.phase},value={value:#x}')
        elif address==0xfe80d848:
            if self.phase!='reset-acknowledged' or value not in self.PERIOD_VALUES:
                raise UnsupportedDevice('FE80 period/order is outside the selected stock caller values')
            self.phase='period-programmed'
        elif address==0xfe80d800:
            if value==0 and self.phase=='reset-released':self.phase='disabled'
            elif value==0x1ff and self.phase in self.UPLOAD_SETUP_PHASES and self.upload_phase=='released' and self.route_ready:self.phase='enable-requested'
            else:raise UnsupportedDevice(f'Unknown FE80 enable/order phase={self.phase},value={value:#x}')
        elif address==0xfe80cc20:
            if value!=0x44444 or self.phase!='disabled':raise UnsupportedDevice('Unknown FE80 routing value/order')
            self.phase='routed'
        elif address==0xfe80c540:
            if value==0x40001 and self.phase in self.UPLOAD_SETUP_PHASES and self.upload_phase=='idle':self.upload_phase='prepared'
            elif value==0x40000 and self.upload_phase=='release-set':self.upload_phase='released'
            else:raise UnsupportedDevice('Unknown FE80 program-channel control/order')
        elif address==0xfe80c1c8:
            if self.upload_phase!='prepared':raise UnsupportedDevice('FE80 program pointer before exact channel setup')
            self._pointer(value)
            if self.phase not in self.UPLOAD_SETUP_PHASES:
                raise UnsupportedDevice('FE80 descriptor setup phase differs from the selected transport')
            self.upload_phase='pointer-set'
        elif address==0xfe80c1c0:
            if value==1 and self.upload_phase=='pointer-set':self._upload(core)
            elif value==0 and self.upload_phase=='acknowledged':self.upload_phase='stopped'
            elif value==0x100 and self.upload_phase=='stopped':self.upload_phase='release-set'
            else:raise UnsupportedDevice('Unknown FE80 program transfer command/order')
        elif address==0xfe80c000:
            if value!=0x10 or self.upload_phase!='completed' or self.registers.get(address)!=0x10:
                raise UnsupportedDevice('Only exact completed-program bit4 acknowledgment is supported')
            self.registers[address]=0;self.upload_phase='acknowledged'
            self.board.record('FE80 program completion acknowledged',cpu=core,value='0x10')
            return
        elif address==0xfe3b0000:
            if value!=7 or self.upload_phase!='released':raise UnsupportedDevice('Unknown companion route setup/order')
            self.route_index=0;self.route_ready=False
        elif address in (0xfe318040,0xfe318048,0xfe318010,0xfe318008):
            if (address==0xfe318040 and value==1 and self.route_ready and self.upload_phase=='released'):
                self.route_index=0;self.route_ready=False
            if self.route_index is None or self.route_index>=len(self.ROUTE_SEQUENCE) or (address,value)!=self.ROUTE_SEQUENCE[self.route_index]:
                raise UnsupportedDevice('Unknown companion reset/setup order or value')
            self.route_index+=1
            if self.route_index==len(self.ROUTE_SEQUENCE):
                self.route_ready=True
                self.board.record('FE80 companion exact setup complete',cpu=core,
                    limit='Register bookkeeping only; physical device/function/output unknown')
        else:raise UnsupportedDevice(f'Unknown FE80 write {address:#x}')
        self.registers[address]=value

    def snapshot(self):
        return dict(device=type(self).__name__,phase=self.phase,upload_phase=self.upload_phase,
            busy=self.busy,owner=self.owner,uploaded=self.uploaded,route_ready=self.route_ready,
            handshakes_started=self.handshakes_started,handshakes_completed=self.handshakes_completed,
            uploads_started=self.uploads_started,uploads_completed=self.uploads_completed,
            last_upload=self.last_upload,
            registers={hex(k):hex(v) for k,v in sorted(self.registers.items())},
            limits=['Reset preparation, bit0 handshakes, opaque descriptor uploads, and companion route register order only.',
                    'Handshake and upload delays are explicit unmeasured transport fixtures.',
                    'Uploaded programs are opaque retained data; no execution, numerical RAM output, pixels, or IRQs are modeled.',
                    'Companion FE3B/FE31 roles are unverified; only the stock register setup order is retained.',
                    'Unknown commands, offsets, reads, descriptors, program mutations, and concurrent transactions stop explicitly.'])
