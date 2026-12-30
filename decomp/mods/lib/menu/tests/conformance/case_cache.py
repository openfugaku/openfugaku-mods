"""Content-keyed case receipts and verified prefix evidence dependencies."""
from __future__ import annotations
from hashlib import sha256
import json
import re
import os
import fcntl
from pathlib import Path
import shutil
import tempfile

SCHEMA = 1


def content_key(inputs):
    return sha256(json.dumps({'schema': SCHEMA, 'inputs': inputs},
                            sort_keys=True, separators=(',', ':')).encode()).hexdigest()


def file_hash(path):
    with Path(path).open('rb') as stream:
        import hashlib
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def image_inputs(build):
    """Executable placement + bytes; unrelated Git commits are not inputs."""
    build=Path(build)
    manifest=json.loads((build/'manifest.json').read_text())
    # These fields are consumed by placement/early-init and the Walker.
    # Descriptions, source comments, build clocks and link logs cannot
    # change an execution with the same executable and placement.
    effective={k:manifest[k] for k in ('target','firmware_sha256','mode',
               'regions','words','inits','runtime','symbols','live_safe') if k in manifest}
    regions={r['file']:file_hash(build/r['file']) for r in manifest['regions']}
    return {'manifest':effective,'regions':regions}


def relocate(value, old, new):
    if isinstance(value, str):
        for prefix in (str(old), str(Path(old).resolve())):
            if value == prefix or value.startswith(prefix + os.sep):
                return str(new) + value[len(prefix):]
        return value
    if isinstance(value, list):
        return [relocate(v, old, new) for v in value]
    if isinstance(value, dict):
        return {k: relocate(v, old, new) for k, v in value.items()}
    return value


def copy_prefix_evidence(source,destination):
    """Reference intact prefix proofs; never duplicate their large histories."""
    source=Path(source).resolve();destination=Path(destination)
    destination.mkdir(parents=True,exist_ok=True)
    entry=source.parent/'entry.json'
    hashes=json.loads(entry.read_text())['artifacts'] if entry.exists() else {
        str(p.relative_to(source)):file_hash(p) for p in source.rglob('*') if p.is_file()}
    (destination/'prefix-reference.json').write_text(json.dumps(
        {'source':str(source),'artifacts':hashes},sort_keys=True,indent=2)+'\n')
    for path in source.glob('*-checkpoint-scene.json'):
        shutil.copy2(path,destination/path.name)


def relocate_json_file(path,old,new):
    """Relocate path-valued JSON strings without rebuilding receipt graphs."""
    text=Path(path).read_text()
    prefixes=sorted({str(old),str(Path(old).resolve())},key=len,reverse=True)
    for prefix in prefixes:
        encoded=json.dumps(prefix)[1:-1]
        pattern=re.compile('"'+re.escape(encoded)+'(?:[^"\\\\]|\\\\.)*"')
        def replace(match):
            cursor=match.end()
            while cursor<len(text) and text[cursor].isspace():cursor+=1
            if cursor<len(text) and text[cursor]==':':return match.group()  # object key
            value=json.loads(match.group())
            return json.dumps(relocate(value,old,new))
        text=pattern.sub(replace,text)
    Path(path).write_text(text)


class CaseCache:
    def __init__(self, root):
        self.root = Path(root)
        self.root.mkdir(parents=True, exist_ok=True)

    def load(self, inputs):
        key = content_key(inputs)
        folder = self.root / key
        try:
            data = json.loads((folder / 'entry.json').read_text())
            seal = data.pop('sha256')
            if seal != content_key(data):
                return None
            if data['schema'] != SCHEMA or data['inputs'] != inputs:
                return None
            for name, expected in data['artifacts'].items():
                relative = Path(name)
                if relative.is_absolute() or '..' in relative.parts:
                    return None
                path = folder / 'artifacts' / relative
                if path.is_symlink() or file_hash(path) != expected:
                    return None
            if not data['artifacts']:
                return None
            for path in folder.joinpath('artifacts').rglob('prefix-reference.json'):
                reference=json.loads(path.read_text());source=Path(reference['source'])
                for name,expected in reference['artifacts'].items():
                    relative=Path(name)
                    if relative.is_absolute() or '..' in relative.parts:return None
                    evidence=source/relative
                    if evidence.is_symlink() or file_hash(evidence)!=expected:return None
            return dict(data['result'], cache_key=key, cache_hit=True,
                        cache_artifacts=str(folder / 'artifacts'))
        except (OSError, ValueError, KeyError, TypeError):
            return None

    def load_passed(self,inputs):
        hit=self.load(inputs)
        return hit if hit and hit.get('passed') is True else None

    def save(self, inputs, source, result):
        """Publish only a completed case, preserving its original source receipt."""
        source = Path(source)
        key = content_key(inputs)
        target = self.root / key
        with tempfile.TemporaryDirectory(prefix=key + '-', dir=self.root) as temporary:
            staging = Path(temporary)
            artifacts = staging / 'artifacts'
            shutil.copytree(source, artifacts)
            for path in artifacts.rglob('*.json'):
                # JSONL streams are copied verbatim; they do not name case artifacts.
                relocate_json_file(path,source,target/'artifacts')
            hashes = {}
            for path in sorted(artifacts.rglob('*')):
                if path.is_symlink():
                    raise ValueError('Case cache artifacts must be ordinary files')
                if path.is_file():
                    hashes[str(path.relative_to(artifacts))] = file_hash(path)
            if not hashes:
                raise ValueError('Cannot cache a case without its evidence')
            entry = dict(schema=SCHEMA, inputs=inputs, artifacts=hashes,
                         result=relocate(result, source, target / 'artifacts'))
            entry['sha256'] = content_key(entry)
            (staging / 'entry.json').write_text(json.dumps(entry, sort_keys=True, indent=2) + '\n')
            # A concurrent publisher may have completed the same exact inputs.
            with (self.root / (key + '.lock')).open('a+') as lock:
                fcntl.flock(lock, fcntl.LOCK_EX)
                hit = self.load(inputs)
                if hit is not None and hit.get('passed') is True:
                    return hit
                if target.exists():
                    reason='superseded' if hit is not None else 'corrupt'
                    quarantine = Path(tempfile.mkdtemp(prefix=key + '-'+reason+'-', dir=self.root))
                    target.rename(quarantine / 'entry')
                staging.rename(target)
        return self.load(inputs)
