"""Select native storage nodes from declared construction inputs.

This is host preparation only. The controller receives no Python callbacks;
all registers, command deadlines, DMA and interrupts execute in Rust.
"""


BLANK_SDHC_PROFILE = 'declared-blank-sdhc-default-speed-unmeasured'
SD_CARD_PROFILES = (BLANK_SDHC_PROFILE,)
WIFI_SDIO_PROTOCOLS = {
    'declared-wifi-sdio-one-function-enumeration-unmeasured': 'enumeration',
    'declared-wifi-sdio-rom-firmware-bootstrap-unmeasured': 'rom_download',
    'mt5931-no-peers': 'mt5931',
}


def card_slot(controls, contacts, *, sectors, present, geometry, files, max_dirty_sectors):
    """The virtual card and its slot contacts, with the insertion input driven."""
    from emulator.boards.profile import number
    port, pin, active = contacts['detect']
    controls.set_gpio_input_pin(port, pin, active if present else 1-active,
                               source='Explicit virtual SD card insertion input')
    protect = contacts['write_protect']
    protected = controls.gpio_input_pin(*protect[:2]) == protect[2]
    budget = min(1 << 21, 65536 + sum((len(data)+511)//512 for _,data in files) + 16384)
    if max_dirty_sectors is not None:
        budget = max_dirty_sectors
    card = dict(kind='blank', options=dict(sectors=sectors, max_dirty_sectors=budget))
    if geometry is not None:
        card = dict(kind='formatted', options=dict(sectors=sectors, max_dirty_sectors=budget,
            label=geometry['label'], partition_start=number(geometry['partition_start']),
            sectors_per_cluster=number(geometry['sectors_per_cluster'])), files='sd_files')
    return dict(card=card, pins=dict(gpio='serial_gpio',
            detect=dict(port=port,pin=pin),present_high=bool(active),
            protect=dict(port=protect[0],pin=protect[1]),protected_high=bool(protect[2])),
        present=present, protected=protected)


def card_node(slot, *, transfer_ticks, ram_bytes, initialization_fault=None, latency=None):
    from tools.emulator.prepare.exr2 import NativeNode
    options = dict(base=0xfff50000,protocol='sdhc',
                   transfer_ticks=transfer_ticks, clock_ticks=2, rca=0x1234, ram_bytes=ram_bytes)
    if latency is not None:
        options['latency'] = dict(latency)
    if initialization_fault is not None:
        options['initialization_fault'] = initialization_fault
    return NativeNode('sd0', dict(kind='sd-host', options=options, clock_gate='clocks',
        **slot, irq={'Core': {'core':0,'line':78}}),
        ((0xfff50000,0xfff50040),(0xfff50100,0xfff50108)))


def card_bridge(construction):
    """The SATA host node of a body's construction, when it declares a card bridge."""
    if construction is None:
        return None
    node = next((node for node in construction['nodes']
                 if node['model']['kind'] == 'sata-host'), None)
    if node is None or 'card_bridge' not in (node['model'].get('hardware') or {}):
        return None
    return node


def sata_node(construction, slot=None):
    """The body's SATA host; a declared card bridge holds the virtual card slot."""
    from tools.emulator.prepare.exr2 import NativeNode
    node = next(node for node in construction['nodes'] if node['model']['kind'] == 'sata-host')
    windows = tuple((window['base'], window['base'] + window['size']) for window in node['windows'])
    model = node['model']
    if 'card_bridge' not in (model.get('hardware') or {}):
        if slot is not None:
            raise ValueError('A SATA host without a card bridge has no card slot')
        return NativeNode('satahost', dict(kind='sata-host', options={}), windows)
    irq = model['irq']
    model = dict(kind='sata-host', options=dict(card_bridge=dict(model['hardware']['card_bridge'])),
                 irq=dict(core=irq['core'], line=irq['line']))
    dependencies = ()
    if slot is not None:
        model.update(slot)
        dependencies = ('serial_gpio',)
    return NativeNode('satahost', model, windows, dependencies)


def sdio_node(profile, *, transfer_ticks, ram_bytes, firmware_bytes=None,
              access_point=None, capability_reply=None):
    from tools.emulator.prepare.exr2 import NativeNode
    protocol = WIFI_SDIO_PROTOCOLS[profile]
    if access_point is not None and protocol != 'mt5931':
        raise ValueError('Access point requires the MT5931 endpoint')
    if protocol == 'enumeration':
        firmware_bytes = 0
    elif type(firmware_bytes) is not int or firmware_bytes <= 0:
        raise ValueError(f'{profile} requires a positive declared SDIO firmware size')
    return NativeNode('sdio', dict(kind='sdio-host', options=dict(transfer_ticks=transfer_ticks,
        clock_ticks=2, rca=0x1234, ram_bytes=ram_bytes), module=dict(protocol=protocol,
        firmware_bytes=firmware_bytes,
        mt5931=dict(mac_address=[2,0,0,0,0,1], access_point=access_point,
                    capability_reply=capability_reply) if protocol=='mt5931' else None),
        irq={'Core':{'core':0,'line':79}}), ((0xfff51000,0xfff51040),(0xfff51100,0xfff51108)))


def subtract(ranges, excluded):
    pieces = list(ranges)
    for begin, end in excluded:
        pieces = [(a, b) for x, y in pieces
                  for a, b in ((x, min(y, begin)), (max(x, end), y)) if a < b]
    return pieces
