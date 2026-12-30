"""Two stock image-output banks and a declared virtual image stream."""

from .hardware import UnsupportedDevice
from .image_deadlines import observed_access, observe_sources
from .virtual_source import source_epochs, epoch_key, ram_span
from .image_stream import ImageStreamProfile


STOP_PROFILE = 'stock-initial-image-banks-bit0-stop-ack-unmeasured'
IDLE_STOP_PROFILE = 'stock-idle-image-banks-bit0-stop-ack-unmeasured'
STOP_PROFILES = (STOP_PROFILE, IDLE_STOP_PROFILE)
DATA_PROFILE = 'declared-postisp-yycbcr-scene-unmeasured'
DATA_PROFILES = (DATA_PROFILE, *ImageStreamProfile)


class ImageWorkControl:
    @property
    def native_dependencies(self):
        if self.stream is not None:
            return frozenset({'interrupt_routing'})
        return frozenset({'interrupts'}) if self.data_profile == DATA_PROFILE else frozenset()

    @property
    def deadline_needs_mirror(self):
        return self.stream is None and bool(self.native_dependencies)

    stream=None  # Plain state of the opt-in continuous image stream.
    BASES = (0xfff12000, 0xfff13000)
    CONFIG_MASKS = {0x04:0x0fff0fff, 0x08:0x8000ffff, 0x0c:0x0000ffff,
        0x14:0x1fff1fff, 0xb0:0x07ff07ff, 0xb4:0x07ff07ff,
        0xb8:0x01ff0037, 0xc0:0x3ffffff0, 0xc4:0x00001ff8, 0xf4:0x0000000f}
    CONFIG_ORDER = (0x04,0x08,0x0c,0x14,0xb0,0xb4,0xb8,0xc0,0xc4,0xf4)
    # 10CBB44/92AA90 repeat desired tuples; 92AA9C reads retained dimensions without polling or a new DMA/IRQ.
    ACTIVE_CONFIG_LIMIT = 256 * len(CONFIG_ORDER)
    #10CB618 and10CA754 retain initial/reset configuration only. Neither
    #writes image control or supplies a completion/status response.
    PASSIVE_CONFIG_MASKS = {0x10:0x1fff1fff,0x18:0x1fff1fff,0x1c:0x7fff7fff,
        0x20:0x003f000f,**{o:0x1ffff for o in range(0x30,0xac,4)}}
    PASSIVE_CONFIG_ORDER = (0x10,0x18,0x1c,0x20,*range(0x30,0xac,4))
    PASSIVE_CONFIG_LIMIT = 256
    IDLE_RESET_SEQUENCE = (('write',0x10),('read',0x1c),('read',0x20),
        ('write',0x1c),('write',0x20),*(('write',o) for o in range(0x30,0xac,4)))
    ALL_CONFIG_MASKS = {**CONFIG_MASKS,**PASSIVE_CONFIG_MASKS}
    READABLE = frozenset((0x00,*ALL_CONFIG_MASKS))
    WRITABLE = frozenset((0x00,0xd4,0xd8,*ALL_CONFIG_MASKS))
    STOP_ACK = 0x33ff1
    IRQ_CONTRACT = ((0x2f,0x2c,0x92a71c),(0x30,0x2d,0x92a74c))

    def __init__(self, board, stop_profile=None, stop_ticks=2, data_profile=None, data_ticks=400000):
        if stop_profile is not None and stop_profile not in STOP_PROFILES:
            raise ValueError('Unknown image-bank stop profile')
        if type(stop_ticks) is not int or stop_ticks<1:
            raise ValueError('Image-bank stop delay must be a positive integer')
        if data_profile is not None and data_profile not in DATA_PROFILES:
            raise ValueError('Unknown image virtual data profile')
        if data_profile == ImageStreamProfile.XM1.value:
            data_profile = ImageStreamProfile.XM1
        if type(data_ticks) is not int or data_ticks < 1:
            raise ValueError('Image virtual data delay must be a positive integer')
        self.board=board
        self.stop_profile=stop_profile
        self.stop_ticks=stop_ticks
        self.data_profile,self.data_ticks=data_profile,data_ticks
        self.pending_data=None
        self.data_history=[]
        self.dma_busy=False
        self.registers={base+off:0 for base in self.BASES
            for off in (0x00,0xd4,0xd8,*self.ALL_CONFIG_MASKS)}
        self.banks=[dict(state='initial-inactive-fixture',pending_stop=None,last_stop=None,
            config_step=0,configuration_writes=[],registration=None,arm=None,
            passive_configuration_writes=[],passive_prior_words={},passive_started=False,
            passive_stores=0,passive_ledger=None,
            active_config_step=0,active_generation=0,active_configuration_writes=[],
            pending_completion=None,
            stop_requests=0,stop_completions=0,stop_acknowledgments=0) for _ in self.BASES]
        self.busy=False
        self.writes=[]
        self.last_rejected=None
        board.record('Image work banks initial fixture',bases=[hex(a) for a in self.BASES],
            stop_profile=stop_profile,stop_ticks=stop_ticks,
            evidence='Frozen225 original-byte audit:92A8D0 stop,10CBB44 seven setter families,92B978 registration,92A9AC desired arm',
            limits='Zero initial configuration/inactive controls and optional bit0 acknowledgment latency/meaning are unmeasured; no DMA,image,status event,IRQ,callback,metadata,pixels or completion')
        if type(data_profile) is ImageStreamProfile:
            self.enable_stream(profile=data_profile, data_delay_ticks=data_ticks)

    def contains(self, address, size):
        return any(base<=address<base+0x100 for base in self.BASES)

    def _reject(self,operation,core,address,size,value=None,reason='Unknown image-bank operation'):
        self.last_rejected=dict(operation=operation,cpu=core,address=hex(address),size=size,
            value=hex(value) if type(value) is int else repr(value),reason=reason)
        self.board.record('Image work bank operation rejected',**self.last_rejected)
        raise UnsupportedDevice(f'{reason}: {address:#x}/{size}')

    def _offset(self,operation,core,address,size,value=None):
        for channel,base in enumerate(self.BASES):
            if base<=address<base+0x100:
                offset=address-base
                allowed=self.READABLE if operation=='read' else self.WRITABLE
                if size!=4 or offset not in allowed:
                    self._reject(operation,core,address,size,value,
                        reason='Unknown image-bank offset or non-WORD access')
                return channel,offset
        self._reject(operation,core,address,size,value,reason='Address outside image banks')

    @classmethod
    def _config_valid(cls, offset, value):
        if type(value) is not int or not 0<=value<=0xffffffff or value&~cls.ALL_CONFIG_MASKS[offset]:
            return False
        if offset==0xb0:
            return (value&0x7ff)>=7 and (value&7)==7
        if offset==0xb4:
            return (value&0x7ff)>=7 and (value&7)==7 and ((value>>16)&7)==0
        if offset==0xb8:
            return (value&7)<=4
        if offset==0x20:
            return (value&0xf)<=8 and ((value>>16)&0x3f)<=0x20
        return True

    def _config_words(self, channel):
        base=self.BASES[channel]
        if any(type(self.registers[base+off]) is not int
                or not 0<=self.registers[base+off]<=0xffffffff for off in self.ALL_CONFIG_MASKS):
            raise UnsupportedDevice('Image-bank configuration word has unknown type or range')
        return tuple((base+off,self.registers[base+off]) for off in sorted(self.ALL_CONFIG_MASKS))

    @staticmethod
    def _passive_ledger(events):
        return tuple((event['step'],event['cpu'],int(event['address'],16),
            event['old_word'],event['word'],event['tick']) for event in events)

    def _validate_passive(self,channel):
        bank=self.banks[channel];base=self.BASES[channel]
        events=bank['passive_configuration_writes'];prior=bank['passive_prior_words']
        stores=bank['passive_stores']
        if (not isinstance(events,list) or not isinstance(prior,dict) or type(stores) is not int
                or not 0<=stores<=self.PASSIVE_CONFIG_LIMIT or len(events)!=stores
                or type(bank['passive_started']) is not bool or bank['passive_started']!=(stores>0)):
            raise UnsupportedDevice('Image-bank passive configuration marker/count/history changed')
        current={};previous_tick=0
        for step,event in enumerate(events):
            if not isinstance(event,dict) or not isinstance(event.get('address'),str):
                raise UnsupportedDevice('Image-bank passive configuration access is not a plain typed record')
            try:address=int(event['address'],16)
            except ValueError as error:
                raise UnsupportedDevice('Image-bank passive configuration address is malformed') from error
            offset=address-base
            if (offset not in self.PASSIVE_CONFIG_MASKS or event['address']!=hex(address)
                    or event.get('operation')!='write' or type(event.get('step')) is not int or event['step']!=step
                    or type(event.get('cpu')) is not int or event['cpu'] not in (0,1)
                    or type(event.get('tick')) is not int or not previous_tick<=event['tick']<=0xffffffffffffffff
                    or not self._config_valid(offset,event.get('word'))
                    or not self._config_valid(offset,event.get('old_word'))
                    or event.get('value')!=hex(event['word']) or event.get('old')!=hex(event['old_word'])
                    or event['old_word']!=current.get(hex(address),prior.get(hex(address)))):
                raise UnsupportedDevice('Image-bank passive configuration store/prior chain changed')
            current[hex(address)]=event['word'];previous_tick=event['tick']
        registers=self.registers
        if (set(prior)!=set(current)
                or any(not self._config_valid(int(a,16)-base,prior[a]) for a in current)
                or any(type(registers[int(a,16)]) is not int or registers[int(a,16)]!=w
                    for a,w in current.items())
                or bank['passive_ledger']!=(self._passive_ledger(events) if stores else None)):
            raise UnsupportedDevice('Image-bank passive configuration current words or ledger changed')

    def _idle_quiescent(self, *, historical=False):
        """Require modeled transfers and completions to be drained."""
        if (self.pending_data is not None or not historical and self.dma_busy
                or any(b['pending_completion'] is not None or b['active_config_step']
                       for b in self.banks)):
            raise UnsupportedDevice('Idle image-bank stop requires modeled DMA/completions/configuration drained')

    def _idle_reset_access(self,operation,core,channel,offset,value=None):
        bank=self.banks[channel]
        if bank['state']!='active-idle-stopped':return False
        step=bank['idle_reset_step']
        if (self.stop_profile!=IDLE_STOP_PROFILE or bank['last_stop']['state']!='poll-observed'
                or type(core) is not int or core!=bank['last_stop']['cpu']
                or step>=len(self.IDLE_RESET_SEQUENCE)
                or (operation,offset)!=self.IDLE_RESET_SEQUENCE[step]):
            self._reject(operation,core,self.BASES[channel]+offset,4,value,
                reason='Idle image-bank reset requires its bounded stock write/read sequence and owner')
        if operation=='write':
            expected=(0x10001000 if offset==0x10 else 0 if offset==0x1c else
                      self.registers[self.BASES[channel]+0x20] if offset==0x20 else 0x10000)
            if value!=expected:
                self._reject(operation,core,self.BASES[channel]+offset,4,value,
                    reason='Idle image-bank reset word differs from its stock retained-enum recipe')
        bank['idle_reset_step']+=1
        if bank['idle_reset_step']==len(self.IDLE_RESET_SEQUENCE):
            bank['idle_reset_completed_tick']=self.board.virtual_ticks
        return True

    def enable_stream(self,**options):
        from . import image_stream
        return image_stream.enable(self,**options)

    @observed_access
    def read(self, core, address, size):
        from . import image_stream
        diagnostic=image_stream.register_snapshot_read(self,core,address,size)
        if diagnostic is not None:return diagnostic
        channel,offset=self._offset('read',core,address,size)
        if self.stream is not None:
            from . import image_stream
            return image_stream.read(self,core,channel,offset)
        bank=self.banks[channel]
        self._validate_passive(channel)
        value=self.registers[address]
        if type(value) is not int or not 0<=value<=0xffffffff:
            self._reject('read',core,address,size,reason='Image-bank retained value has unknown type')
        if offset==0x00:
            if value not in (0,1,0x10001):
                self._reject('read',core,address,size,reason='Unmodeled image-bank control/status state')
            if (bank['state']=='active-idle-stopped' and value==1
                    and bank['last_stop']['state']=='responded' and core==bank['last_stop']['cpu']):
                bank['last_stop'].update(state='poll-observed',poll_observed_tick=self.board.virtual_ticks)
                self.board.record('Image work idle stop poll observed',channel=channel,cpu=core,
                    control='0x1',tick=self.board.virtual_ticks,
                    effects='Actual control-bit0 read; no D4/D8, IRQ, callback or software registration effect')
        elif offset in self.ALL_CONFIG_MASKS:
            # Initial zero words are a declared fixture, even when width-minus1
            # zero could not be produced by the real aligned-width setter.
            written=any(e['address']==hex(address) for e in
                (*bank['configuration_writes'],*bank['passive_configuration_writes']))
            if written and not self._config_valid(offset,value):
                self._reject('read',core,address,size,reason='Image-bank retained configuration changed')
            if bank['state']=='active-idle-stopped' and bank['idle_reset_step'] in (1,2):
                self._idle_reset_access('read',core,channel,offset)
        return value

    @observed_access
    def write(self, core, address, size, value):
        channel,offset=self._offset('write',core,address,size,value)
        if type(value) is not int or not 0<=value<=0xffffffff:
            self._reject('write',core,address,size,value,reason='Image-bank word exceeds32bits')
        if self.stream is not None:
            from . import image_stream
            image_stream.write(self,core,channel,offset,value)
            return
        bank=self.banks[channel]
        self._validate_passive(channel)
        if any(b['pending_stop'] is not None for b in self.banks):
            self._reject('write',core,address,size,value,
                reason='Image-bank configuration mutation during pending stop acknowledgment')
        old=self.registers[address]
        if type(old) is not int or not 0<=old<=0xffffffff:
            self._reject('write',core,address,size,value,reason='Image-bank previous word has unknown type or range')
        event=dict(cpu=core,address=hex(address),value=hex(value),old=hex(old),tick=self.board.virtual_ticks)
        if offset==0x00:
            if value==0:
                if self.stop_profile not in STOP_PROFILES:
                    self._reject('write',core,address,size,value,
                        reason='Image-bank bit0 stop response requires an explicit unmeasured profile')
                initial=(old==0 and bank['state']=='initial-inactive-fixture' and not bank['stop_requests'])
                if not initial:
                    if (self.stop_profile!=IDLE_STOP_PROFILE or old!=0x10001
                            or bank['state']!='armed-awaiting-input' or bank['arm'] is None
                            or bank['registration'] is None or bank['config_step']!=len(self.CONFIG_ORDER)
                            or bank.get('idle_stop_requests',0) or type(core) is not int or core not in (0,1)):
                        self._reject('write',core,address,size,value,
                            reason='Only first inactive or explicit quiescent active image-bank stop is modeled')
                    self._idle_quiescent()
                    if any(not self._config_valid(o,self.registers[self.BASES[channel]+o])
                           for o in self.ALL_CONFIG_MASKS):
                        self._reject('write',core,address,size,value,reason='Idle image-bank stop configuration changed')
                pending=dict(cpu=core,channel=channel,request=0,old=old,
                    requested_tick=self.board.virtual_ticks,due_tick=self.board.virtual_ticks+self.stop_ticks,
                    configuration=self._config_words(channel),state='waiting')
                if not initial:
                    pending.update(kind='active-idle',generation=bank['active_generation'])
                    bank.update(idle_stop_requests=1,idle_reset_step=0)
                bank['pending_stop']=pending
                bank['stop_requests']+=1
                bank['state']='waiting-initial-stop' if initial else 'waiting-active-idle-stop'
                self.busy=True
            elif value==0x10001:
                if (old!=1 or bank['state']!='stopped-configurable'
                        or bank['config_step']!=len(self.CONFIG_ORDER)
                        or bank['registration'] is None or bank['arm'] is not None
                        or self.registers[self.BASES[channel]+0xc0]==0):
                    self._reject('write',core,address,size,value,
                        reason='Image-bank desired arm requires complete stopped configuration and registration')
                bank['arm']=dict(channel=channel,requested_tick=self.board.virtual_ticks,
                    configuration=self._config_words(channel),state='armed-awaiting-input',
                    desired_control=hex(value),destination=hex(self.registers[self.BASES[channel]+0xc0]),
                    logical_irq=hex(self.IRQ_CONTRACT[channel][0]),physical_irq=hex(self.IRQ_CONTRACT[channel][1]),
                    isr=hex(self.IRQ_CONTRACT[channel][2]),
                    effects='Desired request only; data,latching,completion cause and IRQ remain unresolved')
                bank['state']='armed-awaiting-input'
            else:
                self._reject('write',core,address,size,value,
                    reason='Unknown image-bank control command or active stop/completion')
        elif offset==0xd4:
            if value==1 and self.data_profile==DATA_PROFILE:
                completion=bank['pending_completion']
                if completion is None or completion['state']!='data-before-irq':
                    self._reject('write',core,address,size,value,
                        reason='Image event ACK requires its delivered virtual payload and IRQ')
                completion.update(state='acknowledged',acknowledged_tick=self.board.virtual_ticks)
                job=self.data_history[-1]
                job['outputs'][channel]['acknowledged_tick']=self.board.virtual_ticks
                if all('acknowledged_tick' in item for item in job['outputs']):
                    job['state']='acknowledged'
                bank['pending_completion']=None
                bank['state']='armed-awaiting-input'
                self.registers[address]=value;self.writes.append(event)
                self.board.record('Virtual image data acknowledged',channel=channel,**event,
                    epoch=completion['epoch'],effects='Guest D4 acknowledgment; no callback or kernel pending-bit change')
                return
            if (value!=self.STOP_ACK or bank['state']!='initial-stop-responded'
                    or old!=0 or bank['stop_acknowledgments']):
                self._reject('write',core,address,size,value,
                    reason='Only exact initial-stop D4=33FF1 acknowledgment is modeled; active eventACK is unresolved')
            bank['stop_acknowledgments']+=1
            bank['state']='stopped-configurable'
            bank['last_stop']['state']='acknowledged'
            bank['last_stop']['acknowledged_tick']=self.board.virtual_ticks
        elif offset==0xd8:
            if (value!=1 or old!=0 or bank['state']!='stopped-configurable'
                    or bank['registration'] is not None or bank['config_step']!=len(self.CONFIG_ORDER)):
                self._reject('write',core,address,size,value,
                    reason='Image-bank D8 registration requires one complete stopped configuration')
            bank['registration']=dict(channel=channel,requested_tick=self.board.virtual_ticks,
                value=1,effects='Registration selection retained; no IRQ or event is emitted')
        elif offset in self.PASSIVE_CONFIG_MASKS:
            idle=bank['state']=='active-idle-stopped'
            if ((not idle and (bank['state']!='stopped-configurable' or bank['registration'] is not None))
                    or bank['config_step']!=len(self.CONFIG_ORDER)
                    or not self._config_valid(offset,value) or bank['passive_stores']>=self.PASSIVE_CONFIG_LIMIT
                    or type(core) is not int or core not in (0,1)
                    or type(self.board.virtual_ticks) is not int or not 0<=self.board.virtual_ticks<=0xffffffffffffffff
                    or bank['passive_stores'] and self.board.virtual_ticks<bank['passive_configuration_writes'][-1]['tick']):
                self._reject('write',core,address,size,value,
                    reason='Image-bank passive configuration requires complete stopped fields before registration')
            if idle:self._idle_reset_access('write',core,channel,offset,value)
            entry={**event,'operation':'write','word':value,'old_word':old,'step':bank['passive_stores']}
            bank['passive_prior_words'].setdefault(hex(address),old)
            bank['passive_configuration_writes'].append(entry)
            bank['passive_stores']+=1;bank['passive_started']=True
            bank['passive_ledger']=self._passive_ledger(bank['passive_configuration_writes'])
        else:
            if self.data_profile == DATA_PROFILE and bank['arm'] is not None:
                step=bank['active_config_step']
                if (bank['state'] not in ('armed-awaiting-input','data-delivered-awaiting-ack')
                        or offset!=self.CONFIG_ORDER[step] or not self._config_valid(offset,value)
                        or len(bank['active_configuration_writes'])>=self.ACTIVE_CONFIG_LIMIT):
                    self._reject('write',core,address,size,value,
                        reason='Virtual image next tuple requires a bounded ordered ten-field update')
                bank['active_configuration_writes'].append({**event,'step':step,
                    'generation':bank['active_generation']+1})
                bank['active_config_step']=(step+1)%len(self.CONFIG_ORDER)
                if bank['active_config_step']==0:bank['active_generation']+=1
                self.registers[address]=value;self.writes.append(event)
                self.board.record('Image next desired tuple retained',channel=channel,**event,
                    generation=bank['active_generation'],effects='Explicit next-frame latching convention; in-flight tuple unchanged')
                return
            step=bank['config_step']
            if (bank['state']!='stopped-configurable' or bank['registration'] is not None
                    or step>=len(self.CONFIG_ORDER) or offset!=self.CONFIG_ORDER[step]
                    or not self._config_valid(offset,value)):
                self._reject('write',core,address,size,value,
                    reason='Image-bank initial configuration requires the complete ordered stock setter fields/domains')
            bank['config_step']+=1
            bank['configuration_writes'].append({**event,'step':step})
        self.registers[address]=value
        self.writes.append(event)
        self.board.record('Image work bank retained write',channel=channel,state=bank['state'],**event,
            effects='Declared initial stop handshake or guest configuration/request only; no DMA,data,event IRQ,metadata or pixels')

    def _observe_guest_state(self):
        observe_sources(self)

    def tick(self, board):
        deadline=self.next_event_tick(board.virtual_ticks)
        if deadline is None or board.virtual_ticks<deadline:return
        observe_sources(self)
        now=board.virtual_ticks
        if self.stream is not None:
            from . import image_stream
            image_stream.tick(self,board)
            return
        for channel,bank in enumerate(self.banks):
            self._validate_passive(channel)
            pending=bank['pending_stop']
            if pending is None or now<pending['due_tick']:continue
            base=self.BASES[channel]
            idle=pending.get('kind')=='active-idle'
            if (idle and (self.stop_profile!=IDLE_STOP_PROFILE
                    or bank['active_generation']!=pending['generation'])):
                raise UnsupportedDevice('Image-bank pending idle stop profile/generation changed')
            if idle:self._idle_quiescent()
            if (pending['state']!='waiting' or bank['state']!=('waiting-active-idle-stop' if idle else 'waiting-initial-stop')
                    or type(self.registers[base]) is not int or self.registers[base]!=0
                    or self._config_words(channel)!=pending['configuration']):
                raise UnsupportedDevice('Image-bank pending stop configuration/control changed')
            self.registers[base]=1
            bank['stop_completions']+=1
            bank['state']='active-idle-stopped' if idle else 'initial-stop-responded'
            bank['last_stop']={**pending,'state':'responded','completed_tick':now,
                'inference':('Unmeasured already-idle active-bank bit0 response; no data/IRQ/callback or registration change'
                    if idle else 'Unmeasured inactive-bank clear/poll-bit0-set response only; not image/data completion')}
            bank['pending_stop']=None
            self.board.record('Image work idle stop response' if idle else 'Image work initial stop response',
                channel=channel,control='0x1',tick=now,
                inference=bank['last_stop']['inference'])
        if self.data_profile==DATA_PROFILE:
            self._tick_data(now)
        self.dma_busy=self.pending_data is not None
        self.busy=any(b['pending_stop'] is not None for b in self.banks) or self.dma_busy

    def _data_route(self,channel):
        line=self.IRQ_CONTRACT[channel][1]
        controller=getattr(self.board,'interrupts',None)
        targets=[] if controller is None else [cpu for cpu,bank in enumerate(controller.banks)
            if bank.enabled&(1<<line)]
        if len(targets)!=1:
            raise UnsupportedDevice('Virtual image requires one firmware-enabled IRQ route per bank')
        return targets[0]

    def _data_tuple(self,channel):
        base=self.BASES[channel];r=self.registers
        if r[base]!=0x10001 or any(not self._config_valid(off,r[base+off]) for off in self.ALL_CONFIG_MASKS):
            raise UnsupportedDevice('Virtual image desired control or typed configuration changed')
        width,height=(r[base+0xb0]&0x7ff)+1,((r[base+0xb0]>>16)&0x7ff)+1
        stride=2*r[base+0xc4]
        source_width,source_height=(r[base+4]&0xfff)+1,((r[base+4]>>16)&0xfff)+1
        if width&1 or stride<2*width or stride*height>64*1024*1024:
            raise UnsupportedDevice('Virtual image candidate pixel geometry is invalid')
        address=r[base+0xc0];begin,end=ram_span(address,stride*height)
        return dict(channel=channel,address=hex(address),physical_begin=begin,physical_end=end,
            width=width,height=height,stride_bytes=stride,bytes=stride*height,
            source_width=source_width,source_height=source_height,
            generation=self.banks[channel]['active_generation'],route=self._data_route(channel),
            configuration=self._config_words(channel),
            assumptions='Candidate YYCbCr; stride=2*C4; full analytic source resampling; sampled tuple at arm/update')

    def _data_source_epochs(self):
        return source_epochs(self.board)

    def _ready_data_epoch(self):
        if self.pending_data is not None or len(self.data_history)>=2:
            return None
        if any(b['state']!='armed-awaiting-input' or b['arm'] is None
               or b['pending_completion'] is not None or b['active_config_step'] for b in self.banks):
            return None
        epochs=self._data_source_epochs()
        if not epochs:return None
        epoch=epochs[-1]
        if self.data_history:
            last=self.data_history[-1]
            if epoch_key(epoch)==epoch_key(last['epoch']):return None
            if any(b['active_generation']<=item['generation'] for b,item in zip(self.banks,last['outputs'])):
                return None
        return epoch

    def _tick_data(self,now):
        pending=self.pending_data
        if pending is not None and now>=pending['due_tick']:
            from fujimod._native.emulator import virtual_scene_yycbcr
            payloads=[]
            for item in pending['outputs']:
                begin,end=ram_span(int(item['address'],16),item['bytes'])
                if (begin,end)!=(item['physical_begin'],item['physical_end']):
                    raise UnsupportedDevice('Virtual image sampled DRAM span changed')
                if self._data_route(item['channel'])!=item['route']:
                    raise UnsupportedDevice('Virtual image IRQ route changed while payload pending')
                data=virtual_scene_yycbcr(item['width'],item['height'],item['stride_bytes'],
                    pending['epoch']['frame'],item['source_width'],item['source_height'],
                    0,0,item['source_width'],item['source_height'])
                if len(data)!=item['bytes']:
                    raise UnsupportedDevice('Native virtual image length differs from sampled span')
                payloads.append(data)
            for item,data in zip(pending['outputs'],payloads):
                self.board.write_memory(int(item['address'],16),data)
            pending.update(state='data-before-irq',completed_tick=now)
            for item in pending['outputs']:
                channel=item['channel'];bank=self.banks[channel]
                bank['pending_completion']=dict(state='data-before-irq',epoch=dict(pending['epoch']),
                    completed_tick=now)
                bank['state']='data-delivered-awaiting-ack'
                self.board.queue_irq(item['route'],self.IRQ_CONTRACT[channel][1])
            self.data_history.append(pending);self.pending_data=None
            self.board.record('Virtual image payloads delivered before IRQ',epoch=pending['epoch'],outputs=pending['outputs'])
        epoch=self._ready_data_epoch()
        if epoch is None:return
        outputs=[self._data_tuple(channel) for channel in range(2)]
        if outputs[0]['physical_begin']<outputs[1]['physical_end'] and outputs[1]['physical_begin']<outputs[0]['physical_end']:
            raise UnsupportedDevice('Virtual image output spans overlap')
        self.pending_data=dict(state='sampled-awaiting-data',epoch=dict(epoch),outputs=outputs,
            requested_tick=now,due_tick=now+self.data_ticks,
            assumptions='Declared post-ISP source and unmeasured delay/latching; no silicon ISP or frame clock claim')
        self.board.record('Virtual image tuple sampled',**self.pending_data)

    def next_event_tick(self, now):
        if self.stream is not None:
            from . import image_stream
            return image_stream.due(self)
        due=[b['pending_stop']['due_tick'] for b in self.banks if b['pending_stop'] is not None]
        if self.pending_data is not None:
            due.append(self.pending_data['due_tick'])
        elif self.data_profile==DATA_PROFILE and self._ready_data_epoch() is not None:
            due.append(now)
        return min(due) if due else None

    def snapshot(self):
        result=dict(name='ImageWorkControl',bases=[hex(a) for a in self.BASES],
            stream=self.stream,stop_profile=self.stop_profile,stop_ticks=self.stop_ticks,busy=self.busy,
            data_profile=self.data_profile,data_ticks=self.data_ticks,dma_busy=self.dma_busy,
            pending_data=self.pending_data,data_history=self.data_history,
            registers={hex(a):hex(v) for a,v in sorted(self.registers.items())},
            banks=self.banks,writes=self.writes,last_rejected=self.last_rejected,
            limits=['Initial zero controls/configuration and stop response timing are unmeasured.',
                    'The image stream latches destinations and geometry on declared source edges, writes YYCbCr bytes before physical IRQ2C/2D, and requires guest D4 acknowledgments.',
                    'Synthetic image data does not establish sensor, optical, focus or captured-frame equivalence.'])
        return result
