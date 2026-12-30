"""The web app's RAF photographs, as walkthroughs show them to the sensor.

They are Git LFS files, and a checkout fetches only the default scene. Reading
one directly in another checkout returns its pointer text, which fails the
guide like a firmware fault. Every guide reads a scene through scene_raf().
"""
from compression import zstd
from pathlib import Path

from tools.workspace import lfs

ROOT = Path(__file__).resolve().parents[2]
FUJIMOD = ROOT / 'fujimod'
ASSETS = 'apps/web/src/engine/assets'


def scene_raf(name, root=FUJIMOD):
    """One scene's RAF bytes, such as 'default-scene' or 'scenes/streetlamp'.

    Fetches the file when the checkout holds only its LFS pointer, and raises
    with the file's name when it cannot be fetched."""
    path = f'{ASSETS}/{name}.raf.zst'
    lfs.ensure([path], root)
    return zstd.decompress((root / path).read_bytes())
