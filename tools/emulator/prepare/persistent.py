"""Private persistent-input selection, locations and consumed native facts."""
from copy import deepcopy

from emulator.boards.profile import number, thaw
from .inputs import Inputs
from tools import catalog_records


def selection(options):
    storage = options.get('storage_profile', 'settings')
    settings, journals = options.get('settings'), options.get('user_journals')
    if storage not in ('erased', 'settings', 'profile', 'factory', 'captured', 'browser'):
        raise ValueError('Unknown persistent storage input')
    if storage in ('settings', 'profile', 'factory') and (settings == 'owner' or journals):
        raise ValueError('Requested settings start from stock defaults, without captured journals')
    if journals not in (None, 'restored'):
        raise ValueError('Native NAND requires a declared restored journal input')
    if settings == 'owner':
        if storage == 'erased':
            raise ValueError('Owner settings require declared captured inputs')
        return storage + '_owner'
    return storage + ('_restored' if journals else '')


def definition(catalog):
    """Project only fields consumed by the native persistent-input schema."""
    def pick(value, fields):
        return {key: deepcopy(value[key]) for key in fields}
    def packet(value):
        if value is None:
            return None
        if value['kind'] == 'bytes':
            return pick(value, ('kind', 'bytes'))
        if value['kind'] == 'window':
            return pick(value, ('kind', 'asset', 'offset', 'bytes'))
        raise ValueError('Unknown persistent packet kind')
    sets = {}
    for name, spec in catalog['sets'].items():
        placements = [dict(pick(row, ('asset', 'source_offset', 'bytes', 'physical_offset')),
                           managed_index=row.get('managed_index')) for row in spec['placements']]
        append = spec.get('append')
        if append is not None:
            append = pick(append, ('record_asset', 'payload_asset', 'payload_offset', 'payload_bytes',
                                  'record_payload_offset', 'parity_offset', 'checksum_offset',
                                  'physical_offset'))
        sets[name] = dict(placements=placements, append=append, mcu_packet=packet(spec.get('mcu_packet')))
    assets = {}
    for name, asset in catalog['assets'].items():
        assets[name] = dict(pick(asset, ('bytes', 'sha256', 'normalized_sha256')),
                            patches=[pick(patch, ('offset', 'bytes')) for patch in asset['patches']])
    return dict(sets=sets, assets=assets)


def load_assets(profile, catalog, selected):
    spec = catalog['sets'][selected]
    names = {placement['asset'] for placement in spec['placements']}
    if spec['append']:
        names.update(spec['append'][key] for key in ('record_asset', 'payload_asset'))
    packet = spec['mcu_packet']
    if packet and packet['kind'] == 'window':
        names.add(packet['asset'])
    inputs = Inputs(profile.root, max_asset_bytes=128 << 20)
    for name in sorted(names):
        inputs.window(name, catalog['assets'][name])
    return inputs.load()


CATALOG = catalog_records.CATALOG


def reference_camera(firmware_id):
    """The compressed bank sections of the firmware's body's reference camera,
    by section name; none when the body has no reference camera or the
    firmware's settings layout declares no bank sections (XQ2 1.01 shares the
    XQ body, but its loader sections are not located yet)."""
    import json
    found = [(json.loads(path.read_text())['body_id'], path.parent / 'settings.generated.json')
             for path in CATALOG.glob('firmware/*/*/firmware.json')
             if json.loads(path.read_text())['id'] == firmware_id]
    if len(found) != 1:
        raise ValueError(f'No catalog firmware {firmware_id}')
    body, layout = found[0]
    if not layout.is_file() or not json.loads(layout.read_text())['sections']:
        return {}
    directory = CATALOG / 'bodies' / body / 'cameras' / 'reference'
    return {path.name[len('nand-'):-len('.bin.zst')]: path.read_bytes()
            for path in sorted(directory.glob('nand-*.bin.zst'))}


def prepare(board, scene, assets):
    profile = board.profile
    selected = selection(board._factory_options)
    assets['nand_base'] = profile.flash_storage
    catalog = profile.firmware.get('persistent_inputs')
    if selected in ('erased', 'settings', 'profile', 'factory'):
        source = number(profile.board['inputs']['gpio'].get('boot_source', 1))
        small = source & 7 == 0
        options = dict(bytes=0x8000000, page_bytes=512 if small else 2048,
                       pages_per_block=32 if small else 64, spare_bytes=512)
        if selected in ('settings', 'profile', 'factory'):
            # `profile` writes only the user profile records; the bank stays erased.
            # `factory` is a new camera: the calibrated bank and no profile records.
            from emulator.boards.browser_media import _layout
            requested = dict(board._factory_options.get('camera_settings') or {})
            nand = dict(kind='settings' if selected == 'factory' else selected, options=options,
                        base='nand_base', layout=_layout(profile.firmware_id), requested=requested)
            if selected in ('settings', 'factory'):
                camera = reference_camera(profile.firmware_id)
                if selected == 'factory':
                    nand['factory_fresh'] = True
                for name, data in camera.items():
                    assets['camera_' + name] = data
                nand['camera'] = {name: 'camera_' + name for name in camera}
            scene['nands'] = dict(nand=nand)
        else:
            scene['nands'] = dict(nand=dict(kind='raw', options=options, base='nand_base',
                                            overlays=[], spare=[]))
    else:
        if catalog is None:
            raise ValueError('Firmware has no declared persistent input catalog')
        catalog = thaw(catalog)
        loaded = load_assets(profile, catalog, selected)
        references = {}
        for name, payload in loaded.items():
            key = 'nand_' + name
            assets[key] = payload
            references[name] = key
        geometry = {key: catalog['geometry'][key]
                    for key in ('bytes', 'page_bytes', 'pages_per_block', 'spare_bytes')}
        scene['nands'] = dict(nand=dict(kind='catalog', options=geometry,
            definition=definition(catalog), set=selected, base='nand_base', assets=references))
    board.storage_profile = dict(profile=selected)
