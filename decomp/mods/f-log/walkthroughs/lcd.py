"""Visible LCD scene checks, excluding the shooting HUD at the edges."""
from io import BytesIO
import numpy as np
from PIL import Image


def scene(png):
    rgb = np.asarray(Image.open(BytesIO(png)).convert('RGB').resize((72, 48), Image.Resampling.BOX), dtype=float)
    center = rgb[12:36, 18:54]
    lit_fraction = float((center.max(axis=2) > 16).mean())
    variation = float(center.std(axis=(0, 1)).mean())
    # Dark foreground is valid. A few white AF/HUD strokes over black are
    # insufficient; require a substantial illuminated area and spatial detail.
    assert lit_fraction > .2, 'Visible LCD scene is black'
    assert variation > 8, 'Visible LCD scene is flat'
    return rgb, dict(lit_fraction=lit_fraction, spatial_std=variation)


def log_look(stock, log):
    """Check the declared RAF scene's visible log tone shape, beyond a change.

    Exclude stock HUD ink at the edges. F-Log must lift the dark
    scene detail and compress its tonal span relative to the stock movie view.
    A color shift, exposure change alone or stale stock frame is insufficient.
    """
    # The native recording view crops the RAF to mostly bright sky. Include
    # its dark foreground below the center, while excluding the edge HUD and
    # the focus-distance scale starting at row 40. Compare the same shadow
    # pixels in both images; log compression need not brighten sky midtones.
    def luminance(rgb):
        return rgb[4:40, 4:68] @ np.array([.299, .587, .114])
    stock_luma, log_luma = luminance(stock), luminance(log)
    def ranks(luma):
        return np.argsort(np.argsort(luma, axis=None, kind='stable'), kind='stable')
    correlation = float(np.corrcoef(ranks(stock_luma), ranks(log_luma))[0, 1])
    assert correlation > .8, ('Tone comparison requires the same scene framing', correlation)
    shadows = stock_luma <= np.quantile(stock_luma, .02)
    stock_dark, log_dark = float(stock_luma[shadows].mean()), float(log_luma[shadows].mean())
    stock_span = float(np.diff(np.quantile(stock_luma, [.05, .95]))[0])
    log_span = float(np.diff(np.quantile(log_luma, [.05, .95]))[0])
    assert log_dark > stock_dark + 12, ('F-Log did not lift visible shadows', stock_dark, log_dark)
    assert log_span < stock_span * .95, ('F-Log did not compress visible scene contrast', stock_span, log_span)
    return dict(scene_rank_correlation=correlation, stock_shadow=stock_dark, log_shadow=log_dark,
                stock_span=stock_span, log_span=log_span)
