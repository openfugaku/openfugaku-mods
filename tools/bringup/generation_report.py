"""Retain per-firmware generation outcomes for downstream catalog consumers."""
import json
import re
import tempfile
import time
from pathlib import Path
from tools import catalog_records
from tools.queue_lock import flock, LOCK_EX, LOCK_NB

ROOT = Path(__file__).resolve().parents[2]
REPORT = catalog_records.catalog_document('generation.generated.json')
DETAILS = ROOT / '.tools/fact-generation/results.json'
SCHEMA = 'https://fujimod.com/schemas/generation.generated.schema.json'


def public_reason(reason):
    """Keep the failure, excluding host paths, unpublished input locations and
    how inputs are stored: a missing firmware input reads as unavailable."""
    if str(reason).startswith('RegistryError:'):
        return 'firmware image not available'
    reason = str(reason).replace(str(ROOT), '<input>')
    return re.sub(r"(?:<input>/|/Users/|/tmp/|\.tools/|tools/|firmware/|decomp/|research/)[^\s'\";,)]+",
                  '<input>', reason)


def write_json(path, value):
    text = json.dumps(value, indent=2, ensure_ascii=False, default=str) + '\n'
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(mode='w', dir=path.parent, delete=False) as stream:
        stream.write(text)
        temporary = Path(stream.name)
    temporary.replace(path)


def record(entry, table, errors, *, report=None, details=None):
    report, details = Path(report or REPORT), Path(details or DETAILS)
    details.parent.mkdir(parents=True, exist_ok=True)
    with details.with_suffix('.lock').open('a+b') as lock:
        while True:
            try:
                flock(lock, LOCK_EX | LOCK_NB)
                break
            except BlockingIOError:
                time.sleep(0.05)
        raw = json.loads(details.read_text()) if details.exists() else {}
        raw.setdefault(entry['id'], {})[table] = errors
        write_json(details, raw)
        document = (json.loads(report.read_text()) if report.exists() else
                    {'$schema': SCHEMA, 'schema': 1, 'firmwares': []})
        rows = {row['firmware_id']: row for row in document['firmwares']}
        row = rows.setdefault(entry['id'], dict(firmware_id=entry['id'], product=entry['model'],
                                               version=entry['version'], internal_version=None, tables={}))
        facts_path = entry['_dir'] / 'facts.json'
        if facts_path.exists():
            facts = json.loads(facts_path.read_text())
            row['internal_version'] = facts.get('facts', {}).get('internal_version', {}).get('value')
        if not row['internal_version']:
            versions = catalog_records.catalog_document('firmware-versions.generated.json')
            if versions.exists():
                source = entry.get('source', {})
                digest = source.get('original', source).get('sha256')
                release = next((item for item in json.loads(versions.read_text())['releases']
                                if item['firmware_id'] == entry['id'] and item['update_sha256'] == digest), None)
                if release:
                    row['internal_version'] = release['internal_version']
        row['tables'][table] = dict(status='unavailable' if errors else 'available', errors=[
            dict(locator=error['locator'], reason=public_reason(error['reason'])) for error in errors])
        row['tables'] = dict(sorted(row['tables'].items()))
        document['firmwares'] = [rows[key] for key in sorted(rows)]
        write_json(report, document)


def failure(locator, error):
    return dict(locator=locator, reason=f'{type(error).__name__}: {error}')


def verify(entry, table, errors, *, report=None):
    """A check must detect a missing/stale diagnostic as well as a missing value."""
    path = Path(report or REPORT)
    if not path.is_file():
        return False
    row = next((row for row in json.loads(path.read_text())['firmwares']
                if row['firmware_id'] == entry['id']), None)
    expected = dict(status='unavailable' if errors else 'available', errors=[
        dict(locator=error['locator'], reason=public_reason(error['reason'])) for error in errors])
    return row is not None and row['tables'].get(table) == expected
