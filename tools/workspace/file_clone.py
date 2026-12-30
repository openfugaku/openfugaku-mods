"""Copy a file by sharing its blocks where the filesystem can.

Build outputs are published as copies of immutable files. On APFS and on
copy-on-write Linux filesystems (btrfs, XFS) those copies are clones that
take no space until one side is written. Elsewhere, such as ext4, the bytes
are copied.
"""
try:
    import fcntl
except ImportError:
    from tools import queue_lock as fcntl
import os
import shutil
import sys

from tools.workspace import apfs

# linux/fs.h: _IOW(0x94, 9, int)
FICLONE = 0x40049409


def clone_file(source, destination):
    """Write `destination` as a clone of `source`, or as a copy where cloning is unsupported.

    The destination must not exist. Its mode is the source's; its times are new.
    """
    if sys.platform == 'darwin':
        try:
            apfs.clone_file(source, destination)
            return
        except OSError:
            if os.path.lexists(destination):
                raise
    with open(source, 'rb') as reader:
        mode = os.fstat(reader.fileno()).st_mode & 0o7777
        with open(destination, 'xb') as writer:
            if sys.platform.startswith('linux'):
                try:
                    fcntl.ioctl(writer.fileno(), FICLONE, reader.fileno())
                except OSError:
                    shutil.copyfileobj(reader, writer)
            else:
                shutil.copyfileobj(reader, writer)
            os.fchmod(writer.fileno(), mode)
