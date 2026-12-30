"""One decoded host copy of each photograph the guest wrote to the card."""
from __future__ import annotations

from io import BytesIO

import numpy as np
from PIL import Image

from tools.photo_files import decode_jpeg, photo_metadata


class PhotoEvidence:
    """Encoded card bytes plus the decoded rasters their consumers share."""

    def __init__(self, path, payload, metadata, rgb=None):
        self.path = path
        self.payload = payload
        self.metadata = dict(metadata, dimensions=(metadata['width'], metadata['height']))
        self._rgb = rgb
        self._box = None
        self._draft = None

    @classmethod
    def decode(cls, path, payload):
        """Fully decode one complete JPEG and retain its RGB raster."""
        if payload.startswith(b'FUJIFILMCCD-RAW '):
            return cls(path, payload, photo_metadata(payload, path))
        image, metadata = decode_jpeg(payload, path)
        try:
            rgb = np.array(image.convert('RGB'))
        finally:
            image.close()
        from fujimod import perf
        perf.add_bytes('host-jpeg-decode-in', len(payload))
        perf.add_bytes('host-jpeg-decode-out', rgb.nbytes)
        return cls(path, payload, metadata, rgb)

    def rgb(self):
        """Full-resolution RGB, decoded again only after release."""
        if self._rgb is None:
            if self.payload.startswith(b'FUJIFILMCCD-RAW '):
                raise ValueError('RAF evidence has no full-resolution RGB raster')
            image, _ = decode_jpeg(self.payload, self.path)
            try:
                self._rgb = np.array(image.convert('RGB'))
            finally:
                image.close()
            from fujimod import perf
            perf.add_bytes('host-jpeg-decode-in', len(self.payload))
            perf.add_bytes('host-jpeg-decode-out', self._rgb.nbytes)
        return self._rgb

    def box48x32(self):
        """The low-frequency comparison raster shared by every film check."""
        if self._box is None:
            self._box = np.asarray(
                Image.fromarray(self.rgb()).resize((48, 32), Image.Resampling.BOX), dtype=float)
        return self._box

    def draft256(self):
        """The color assertion's scaled-DCT RGB input."""
        if self._draft is None:
            if self.payload.startswith(b'FUJIFILMCCD-RAW '):
                raise ValueError('Color evidence requires a JPEG')
            with Image.open(BytesIO(self.payload)) as image:
                image.draft('RGB', (256, 256))
                self._draft = image.convert('RGB')
        return self._draft

    def release_pixels(self):
        """Drop the full raster after its last full-resolution comparison."""
        self._rgb = None


class PhotoStore:
    """Photographs observed in one camera session, decoded once each."""

    def __init__(self):
        self._photos = {}
        self.decodes = 0

    def accept(self, path, payload):
        evidence = PhotoEvidence.decode(path, payload)
        self._photos[path.upper()] = evidence
        self.decodes += 1
        return evidence

    def get(self, path):
        return self._photos[path.upper()]

    def __contains__(self, path):
        return path.upper() in self._photos

    def size(self, path):
        return self.get(path).metadata['bytes']

    def sizes(self):
        return {evidence.path: evidence.metadata['bytes'] for evidence in self._photos.values()}

    def metadata(self):
        return {evidence.path: dict(evidence.metadata) for evidence in self._photos.values()}

    def discard(self, path):
        self._photos.pop(path.upper(), None)

    def invalidate(self):
        """Forget media evidence after replacement or a board restore."""
        self._photos.clear()
