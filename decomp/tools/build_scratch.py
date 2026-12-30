"""Build cache directories on the host volume.

The old unlogged sparse-image volume is slow for small-file metadata under
load, so defaults never select it; an explicit override still can.
"""
from functools import cache
import os
import subprocess
import tempfile
from pathlib import Path


OBJECT_CACHE = 'object-cache'


def mountpoint():
    return Path.home() / '.x70scratch.noindex' / 'mnt'


def host_temporary_directory():
    path = Path(os.path.abspath(os.environ.get('TMPDIR') or tempfile.gettempdir()))
    mount = mountpoint()
    return Path('/tmp') if path == mount or mount in path.parents else path.resolve()


def directory(path, default=False):
    """Keep defaults on the host volume; preserve explicit overrides."""
    mount = mountpoint()
    logical = Path(os.path.abspath(Path(path).expanduser()))
    target = logical
    if default and logical.is_symlink():
        target = Path(os.path.abspath(logical.parent / os.readlink(logical)))
    if default and (target == mount or mount in target.parents):
        # A default alias into the image gets a host sibling. Leave the alias
        # intact for tools already running from older snapshots.
        resolved = host_temporary_directory() / (logical.name + '-host')
        resolved.mkdir(parents=True, exist_ok=True)
        return resolved
    resolved = logical.resolve()
    on_volume = resolved == mount or mount in resolved.parents
    if on_volume and not os.path.ismount(mount):
        # Do not recreate the sparse-image target on an unmounted mountpoint.
        # Keep fallback outside the original alias, which may be dangling.
        resolved = host_temporary_directory() / 'x70-scratch-fallback' / resolved.relative_to(mount)
    resolved.mkdir(parents=True, exist_ok=True)
    return resolved


def temporary_directory():
    return host_temporary_directory()


@cache
def checkout_volume_parent(host, checkout):
    """`host`, or the checkout's Git directory when `host` is on another volume.

    Builds publish into the checkout by APFS clone, which cannot cross volumes.
    The Git directory is shared by every slot checkout.
    """
    if os.stat(host).st_dev == os.stat(checkout).st_dev:
        return Path(host)
    return Path(subprocess.run(['git', 'rev-parse', '--path-format=absolute', '--git-common-dir'],
                               cwd=checkout, check=True, capture_output=True, text=True).stdout.strip())


def build_root():
    """The native result cache, optionally selected with X70_BUILD_ROOT."""
    override = os.environ.get("X70_BUILD_ROOT")
    if override:
        return directory(override)
    checkout = Path(__file__).resolve().parents[2]
    host = Path(tempfile.gettempdir())
    return directory(checkout_volume_parent(host, checkout) / "x70-build-native", default=True)
