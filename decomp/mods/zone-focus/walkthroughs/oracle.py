"""Floating-point depth of field of the X70's 18.5 mm lens, independent of the
integer math in lib/hyperfocal-distance: the oracle of the host tests and the walkthroughs."""
import math

FOCAL = 18.5
PULSES_PER_MM = 267
INFINITY_PULSES = -119


def lens_distance(pulses):
    """snap-focus's lens model, pulses = -119 + 267 f^2 / (u - f): mm."""
    return math.inf if pulses <= INFINITY_PULSES else FOCAL + PULSES_PER_MM * FOCAL ** 2 / (pulses - INFINITY_PULSES)


def hyperfocal(n, coc_mm):
    return FOCAL ** 2 / (n * coc_mm) + FOCAL


def zone(focus, n, coc_mm):
    """Near and far limits in mm (math.inf: unlimited) of a focus distance."""
    h = hyperfocal(n, coc_mm)
    if focus == math.inf:
        return h - FOCAL, math.inf
    near = focus * (h - FOCAL) / (h + focus - 2 * FOCAL)
    far = math.inf if focus >= h else focus * (h - FOCAL) / (h - focus)
    return near, far


def snap_target(n100, coc_um):
    """The pulses SET HYPERFOCAL aims at (lib/hyperfocal)."""
    return INFINITY_PULSES + PULSES_PER_MM * coc_um * n100 // 100000
