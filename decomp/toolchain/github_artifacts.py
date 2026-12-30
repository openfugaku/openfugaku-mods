"""Read compiler artifacts from successful manual workflow runs on main, or on the
pull request's own branch under PR CI, through gh."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
from urllib.parse import quote
import zipfile

# gh fills in the repository this checkout's remote names.
REPOSITORY = '{owner}/{repo}'
ROOT = Path(__file__).resolve().parents[2]
WORKFLOW = '.github/workflows/toolchains.yml'


class Unavailable(RuntimeError):
    """GitHub discovery or download is unavailable."""


def api(endpoint):
    try:
        completed = subprocess.run(['gh', 'api', f'repos/{REPOSITORY}/{endpoint}'],
                                   cwd=ROOT, capture_output=True, text=True, check=True)
    except (OSError, subprocess.CalledProcessError) as error:
        detail = error.stderr.strip() if isinstance(error, subprocess.CalledProcessError) else str(error)
        raise Unavailable(detail) from error
    return json.loads(completed.stdout)


def branches():
    """main, then the branch under test: a pull request's own branch under PR CI, or
    the branch an admin's run by hand runs. A branch that changes a recipe or adds a
    host is tested with its own toolchain run, which main has not built."""
    head = os.environ.get('GITHUB_HEAD_REF')
    if not head and os.environ.get('GITHUB_EVENT_NAME') == 'workflow_dispatch':
        head = os.environ.get('GITHUB_REF_NAME')
    return ('main', head) if head and head != 'main' else ('main',)


# toolchains.yml's host names, which artifact names and cache keys carry.
LABELS = {('Linux', 'x86_64'): 'linux-x86_64', ('Linux', 'aarch64'): 'linux-arm64',
          ('Darwin', 'arm64'): 'macos-arm64'}


def host_from_label(label):
    """The (system, architecture) pair an artifact-name label names."""
    for host, name in LABELS.items():
        if name == label:
            return host
    raise ValueError(f'Unknown compiler host label: {label}')


def candidates(family, host, fingerprint=None, branch=None):
    """Non-expired artifacts from successful manual runs on `branch` or, by default,
    main and the branch under test. A fingerprint narrows the name to one recipe."""
    label = LABELS[tuple(host)]
    prefix = f'toolchain-{family}-{label}-'
    if fingerprint is not None:
        prefix += f'{fingerprint}-'
    requested = (branch,) if branch is not None else branches()
    for branch in requested:
        page = 1
        while True:
            rows = api(f'actions/workflows/toolchains.yml/runs?branch={quote(branch, safe="")}'
                       f'&event=workflow_dispatch&status=success&per_page=100&page={page}')['workflow_runs']
            for run in rows:
                if (run.get('path') != WORKFLOW or run.get('head_branch') != branch
                        or run.get('event') != 'workflow_dispatch' or run.get('conclusion') != 'success'):
                    continue
                artifact_page = 1
                while True:
                    artifacts = api(f'actions/runs/{run["id"]}/artifacts?per_page=100&page={artifact_page}')['artifacts']
                    for artifact in sorted(artifacts, key=lambda value: value['created_at'], reverse=True):
                        if not artifact['expired'] and artifact['name'].startswith(prefix):
                            yield artifact
                    if len(artifacts) < 100:
                        break
                    artifact_page += 1
            if len(rows) < 100:
                break
            page += 1
    if 'main' in requested and fingerprint is not None:
        yield from release_assets(family, host, fingerprint)


def release_assets(family, host, fingerprint=None):
    """Verified toolchain assets of the toolchains release, newest first.

    Actions artifact storage is blocked for this repository, so toolchains.yml
    publishes each build as toolchain-<family>-<host>-<fingerprint>.tar."""
    label = LABELS[tuple(host)]
    prefix = f'toolchain-{family}-{label}-'
    if fingerprint is not None:
        prefix += fingerprint
    try:
        release = api('releases/tags/toolchains')
    except Unavailable:
        return
    expected = f'{prefix}.tar' if fingerprint is not None else None
    for asset in sorted(release.get('assets', []), key=lambda value: value.get('created_at', ''), reverse=True):
        if ((asset.get('name') == expected) if expected is not None
                else asset.get('name', '').startswith(prefix) and asset['name'].endswith('.tar')):
            yield asset


def download(artifact, directory):
    directory = Path(directory)
    directory.mkdir(parents=True)
    archive = directory / 'download.zip'
    try:
        with archive.open('wb') as stream:
            subprocess.run(['gh', 'api', f'repos/{REPOSITORY}/actions/artifacts/{artifact["id"]}/zip'],
                           cwd=ROOT, stdout=stream, stderr=subprocess.PIPE, check=True)
    except (OSError, subprocess.CalledProcessError) as error:
        detail = error.stderr.decode(errors='replace').strip() if isinstance(error, subprocess.CalledProcessError) else str(error)
        raise Unavailable(detail) from error
    expected = artifact.get('digest')
    if expected:
        with archive.open('rb') as stream:
            actual = 'sha256:' + hashlib.file_digest(stream, 'sha256').hexdigest()
        if actual != expected:
            raise ValueError('GitHub artifact ZIP checksum differs')
    allowed = {'manifest.json', 'toolchain.tar.gz', 'nix-closure.nar.gz', 'arm-runtime.tar.gz', 'recipes.tar'}
    with zipfile.ZipFile(archive) as bundle:
        names = bundle.namelist()
        if len(names) != len(set(names)) or set(names) - allowed:
            raise ValueError('Unexpected compiler artifact ZIP members')
        for name in names:
            with bundle.open(name) as source, (directory / name).open('wb') as target:
                shutil.copyfileobj(source, target)
    archive.unlink()
    return directory
