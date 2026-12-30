"""Build the maintained software ND policy sources for ctypes tests."""
import ctypes
from pathlib import Path

MOD = Path(__file__).resolve().parents[1]
ROOT = MOD.parents[2]

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

FLAGS = ('-fPIC', '-std=c99', '-Wall', '-Wextra', '-Werror')


def load_library(name: str, *extra_sources: str, includes: tuple[str, ...] = ()) -> ctypes.CDLL:
    include_paths = tuple(MOD / directory for directory in includes)
    objects = tuple(
        HostObject(MOD / f'{source}.c', FLAGS, include_paths, optional_warnings=False)
        for source in (name, *extra_sources)
    )
    library = HostBuilder(ROOT, cc='cc').build_library(HostLink(f'software_nd_{name}', objects))
    return ctypes.CDLL(str(library))
