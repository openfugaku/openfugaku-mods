"""Project consumed asset identities and keep input locations in host options."""
from pathlib import Path
import json
import os
import sys

from emulator.boards.profile import number, relative_path


class Inputs:
    def __init__(self, root, *, max_asset_bytes):
        self.root = Path(root).resolve()
        self.max_asset_bytes = number(max_asset_bytes, bits=64)
        self.assets = {}
        self.files = {}

    def file(self, identity, reference):
        path = relative_path(self.root, reference['path'])
        size = number(reference['size'], bits=64)
        if size > self.max_asset_bytes:
            raise ValueError('Selected input exceeds the host byte limit')
        asset = dict(id=identity, content=dict(size=size, sha256=reference['sha256']))
        location = dict(kind='file', path=path.relative_to(self.root).as_posix())
        if identity in self.assets and (self.assets[identity] != asset or self.files[identity] != location):
            raise ValueError('Conflicting selected input identity')
        self.assets[identity], self.files[identity] = asset, location
        return identity

    def host_options(self):
        return dict(root=str(self.root), files=dict(self.files), max_asset_bytes=self.max_asset_bytes)

    def window(self, identity, reference):
        path = relative_path(self.root, reference['path'])
        size = number(reference['bytes'], bits=64)
        if size > self.max_asset_bytes:
            raise ValueError('Selected input exceeds the host byte limit')
        asset = dict(id=identity, content=dict(size=size, sha256=reference['sha256']))
        location = dict(kind='window', path=path.relative_to(self.root).as_posix(),
                        offset=number(reference['file_offset'], bits=64))
        if identity in self.assets and (self.assets[identity] != asset or self.files[identity] != location):
            raise ValueError('Conflicting selected input identity')
        self.assets[identity], self.files[identity] = asset, location
        return identity

    def load(self):
        from fujimod._native.emulator import load_input_assets
        from tools.workspace import lfs
        lfs.resolve_inputs([self.root / location['path'] for location in self.files.values()],
                           self.root, offline=os.environ.get('GIT_ALLOW_PROTOCOL') == '')
        # Native file reads do not emit Python's open audit event. Publish the
        # selected source paths so build dependency capture includes them too.
        for location in self.files.values():
            sys.audit('camera.input_file', str(self.root / location['path']))
        return dict(load_input_assets(str(self.root), json.dumps(list(self.assets.values())),
                                      json.dumps(self.files), self.max_asset_bytes))
