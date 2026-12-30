"""Load mapped firmware image sections from the registry's mapped directory."""
import functools
import hashlib

from tools import firmware_registry as registry


@functools.lru_cache(maxsize=None)
def _section_bytes(path, mtime_ns, size, expected_size, expected_sha256=None):
    # Keyed by path+mtime+size so one process reads each section file once.
    with open(path, "rb") as stream:
        data = stream.read()
    if len(data) != expected_size:
        raise ValueError("Mapped section length differs: " + path)
    if expected_sha256 is not None and hashlib.sha256(data).hexdigest() != expected_sha256:
        raise ValueError("Mapped section bytes differ from the registry manifest: " + path)
    return data


def load_section(profile, section):
    """Return one native-declared section's bytes from the firmware's mapped images."""
    mapped = registry.path(registry.load(profile.firmware_id), 'mapped')
    path = mapped / (section["name"] + ".bin")
    status = path.stat()
    try:
        return _section_bytes(str(path), status.st_mtime_ns, status.st_size, section["size"],
                              section.get("sha256"))
    except ValueError:
        raise ValueError("Mapped section differs from the registry manifest: " + str(section["name"])) from None


def load_file_section(section, *, root):
    """Load a graph-declared image by its checked file reference, including custom callers."""
    from emulator.boards.profile import relative_path
    path = relative_path(root, section['file'])
    status = path.stat()
    return _section_bytes(str(path), status.st_mtime_ns, status.st_size, section['size'],
                          section.get('sha256'))
