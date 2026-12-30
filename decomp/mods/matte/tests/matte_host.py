"""MATTE on a canvas that keeps its size, built for the host: lib/matte/inset places the picture and draws it."""
import ctypes as ct

from decomp.mods.lib.matte.inset.tests import inset_host

THOUSANDTHS = {'THIN': 30, 'MEDIUM': 60, 'THICK': 100}
LUMA = {'WHITE': 255, 'BLACK': 0}


def build():
    dll = inset_host.build(inset_host.INSET / 'frame.c')
    dll.FM_MatteFrame_canvas.argtypes = [inset_host.Rect, ct.c_uint32, ct.POINTER(inset_host.Layout)]
    dll.FM_MatteFrame_canvas.restype = ct.c_bool
    return dll


def matted(dll, plane, color, size):
    """A packed plane, (height, width / 2, 4) of Y0 Y1 Cb Cr, with the matte `color` `size`; and the photograph's
    rectangle in it."""
    height, pairs, _ = plane.shape
    layout = inset_host.Layout()
    assert dll.FM_MatteFrame_canvas(inset_host.Rect(0, 0, 2 * pairs, height), THOUSANDTHS[size], ct.byref(layout))
    return inset_host.matted(dll, plane, layout, LUMA[color]), layout.photo
