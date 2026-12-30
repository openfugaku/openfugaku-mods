"""Compare captured review and playback colors at corresponding image positions."""
import numpy as np
from PIL import Image


def assert_review_colors(review, playback):
    # Area averages suppress JPEG noise and the different native resize grids.
    # Both inputs contain the retained photo only, with no bars or OSD.
    def samples(pixels):
        return np.asarray(Image.fromarray(pixels).resize(
            (96, 64), Image.Resampling.BOX), dtype=np.int16)
    difference = np.abs(samples(review) - samples(playback))
    result = dict(mean_absolute_error=float(difference.mean()),
                  percentile_95=float(np.percentile(difference, 95)))
    assert result['mean_absolute_error'] <= 18 and result['percentile_95'] <= 48, (
        'Automatic review colors differ from the saved photo', result)
    return result
