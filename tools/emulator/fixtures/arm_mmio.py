"""Recorded Arm32 load/store callers for explicit isolated register inputs."""
import struct
from tools.emulator.prepare.harness import FirmwareHarness


class ArmMmioCaller:
    def __init__(self, *, devices, scene=None, assets=None, profile,
                 sections, ram_fixture=(), quantum=1):
        self.code = profile.ram_size - 0x400000
        payload = struct.pack('<12I',
            0xe5801000,0xe12fff1e,0xe5900000,0xe12fff1e,
            0xe1c010b0,0xe12fff1e,0xe1d000b0,0xe12fff1e,
            0xe5c01000,0xe12fff1e,0xe5d00000,0xe12fff1e)
        self.h = FirmwareHarness(profile=profile, devices=devices, scene=scene, assets=assets,
            sections=sections, ram_fixture=ram_fixture, quantum=quantum,
            payloads=((self.code,payload),), fetch_guard=True)

    @classmethod
    def from_harness(cls, harness):
        caller=cls.__new__(cls)
        caller.h=harness
        caller.code=harness.memory.dram[1]-0x400000
        payload=struct.pack('<12I',0xe5801000,0xe12fff1e,0xe5900000,0xe12fff1e,
            0xe1c010b0,0xe12fff1e,0xe1d000b0,0xe12fff1e,
            0xe5c01000,0xe12fff1e,0xe5d00000,0xe12fff1e)
        harness._declare_payloads(((caller.code,payload),))
        return caller

    def call(self, address, args=(), **options):
        result = self.h.call(address,args,**options)
        assert result['returned'] and result['failure'] is None, result
        assert result['runtime']=='shared'
        return result

    def put(self, address, value, size=4):
        return self.call(self.code+{4:0,2:16,1:32}[size],(address,value))

    def get(self, address, size=4):
        return self.call(self.code+{4:8,2:24,1:40}[size],(address,))['return_value']

    def state(self, kind):
        return next(d['state'] for d in self.h.board.state()['bus']['devices'] if d['kind']==kind)

    def close(self):
        self.h.board.close()
