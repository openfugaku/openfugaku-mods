"""Prepare the mapped units read by the complete QFn-menu ROM scan."""

from decomp.tools.mod_ninja_assets import GeneratorPlan
from tools import firmware_registry as registry


def plan(target, _selection):
    entry = registry.load(target['firmware'])
    registration = entry['_dir'] / 'firmware.json'
    manifests = []
    sections = []
    for unit in registry.unit_names(entry):
        mapped = registry.mapped_manifest(entry, unit)
        manifest = registry.unit_path(entry, 'mapped', unit) / 'manifest.json'
        if manifest.is_file():
            manifests.append(manifest)
        sections.extend(registry.ROOT / section['file']
                        for section in mapped['sections'] + mapped.get('unresolved_segments', []))
    return GeneratorPlan(
        ('fn_panel_queries.c', 'fn_panel_query_proofs.json'),
        tuple(dict.fromkeys((registration, *manifests, *sections))),
        configuration_inputs=(registration, *manifests),
    )
