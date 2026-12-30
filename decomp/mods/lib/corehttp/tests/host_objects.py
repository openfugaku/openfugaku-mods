"""Common host HTTP client objects and the headers for their consumers."""
from pathlib import Path

from decomp.mods.lib.mbedtls.tests import host_objects as tls
from tools.ctest.ninja import HostObject

COMPONENT = Path(__file__).resolve().parents[1]
REPOS = COMPONENT.parents[3] / "repos"
FLAGS = (*tls.FLAGS, "-Wno-unused-parameter", "-Wno-deprecated-declarations", tls.CONFIG_FLAG)
HEADERS = (COMPONENT / "private", COMPONENT / "include")
DEPENDENCIES = (REPOS / "corehttp/source", REPOS / "corehttp/source/include",
                REPOS / "corehttp/source/interface", REPOS / "llhttp/include", *tls.INCLUDES)


def library() -> tuple[HostObject, ...]:
    llhttp = REPOS / "llhttp/src"
    sources = (REPOS / "corehttp/source/core_http_client.c",
               llhttp / "api.c", llhttp / "http.c", llhttp / "llhttp.c",
               COMPONENT / "src/fm_https.c", COMPONENT / "src/transport_mbedtls.c")
    return tuple(HostObject(source, FLAGS, (*HEADERS, *DEPENDENCIES), optional_warnings=False)
                 for source in sources)
