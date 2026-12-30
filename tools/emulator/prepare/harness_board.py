"""Isolated caller memory and native device graph on the common runtime."""
from __future__ import annotations

import json
import weakref

from fujimod.emulator import registers as regs
from fujimod._native.emulator import Board
from tools.emulator.prepare.exr2 import MemoryExtent, NativeNode, native_execution_graph


from fujimod.emulator.processor import Processor
from fujimod.emulator.harness_memory import MemoryLayout, MemoryRegion


class HarnessBoard:
    """Deferred graph assembly lets callers declare native nodes before running.

    Host writes made before assembly are replayed in order into the shared
    backing. The graph is fixed at the first CPU operation; no Python device
    adapter or retained engine is constructed.
    """
    def __init__(self, *, profile, quantum, cpu, devices=(), wires=None, scene=None, assets=None, irq_arbitration='unique'):
        if irq_arbitration not in ('unique','active-bitmap'):
            raise ValueError('Unknown isolated interrupt arbitration')
        self.irq_arbitration = irq_arbitration
        self.profile, self.quantum = profile, quantum
        self.ram = MemoryExtent(profile.ram_size)
        alias = profile.dram_alias
        sram, sram_size = profile.sram_address, profile.sram_size
        self.harness_memory = dict(
            aliases=[dict(address=alias, physical=0, size=profile.ram_size)],
            observed=[(0, profile.ram_size), (alias, alias+profile.ram_size),
                      (sram, sram+sram_size),
                      *((base, base+0x1000) for base in profile.vector_aliases),
                      (0xffff0000, 1 << 32)])
        self.memory_layout = MemoryLayout(
            dram=(0, profile.ram_size), aliases=((alias, 0, profile.ram_size),),
            regions=(MemoryRegion(sram, sram+sram_size, 'sram'),
                *(MemoryRegion(base, base+0x1000, 'vectors')
                  for base in profile.vector_aliases),
                MemoryRegion(0xffff0000, 1 << 32, 'tcm', core=0),
                MemoryRegion(0xffff0000, 0xffff1000, 'vectors', core=1),
                MemoryRegion(0xffff1000, 1 << 32, 'tcm', core=1)))
        self.rom = profile.rom_file.read_bytes()
        if profile.rom_size is not None and len(self.rom) != profile.rom_size:
            raise ValueError('Captured ROM length mismatch')
        self.devices = []
        self.native_storage_nodes = {}
        self.wires = dict(wires or {})
        self.scene = json.loads(json.dumps(scene or {}))
        self.assets = {name:bytes(data) for name,data in (assets or {}).items()}
        self._native = None
        self._closed = False
        self._writes = [(profile.rom_address, self.rom, 0)]
        # Preserve the loader's vectors and dispatch words as caller
        # reset state, even when the selected routine lives in another section.
        for section in profile.sections:
            if section['name'] == 'boot':
                self._writes.append((section['address'],profile.section_bytes(section),0))
        self.identity = [0x4003, 0x5003]
        self.selected_core = cpu
        self.cpus = [Processor(self, c) for c in range(2)]
        self.failure, self.executing_cpu = None, None
        self.event_log = []
        self.transactions = []
        self.transaction_limit = 4096
        for device in devices:
            self.attach(device)

    @property
    def native(self):
        if self._closed:
            raise RuntimeError('Native board is closed')
        if self._native is None:
            self._assemble()
        return self._native

    def state(self):
        from fujimod.emulator.board import BoardState
        return BoardState(json.loads(self.native.state()), self.native.complete_state())

    def complete_state_json(self):
        return json.loads(self.native.complete_state().json())

    def _assemble(self):
        def node(device):
            return dict(name=device.name, boot_entries=['rom', 'loader'],
                        windows=[dict(base=a, size=b-a) for a,b in device.windows],
                        dependencies=list(device.dependencies), model=device.model)
        bases = self.profile.interrupt_bases
        nodes = [node(NativeNode(f'irq{c}', dict(kind='exr2-interrupt-controller',
                    options=dict(arbitration=self.irq_arbitration), core=c, base=base,
                    routes='routing', software=[]), ((base,base+0x1000),)))
                 for c,base in enumerate(bases)]
        nodes.extend(node(device) for device in self.devices)
        windows = [(w['base'], w['base']+w['size']) for n in nodes for w in n['windows']]
        # Map the declared apertures in strict mode so an absent device records
        # its first refused bus access, rather than looking like anonymous RAM.
        graph = native_execution_graph(self.profile, windows, (1,1), discovery=True)
        graph['decoders'][0]['initial'] = 1
        rom_base = self.profile.rom_address
        for mapping in graph['mappings']:
            if mapping['address'] == 0:
                mapping.update(physical=0, permissions=7)
        for mapping in graph['dma_mappings']:
            if mapping['address'] == 0:
                mapping.update(physical=0, permissions=3)
        for c, processor in enumerate(graph['processors']):
            processor['released'] = c == self.selected_core
            processor['rprofile']['cp14_identity'] = self.identity[c]
        plan = dict(schema=1, boot_entry='loader', wires={'routing':'irq-routes', **self.wires}, nodes=nodes)
        self.device_graph = json.loads(json.dumps(plan))
        self.input_manifest = dict(scene=json.loads(json.dumps(self.scene)),
            assets={name:dict(bytes=len(data)) for name,data in self.assets.items()})
        self._native = Board(json.dumps(graph), json.dumps(plan),
                               json.dumps(self.scene), self.assets, {})
        for address, data, core in self._writes:
            # Physical ROM backing is initialized separately from its read-only
            # CPU view. Other preassembly writes declare caller RAM/TCM state.
            if address == rom_base and data == self.rom:
                self._native.physical_write(address, data)
            else:
                self._native.mem_write(core, address, data)
        self._writes.clear()
        selector=json.dumps(dict(cp=15, opc1=0, crn=1, crm=0, opc2=0, secure=0, wide=False))
        value=self._native.coprocessor(1,selector,None)
        self._native.coprocessor(1,selector,value | 0x2000)

    @property
    def instructions(self):
        return sum(self.native.instructions) if self._native is not None or self._closed else 0

    @property
    def virtual_ticks(self):
        return self.native.now if self._native is not None or self._closed else 0

    def attach(self, device):
        if not isinstance(device, NativeNode):
            raise TypeError(f'Isolated drivers require NativeNode constructor data; '
                            f'{type(device).__name__} is a retired Python device fixture')
        if self._native is not None or self._closed:
            raise ValueError('Declare native devices before the first CPU operation')
        if device.name in {'irq0','irq1'} or any(d.name == device.name for d in self.devices):
            raise ValueError('Duplicate native device name: '+device.name)
        if device.model.get('kind') == 'adapter':
            raise ValueError('Isolated stock drivers require native devices')
        self.devices.append(device)
        from tools.emulator.prepare.card import storage_nodes
        self.native_storage_nodes = storage_nodes((d.name, d.model) for d in self.devices)
        return device

    def _memory_key(self,address,core):
        size=len(self.ram)
        alias=self.profile.dram_alias
        vectors=list(self.profile.vector_aliases)
        if alias <= address < alias+size:
            return address-alias
        for vector in vectors:
            if vector <= address < vector+0x1000:
                return vectors[0]+address-vector
        if 0xffff0000 <= address < 1<<32:
            offset=address-0xffff0000
            if core==1 and offset < 0x1000:
                return vectors[0]+offset
            return 0x90000000+core*0x10000+offset
        return address

    def scanout_state(self):
        return json.loads(self.native.scanout_state('scanout'))

    def scanout(self, instance=0, *, pixels=True, diagnostics=False, png=False):
        from emulator.scanout import observe
        return observe(self.native,instance,pixels=pixels,diagnostics=diagnostics,png=png)

    def scanout_main(self, instance=0, *, pixels=True, diagnostics=False, png=False):
        from emulator.scanout import observe
        return observe(self.native,instance,pixels=pixels,diagnostics=diagnostics,png=png,main_video=True)

    def read_memory(self, address, size, cpu_id=0):
        if self._native is not None or self._closed:
            return self.native.mem_read(cpu_id, address, size)
        # Observational reads do not assemble or advance the graph.
        physical = self._memory_key(address,cpu_id)
        data = bytearray(size)
        for base, body, core in self._writes:
            base = self._memory_key(base,core)
            lo,hi = max(base,physical), min(base+len(body),physical+size)
            if lo < hi:
                data[lo-physical:hi-physical] = body[lo-base:hi-base]
        return bytes(data)

    def write_memory(self, address, data, cpu_id=0):
        if self._native is not None or self._closed:
            self.native.mem_write(cpu_id, address, bytes(data))
        else:
            self._writes.append((address, bytes(data), cpu_id))

    def _stop(self, cpu, core, message, **details):
        if self.failure is None:
            self.failure = dict(message=message, cpu=core, **{'pc':hex(cpu.reg_read(regs.PC)), **details})

    def state(self):
        return json.loads(self.native.state())

    def execution_boundary(self):
        from fujimod.emulator.processor import rprofile_boundary
        return rprofile_boundary(self)

    def close(self):
        if self._native is not None:
            self._native.close()
            # Driver callbacks can keep this wrapper alive until cyclic GC.
            # Drop the native owner here while still on its creating thread.
            self._closed = True
            self._native = None
