"""A body's PROVIA tone relative to the X100VI 1.31: dL at L*, the body's PROVIA L* minus the X100VI-equivalent L*.

`metered` computes it from both bodies' firmware, at equal metering. Both rate ISO by SOS (Exif SensitivityType
0x8830 = 1), so a metered 18 % gray renders at 8-bit 118 (L* 49.6) in each body's default look, PROVIA, and a ported
film should render what the X100VI renders for the same metered scene. e is the X100VI's film-stage input for the
metered gray over the body's, and dL(L*) = L*_body(x) - L*_X100VI(e x). The SOS rating sets the meter target, not the
light: the stated ISO may sit within 1/3 stop of the measured one, and neither body's AE target is read.

Bodies without that derivation use `measured`: a curve measured on their PROVIA photos of test charts.
measured-tone.generated.json holds those curves' knots, written by body_tone.py. A curve is 0 at L* 0 and 100 (black
and white stay put) and ramps to there from the darkest and lightest gray measured.
"""
import json
from pathlib import Path

import numpy as np

from decomp.mods.lib.resources.stock_choice_inputs import StockInputError

MEASURED = Path(__file__).parent/'measured-tone.generated.json'
METERED_CODE = 118                          # ISO 12232 SOS: metered 18 % gray, 8-bit sRGB
INPUTS = np.linspace(0.0, 1.0, 8193)        # film-stage inputs the gray chains are sampled at
LIGHTNESS = np.linspace(0.0, 100.0, 401)


def gray_chain(points, widths, curve, after=None):
    """u14 output of a PROVIA gray chain at INPUTS. Grays pass the film matrix unchanged, so it is the gain table
    `points` over Bezier segments `widths` at b = 4096 x, the tone curve (a function of 0..1) at x gain(b) / 512,
    then `after` on the output code."""
    from emulator import film_stage
    b = np.clip(np.rint(INPUTS * 4095), 0, 4095).astype(np.int64)
    stage = np.clip(INPUTS * film_stage.bezier(np.asarray(points, np.int64), widths, b) / 512, 0, 1)
    y = [curve(float(v)) for v in stage]
    return np.array([after(v) for v in y] if after else y)


def metered(body, x100vi, lightness):
    """{e, L, dL} from both bodies' gray_chain and the L* of a u14 code, rounded so every build gets the same
    calibration."""
    body, x100vi = np.maximum.accumulate(body), np.maximum.accumulate(x100vi)
    code = METERED_CODE / 255 * 16383
    e = np.interp(code, x100vi, INPUTS) / np.interp(code, body, INPUTS)
    lightness = np.vectorize(lightness)
    on_body = lightness(body)
    on_x100vi = lightness(np.interp(np.clip(e * INPUTS, 0, 1), INPUTS, x100vi))
    shift = np.interp(LIGHTNESS, on_body, on_body - on_x100vi)
    if np.any(np.diff(LIGHTNESS - shift) <= 0):
        raise ValueError('Metered tone curve is not invertible')
    fixed = lambda values: np.array([round(float(v), 4) for v in values])
    return dict(e=round(float(e), 6), L=fixed(LIGHTNESS), dL=fixed(shift))


def measured(firmware_id):
    """(L*, dL) knots of a body's measured curve."""
    curve = json.loads(MEASURED.read_text())['bodies'].get(firmware_id)
    if curve is None:
        raise StockInputError(f'{firmware_id}: no tone calibration against the X100VI')
    return np.array(curve['L'], float), np.array(curve['dL'], float)
