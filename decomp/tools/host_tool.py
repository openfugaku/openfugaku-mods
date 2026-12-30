"""Name a host tool by what it is, not by where PATH finds it.

Two installations of one release name the same tool, so a saved graph that
uses it reads the same on a machine whose PATH resolves the name elsewhere.
"""

from dataclasses import dataclass
import hashlib
import os
from pathlib import Path
import shutil
import subprocess


_VERSION_ARGUMENTS = (("--version",), ("version",))


@dataclass(frozen=True)
class HostTool:
    """One measured executable; the identity names the bytes, not the path."""

    name: str
    path: Path
    version: str
    digest: str

    @property
    def identity(self) -> str:
        """What two installations must share to be interchangeable."""
        return f"{self.name} {self.version} {self.digest}"

    def alias(self, root) -> Path:
        """A build-relative name for the tool, one per content digest.

        The symlink points at the installation PATH resolved; its name and the
        manifest that uses it do not."""
        link = Path(root) / "host-tools" / f"{self.name}-{self.digest[:16]}"
        if link.is_symlink() and os.readlink(link) == os.fspath(self.path):
            return link
        link.parent.mkdir(parents=True, exist_ok=True)
        temporary = link.with_name(f".{link.name}.{os.getpid()}.tmp")
        temporary.unlink(missing_ok=True)
        os.symlink(self.path, temporary)
        try:
            os.replace(temporary, link)
        finally:
            temporary.unlink(missing_ok=True)
        return link


def identify(name: str, *, executable=None) -> HostTool:
    """Measure a host tool the way PATH resolution cannot change."""
    found = Path(executable) if executable is not None else shutil.which(name)
    if found is None:
        raise FileNotFoundError(f"host tool is unavailable: {name}")
    path = Path(found).absolute()
    return HostTool(name, path, _version(path), hashlib.sha256(path.read_bytes()).hexdigest())


def _version(path: Path) -> str:
    for arguments in _VERSION_ARGUMENTS:
        completed = subprocess.run([os.fspath(path), *arguments], capture_output=True, text=True)
        if completed.returncode == 0:
            lines = completed.stdout.strip().splitlines()
            if lines:
                return lines[0].strip()
    return ""
