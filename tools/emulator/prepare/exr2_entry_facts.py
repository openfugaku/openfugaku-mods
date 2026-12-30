"""EXR II boot entry labels and loader validation from located update facts.

The loader, kernel and application entries come from the firmware's own
``update-load-map.json`` and the SoC's declared NAND boot layout.  Keeping
them here means the catalog does not repeat addresses that already have a
located source.
"""
import json

from tools import catalog_records, firmware_registry as registry
from tools import stock_facts


def record(firmware, *, root=None):
    """The generated boot-ROM record for a firmware's checked ROM hash."""
    content = (firmware.get('boot_rom') or {}).get('content') or firmware.get('rom') or {}
    sha = content['sha256']
    path = catalog_records.catalog_root(root) / 'boot-roms' / (sha + '.generated.json')
    value = json.loads(path.read_text())
    if value.get('sha256') != sha or value.get('id') != 'boot-rom-' + sha:
        raise ValueError('Boot ROM record identity differs from the firmware ROM')
    return value


def derive(entry, rom):
    """Return entry labels and loader validation for one EXR II firmware."""
    path = stock_facts.firmware_file(entry, 'update-load-map.json')
    document = json.loads(path.read_text())
    if (document.get('format_version') != 2 or document.get('firmware_id') != entry['id']
            or document.get('firmware_sha256') != entry['source']['sha256']):
        raise ValueError('Update load map does not identify this registered firmware')
    load_map = document['facts']['load_map']['value']
    bias = load_map['flash_dat_bias']
    layout = next((row for row in (rom.get('nand_layouts') or {}).values()
                   if any(image.get('name') == 'boot'
                          and image.get('offset', -1) + bias == load_map['loader_dat']
                          for image in row.get('images', []))), None)
    if layout is None:
        raise ValueError('No NAND boot layout matches the update load map loader')
    labels = {int(address, 16): label for address, label in layout['entry_labels'].items()}
    handoff = (document['facts'].get('handoff') or {}).get('value') or {}
    manifest = registry.mapped_manifest(entry)['sections']
    sections = {section['address']: section['name'] for section in manifest}
    for name, label in (('kernel0', 'primary kernel'), ('kernel1', 'secondary kernel')):
        section = next((row for row in manifest if row['name'] == name), None)
        if section is not None:
            labels[section['address'] + 0x20] = label
    for kernel, label in zip(handoff.get('kernels') or (), ('primary kernel', 'secondary kernel')):
        labels[kernel['entry']] = label
    streams = []
    application_entries = handoff.get('application_entries') or []
    for unit in load_map['units']:
        if unit.get('role') != 'resident' or unit.get('source', {}).get('compression') != 'method4':
            continue
        name = sections.get(unit['address'])
        if name is None:
            raise ValueError(f"Load map unit {unit['id']} has no mapped section name")
        if len(streams) >= len(application_entries) or unit.get('entry') != application_entries[len(streams)]:
            raise ValueError(f"Load map unit {unit['id']} entry differs from the handoff fact")
        streams.append(name)
    if not streams or len(application_entries) != len(streams):
        raise ValueError('No method-4 resident stream entry in the update load map')
    application = application_entries[0]
    if application in labels:
        raise ValueError('Application entry repeats a declared loader or kernel entry')
    labels[application] = 'application entry'
    return dict(flash_dat_bias=bias,
                entry_labels={hex(address): label for address, label in labels.items()},
                loader_validation=dict(entry=application, sections=streams))
