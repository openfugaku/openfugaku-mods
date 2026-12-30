"""Agate ROM reset graph with synthetic DRAM and modeled SD0.

The processor-family fixture stops before the flash bootstrap. It supplies
no NOR device, body controls, ROM call substitutions or OS-boot evidence.
"""
import hashlib
from fujimod.emulator.definition import Asset, Definition, Image
from tools import catalog_records, firmware_registry as registry

ROM_SHA256 = '781bd91b2fd60f659016f9070bc03dec5e0325064d649d00f8016f38ead9c1e6'


def definition(entry, files, *, high_speed=False):
    """Build the catalog-backed Agate ROM graph over a writable FAT32 card."""
    soc = catalog_records.processor(catalog_records.processor_directory('xpp') / 'soc.json')
    blocks = {row['id']: row for row in soc['blocks']}

    def block(name):
        return blocks[name]
    # Processor-family diagnostic: synthetic 512 MiB DRAM, no body controls.
    cores, ram = len(soc['processors']), 0x20000000
    rom = registry.boot_rom_path(entry).read_bytes()
    # Code plus the ROM's level-one translation table. The upper supplied
    # window contains mutable controller/SRAM state and is not installed.
    if hashlib.sha256(rom).hexdigest() != ROM_SHA256:
        raise ValueError('Agate ROM differs from the checked XPP capture')
    assets = {'rom': rom[:0x8000]}
    card_assets = {name: 'sd'+str(i) for i,name in enumerate(files)}
    assets.update({card_assets[name]: data for name,data in files.items()})
    maps, peripheral = [], []
    low = []
    for core in range(cores):
        def mapping(address, physical, size, permissions=7):
            return dict(core=core, address=address, physical=physical, size=size, permissions=permissions)
        low.append(mapping(0, 0xfff00000, 0x8000, 5))
        maps.extend([low[-1], mapping(0x8000, 0x8000, ram-0x8000),
                     mapping(0x40000000, 0, ram), mapping(0xfff00000, 0xfff00000, 0x8000, 5),
                     mapping(0xfff0d000, 0xfff0d000, 0x1000)])
        for address, size in [(0xff000000,0x1000), (0xfff0a000,0x1000), (0xfff0e000,0x1000),
                              (0xfff10000,0x1000), (0xffff1000,0x1000), (0xffff2000,0x1000),
                              (0xfff92000,0x1000), (0xfff94000,0x1000), (0xfff0c000,0x1000), (0xfff0b000,0x1000),
                              (0xfff14000,0x1000), (0xfff18000,0x1000), (0xfff1a000,0x1000),
                              *((base,0x1000) for base in range(0xff242000,0xff249000,0x1000)),
                              *((base,0x1000) for base in (0xff142000,0xff143000,0xff147000,0xff148000))]:
            peripheral.append(dict(core=core,address=address,physical=address,size=size))
    dma = [dict(address=0,physical=0xfff00000,size=0x8000,permissions=1),
           dict(address=0x8000,physical=0x8000,size=ram-0x8000,permissions=3),
           dict(address=0x40000000,physical=0,size=ram,permissions=3),
           dict(address=0xfff00000,physical=0xfff00000,size=0x8000,permissions=1),
           dict(address=0xfff0d000,physical=0xfff0d000,size=0x1000,permissions=3)]
    choice = dict(processors=[dict(m,physical=0,permissions=7) for m in low],
                  dma=[dict(address=0,physical=0,size=0x8000,permissions=3)])
    graph = dict(processors=[dict(model=p['model'],released=True,mprofile=None,rprofile=None,
        registers=[['Pc',0xfff00000],['Pstate',0xd3]]) for p in soc['processors']],
        ram=[dict(base=0,size=ram),dict(base=0xfff00000,size=0x8000),dict(base=0xfff0d000,size=0x1000)],
        mappings=maps,dma_mappings=dma,peripherals=peripheral,instructions_per_tick=[1,1],
        decoders=[dict(initial=0,choices=[dict(processors=low,dma=dma[:1]),choice])])
    serial_bases = [block(f'serial{port}')['base'] for port in range(7)]
    gic = block('gic-distributor')
    timer = block('interval-timer')
    sd0 = block('sd0')
    peripheral.extend(dict(core=core,address=base,physical=base,size=0x1000)
                      for core in range(cores) for base in serial_bases)
    devices = dict(kind='xpp',cpus=[dict(mpidr=0x80000000|core,
        configuration_base=soc['processors'][core]['aprofile']['configuration_base'],cycles_per_tick=64)
        for core in range(cores)],gic=dict(distributor=gic['base'],
            cpu_interface=block('gic-cpu-interface')['base'],lines=gic['device']['lines']),nodes=[
        dict(name='boot',model=dict(kind='boot',keys=['sd-strap'],options=dict(
            selector_base=0xfff0a000,clock_base=0xfff10000,ddr_base=0xfff0e000,
            remap_base=0xff000000,bus_bases=list(range(0xff242000,0xff249000,0x1000)),
            memory_port_bases=[0xff142000,0xff143000,0xff147000,0xff148000],decoder=0,normal_selector=0x18,card_selector=0,settle_ticks=2,refresh_level=0))),
        *(dict(name=f'serial{port}',model=dict(kind='serial-configuration',base=base))
          for port,base in enumerate(serial_bases)),
        dict(name='timers',model=dict(kind='timer',base=timer['base'],
            routes=[(int(r['output'].removeprefix('channel')), r['line']) for r in timer['interrupts']])),
        dict(name='gpio',model=dict(kind='gpio',base=block('gpio')['base'],options=dict(input_levels=[0]*16))),
        dict(name='clocks',model=dict(kind='clock-control',options=dict(base=0xfff0b000,lock_ticks=2))),
        dict(name='sd0',model=dict(kind='sd',options=dict(base=sd0['base'],
            register_offset=sd0['device']['register_offset'],
            update_offset=sd0['device']['update_offset'],
            transfer_ticks=16,clock_ticks=2,reset_ticks=2,rca=1,ram_bytes=ram,
            high_speed=high_speed),irq=None,
            format=dict(sectors=0x800000,max_dirty_sectors=524288,partition_start=2048,
                sectors_per_cluster=64,label='RECOVERY',read_only_files=[]),
            files=card_assets))])
    return Definition(graph,devices,tuple(Asset(name, len(data)) for name, data in assets.items()),
                      images=(Image('rom',0xfff00000),)),assets
