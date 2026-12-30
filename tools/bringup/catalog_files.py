"""FujiMod catalog paths, body identities and generated document publishing.

Generators import this module instead of the stage graph or the bulk catalog, so
their input closure stays the code that computes their own document.
"""
from functools import cache
import json
import sys

from tools import catalog_records, firmware_registry as registry

ROOT = registry.ROOT
CATALOG = catalog_records.CATALOG


def unavailable_input(error):
    """Whether a locator failure means this host could not produce the firmware's inputs (its
    unpacked image, corpus or FujiMod's native extension) and so says nothing about the firmware."""
    return isinstance(error, (registry.RegistryError, ImportError, OSError))


def skip_unavailable(fid, table, error, document, unavailable):
    """Whether a writer skips this firmware because `error` is an unavailable input.

    A skipped firmware gets no verdict: no output, no report row and no `verify`. When its
    `document` is published, its id joins `unavailable`, and `refuse_unavailable` then stops the
    run before anything is written, removed or recorded."""
    if not unavailable_input(error):
        return False
    if document.is_file():
        unavailable.append(fid)
    reason = (str(error).splitlines() or [type(error).__name__])[0]
    print(f'{fid}: {table}: inputs unavailable: {reason}', file=sys.stderr, flush=True)
    return True


def refuse_unavailable(unavailable, error_type):
    """Raise `error_type` when a firmware with a published document had unavailable inputs."""
    if unavailable:
        raise error_type('inputs unavailable on this host for ' + ', '.join(unavailable)
                         + '; their published documents are kept and nothing was written, removed or recorded')


@cache
def body_identities():
    return json.loads((ROOT / 'firmware/body-identities.json').read_text())['bodies']


def body_id(entry):
    """The catalog body ID: the published firmware record's, else the body-identities map's."""
    published = catalog_directory(entry)
    if published is not None:
        return json.loads((published / 'firmware.json').read_text())['body_id']
    slug = entry.get('model_slug') or entry['_dir'].parent.name
    return body_identities().get(slug, slug.replace('-', ''))


@cache
def _published():
    return {fid: directory for fid, (directory, _) in catalog_records.firmware_records().items()}


def catalog_directory(entry):
    return _published().get(entry['id'])


def catalog_path(entry):
    """The firmware's catalog directory, published or not (generators may write before it is)."""
    return (catalog_directory(entry)
            or catalog_records.firmware_tree() / body_id(entry) / entry.get('version', ''))


def catalog_firmwares():
    """(catalog firmware document, registry entry, directory) for registered updates."""
    by_sha = {}
    for identifier, entry in registry.entries().items():
        if entry['_dir'].is_relative_to(registry.FIRMWARE):
            by_sha.setdefault(entry['source']['sha256'], []).append(identifier)
    for directory, firmware in catalog_records.firmware_records().values():
        update = firmware.get('update')
        if not update or firmware['id'] not in by_sha.get(update['sha256'], []):
            continue
        yield firmware, registry.load(firmware['id']), directory


def render(value):
    return json.dumps(value, indent=2, ensure_ascii=False) + '\n'
