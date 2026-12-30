"""Select registered firmware batches by exported corpus and newest body version."""
from tools import firmware_registry as registry


def available_exr2():
    for fid, entry in sorted(registry.entries().items()):
        if (entry['generation'].get('processor') == 'EXR Processor II'
                and entry['paths'].get('corpus')
                and (registry.path(entry, 'corpus') / 'functions.tsv').exists()):
            yield fid


def indexed_exr2(index):
    """The exported EXR II firmwares the family index also holds. An export can
    exist before the index is rebuilt with it, and the index answers nothing
    about a firmware it lacks."""
    held = index.stats()['firmwares']
    return [fid for fid in available_exr2() if fid in held]


def latest_exr2():
    """Newest supplied, exported update for each physical EXR II body."""
    bodies = {}
    for fid in available_exr2():
        entry = registry.load(fid)
        model = entry['model_slug']
        version = lambda item: tuple(int(v) for v in item['version'].split('.'))
        if model not in bodies or version(entry) > version(bodies[model]):
            bodies[model] = entry
    return sorted(entry['id'] for entry in bodies.values())
