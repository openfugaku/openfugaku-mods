"""Install and verify the freestanding A32 software arithmetic archive.

Only target code is extracted; no host executables from the release are used.
"""
import argparse
import hashlib
from pathlib import Path
import shutil
import tarfile
import tempfile
import urllib.request

ROOT = Path(__file__).resolve().parents[1]
URL = ('https://armkeil.blob.core.windows.net/developer/Files/downloads/gnu/13.2.rel1/'
       'binrel/arm-gnu-toolchain-13.2.rel1-darwin-arm64-arm-none-eabi.tar.xz')
RELEASE_SHA256 = '39c44f8af42695b7b871df42e346c09fee670ea8dfc11f17083e296ea2b0d279'
MEMBER = ('arm-gnu-toolchain-13.2.Rel1-darwin-arm64-arm-none-eabi/'
          'lib/gcc/arm-none-eabi/13.2.1/libgcc.a')
ARCHIVE_SHA256 = 'a79c6d6489b51d967702d6cd54f1357763438d7e3bc33a9b6c4e003731eec917'


def digest(path):
    result=hashlib.sha256()
    with path.open('rb') as stream:
        for block in iter(lambda:stream.read(1024*1024),b''):result.update(block)
    return result.hexdigest()


def archive():
    path = ROOT / '.tools/arm-runtime/13.2.rel1/libgcc.a'
    if not path.is_file() or digest(path) != ARCHIVE_SHA256:
        raise RuntimeError('Verified ARM mod runtime missing or changed; run '
                           'python3 toolchains/arm_runtime.py')
    return path.resolve()


def install(release=None):
    directory = ROOT / '.tools/arm-runtime/13.2.rel1'
    directory.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=directory) as temporary:
        work = Path(temporary)
        if release is None:
            release = work / 'release.tar.xz'
            with urllib.request.urlopen(URL) as source, release.open('wb') as output:
                shutil.copyfileobj(source, output)
        if digest(release) != RELEASE_SHA256:
            raise ValueError('ARM runtime release SHA-256 mismatch')
        with tarfile.open(release, 'r:xz') as source:
            member = source.getmember(MEMBER)
            if not member.isfile():
                raise ValueError('ARM runtime archive member is not a file')
            with source.extractfile(member) as stream, (work/'libgcc.a').open('wb') as output:
                shutil.copyfileobj(stream, output)
        if digest(work/'libgcc.a') != ARCHIVE_SHA256:
            raise ValueError('ARM runtime library SHA-256 mismatch')
        (work/'libgcc.a').replace(directory/'libgcc.a')
    return archive()


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--release', type=Path, help='reuse the pinned release download')
    args=parser.parse_args()
    if args.release is not None:
        print(install(args.release))
    else:
        try:installed=archive()
        except RuntimeError:installed=install()
        print(installed)
