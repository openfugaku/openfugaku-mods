"""Bounded four-byte stabilization-controller register protocol.

Command widths come from the supplied XQ command table. Chip select pulses
between bytes, so framing is four MSB-first bytes, not a CS transaction.
Status/telemetry and reset RAM contents are explicit synthetic inputs. Opaque
write-only uploads are retained as transport counts/CRC; they authorize no
status change, completion or effect. No optical stabilization is simulated.
"""
import zlib
from ..hardware import UnsupportedDevice


class WordStabilizer:
    WRITE_BITS={1:3,3:8,4:1,5:1,6:0,7:10,0x10:13,0x11:13,
                **{i:8 for i in range(0x12,0x18)},0x19:16,0x1a:16,
                0x1b:3,0x1d:3,0xf:18,9:1,0x21:8,0x24:24,
                0x25:2,0x28:0,0x29:3,0x2a:1,0x2b:12}
    SELECT_BITS={2:8,0x18:3,0x1c:2,0x1e:2,0x26:0,0x27:0,8:0,0xe:0,0x20:0}

    def __init__(self,board,*,status=0x90,telemetry=0):
        if type(status) is not int or not 0<=status<256 or type(telemetry) is not int or not 0<=telemetry<1<<32:
            raise ValueError('Stabilizer status and telemetry must be explicit bounded inputs')
        self.board,self.status,self.telemetry=board,status,telemetry
        self.bytes=[]
        self.selector=None
        self.address=0
        self.raw_address=False
        self.registers={}
        self.boot_registers={}
        self.memory={}
        self.words=self.upload_bytes=self.upload_crc=0

    def contains(self,address,size):return False

    def _word(self,value):
        return int.from_bytes(bytes([*self.bytes,value]),'big')

    def _validate_word(self,word):
        if self.raw_address:return
        command,data=word>>24,word&0xffffff
        if command==0:
            if data or self.selector is None:
                raise UnsupportedDevice('Stabilizer read requires a selected register and zero dummy word')
            return
        bits=self.WRITE_BITS.get(command,self.SELECT_BITS.get(command))
        if bits is None or data>=1<<min(bits,24):
            raise UnsupportedDevice(f'Unmodeled stabilizer command/data {word:#010x}')
        if command in (3,0x21):
            bank=2 if command==3 else 0x20
            if self.selector!=bank:
                raise UnsupportedDevice('Stabilizer RAM write requires its address selector')
            if len(self.memory)>=65536 and (bank,self.address) not in self.memory:
                raise UnsupportedDevice('Stabilizer RAM exceeds its declared bound')

    def validate(self,value,*,receive):
        if type(value) is not int or not 0<=value<256 or type(receive) is not bool:
            raise UnsupportedDevice('Stabilizer requires byte serial frames')
        if not receive:
            if self.bytes:raise UnsupportedDevice('Stabilizer transport changed during a register word')
            return
        first=self.bytes[0] if self.bytes else value
        if 0xf0<=first<=0xf6:
            if len(self.bytes)==4 and value!=0xa0:
                raise UnsupportedDevice('Stabilizer configuration packet requires its A0 terminator')
            return
        if len(self.bytes)==3:self._validate_word(self._word(value))

    def _reply(self):
        if self.selector==8:return self.status
        if self.selector==0xe:return self.telemetry
        return self.memory.get((self.selector,self.address),0)

    def transfer(self,value,*,receive):
        self.validate(value,receive=receive)
        if not receive:
            self.upload_bytes+=1
            self.upload_crc=zlib.crc32(bytes([value]),self.upload_crc)
            return 0
        first=self.bytes[0] if self.bytes else value
        if 0xf0<=first<=0xf6:
            self.bytes.append(value)
            if len(self.bytes)==5:
                self.boot_registers[first]=int.from_bytes(bytes(self.bytes[1:4]),'little')
                self.bytes.clear()
            return 0
        response=(self._reply()>>(24-8*len(self.bytes)))&255 if first==0 and not self.raw_address else 0
        self.bytes.append(value)
        if len(self.bytes)!=4:return response
        word=int.from_bytes(bytes(self.bytes),'big')
        self.bytes.clear()
        self.words+=1
        if self.raw_address:
            self.address=word
            self.raw_address=False
            return response
        command,data=word>>24,word&0xffffff
        if command==0:
            if self.selector in (2,0x18,0x20):self.address+=1
        elif command in self.SELECT_BITS:
            self.selector,self.address=command,data
            self.raw_address=command==0x20
        else:
            self.registers[command]=data
            if command in (3,0x21):
                bank=2 if command==3 else 0x20
                self.memory[(bank,self.address)]=data
                self.address+=1
        return response

    def snapshot(self):
        return dict(name=type(self).__name__,status=self.status,telemetry=self.telemetry,
                    words=self.words,partial_bytes=list(self.bytes),selector=self.selector,
                    address=self.address,raw_address=self.raw_address,registers=dict(self.registers),boot_registers=dict(self.boot_registers),
                    memory_words=len(self.memory),upload_bytes=self.upload_bytes,upload_crc=self.upload_crc,
                    limits='Synthetic constant status/telemetry and zero reset register RAM; opaque uploads have no behavioral effects; optical mechanics and controller execution unmodeled')
