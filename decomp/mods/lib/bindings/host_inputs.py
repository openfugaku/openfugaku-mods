"""Read-only body control tables supplied by the shared Ninja asset producer."""
from pathlib import Path


def request() -> Path:
    from decomp.tools.mod_ninja import request_asset_bundle
    return request_asset_bundle('lib-bindings')
