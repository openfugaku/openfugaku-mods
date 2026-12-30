"""APFS file cloning for callers that require copy-on-write semantics."""
import ctypes
import os
import sys


_clonefile = None
if sys.platform == 'darwin':
    _clonefile = ctypes.CDLL(None, use_errno=True).clonefile
    _clonefile.argtypes = (ctypes.c_char_p, ctypes.c_char_p, ctypes.c_int)
    _clonefile.restype = ctypes.c_int


def clone_file(source, destination):
    """Create a copy-on-write APFS clone, failing instead of copying bytes."""
    if _clonefile is None:
        raise OSError('APFS clonefile support is required')
    if _clonefile(os.fsencode(source), os.fsencode(destination), 0):
        error = ctypes.get_errno()
        raise OSError(error, 'APFS clonefile failed: ' + os.strerror(error), str(source))
