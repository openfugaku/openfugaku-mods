"""Mbed TLS translation units shared by the host clients.

Keep the caller's headers and defines off these objects. Ninja then sees the
same source and compile command for each client, including the handshake tests.
"""
from pathlib import Path

from tools.ctest.ninja import HostObject

COMPONENT = Path(__file__).resolve().parents[1]
UPSTREAM = COMPONENT.parents[3] / "repos/mbedtls"
CONFIG_FLAG = '-DMBEDTLS_CONFIG_FILE="fm_tls_config.h"'
FLAGS = ("-std=gnu99", "-O2", "-fno-inline", "-Wall", "-Wextra", "-Wno-unused-function")
INCLUDES = (COMPONENT / "private", COMPONENT / "include", UPSTREAM / "include", UPSTREAM / "library")


def object_for(source: Path) -> HostObject:
    return HostObject(source, (*FLAGS, CONFIG_FLAG), INCLUDES, optional_warnings=False)


def library() -> tuple[HostObject, ...]:
    """The SSH client supplies its own host platform and needs no root store."""
    sources = sorted((UPSTREAM / "library").glob("*.c"))
    return tuple(map(object_for, [*sources, COMPONENT / "private/fm_tls_platform.c"]))


ROOTS = object_for(COMPONENT / "private/fm_tls_roots.c")
HOST_PLATFORM = object_for(COMPONENT / "tests/host_platform.c")
