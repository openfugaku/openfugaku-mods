"""Host display artifacts. Execution and composition belong to native scanout."""
from dataclasses import dataclass
from enum import Enum
import json
import numpy as np
from .hardware import UnsupportedDevice
from fujimod._native.emulator import NativeError
from fujimod.recording import Frame

class UnsupportedScanout(UnsupportedDevice):
    """Requested pixel composition is unsupported by the native model."""

class RectangleProfile(str, Enum):
    XM1 = "xm1-150-declared-luma-rectangle-overlay-unmeasured"
    SIGNED_YCBCR = "exr2-signed-ycbcr-rectangle-overlay-unmeasured"

@dataclass
class ScanoutFrame:
    raw: bytes
    rgb: np.ndarray | None
    png: bytes | None
    state: dict


def observe(runtime, instance=0, *, pixels=True, diagnostics=False, png=False, main_video=False):
    try:
        query = runtime.scanout_main if main_video else runtime.scanout
        result = query('scanout', instance, pixels, diagnostics)
    except (NativeError,ValueError) as error:
        raise UnsupportedScanout(str(error)) from error
    if result is None:
        return None
    raw, rgb, state, width, height = result
    rgb = None if rgb is None else np.frombuffer(rgb, dtype=np.uint8).reshape(height,width,3).copy()
    metadata=json.loads(state)
    encoded=Frame.rgb(width, height, rgb.tobytes()).png() if png and rgb is not None else None
    return ScanoutFrame(bytes(raw),rgb,encoded,metadata)


def render_snapshot(registers,read_bytes,*,instance=0,packing='yycbcr',matrix='bt601-full',graphics_profile=None,backdrop_profile=None,rectangle_profile=None,ram_bytes=0x20000000,max_pixels=4096*2160,pixels=True,diagnostics=True,png=True):
    from fujimod._native.emulator import render_scanout_snapshot
    options=dict(packing=packing,matrix=matrix,graphics_profile=graphics_profile,backdrop_profile=backdrop_profile,
        rectangle_profile=rectangle_profile.value if isinstance(rectangle_profile,RectangleProfile) else rectangle_profile,
        ram_bytes=ram_bytes,max_pixels=max_pixels,reset_ticks=2)
    try:
        result=render_scanout_snapshot(json.dumps(options),[list(bank.items()) for bank in registers],read_bytes,instance,pixels,diagnostics)
    except ValueError as error:
        raise UnsupportedScanout(str(error)) from error
    if result is None:return None
    raw,rgb,state,width,height=result
    rgb=None if rgb is None else np.frombuffer(rgb,dtype=np.uint8).reshape(height,width,3).copy()
    metadata=json.loads(state)
    encoded=Frame.rgb(width, height, rgb.tobytes()).png() if png and rgb is not None else None
    return ScanoutFrame(bytes(raw),rgb,encoded,metadata)


def main_plane_state(scanout):
    """The native compositor returns video directly when no graphics are enabled."""
    if scanout.get('kind') == 'main video plane at explicit frame boundary':
        return scanout
    return scanout.get('main')


def register_banks(board):
    state=board.scanout_state()
    return [{int(address,0)-int(pipe['image_base'],0):int(value,0)
             for address,value in pipe['registers'].items()} for pipe in state['instances']]


def graphics_prefixes(board,instance,*,byte_count=256):
    if instance not in (0,1) or not 1 <= byte_count <= 0x100000:
        raise ValueError('Invalid graphics capture instance/length')
    result=[]
    for layer in board.scanout_state()['instances'][instance]['graphics']:
        for channel in layer['channels']:
            if not channel['enabled'] or not channel['configured']:continue
            source=int(channel['source'],0)
            count=min(byte_count,len(board.ram)-source)
            if source < 0 or source >= len(board.ram) or count <= 0:
                raise UnsupportedScanout('Display RAM span is outside declared RAM')
            raw=bytes(board.read_memory(source|0x40000000,count))
            if len(raw)!=count:raise UnsupportedScanout('Display RAM read was truncated')
            result.append(dict(layer=layer['layer'],**channel,requested_prefix_bytes=byte_count,
                captured_bytes=len(raw),raw=raw))
    return result


def snapshot_state(registers,**options):
    from tools.emulator.prepare.core_devices import scanout
    from fujimod._native.emulator import scanout_snapshot_state
    ram_bytes=options.pop('ram_bytes',0x20000000)
    rectangle=options.get('rectangle_profile')
    if isinstance(rectangle,RectangleProfile):options['rectangle_profile']=rectangle.value
    data=scanout(ram_bytes,**options).model['options']
    return json.loads(scanout_snapshot_state(json.dumps(data),[list(bank.items()) for bank in registers]))
