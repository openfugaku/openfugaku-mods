"""Finite exposure evidence and exact unknown EXIF rationals."""
import importlib.util
import json
import math
from pathlib import Path

from PIL.TiffImagePlugin import IFDRational
import pytest

PATH = Path(__file__).resolve().parents[1] / 'walkthroughs/exposure_metadata.py'
SPEC = importlib.util.spec_from_file_location('photometry_exposure_metadata', PATH)
MODULE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(MODULE)


def tags(shutter=(1, 125), aperture=(28, 10), compensation=(0, 1)):
    return {33434: IFDRational(*shutter), 33437: IFDRational(*aperture),
            34855: 200, 37380: IFDRational(*compensation)}


def test_finite_native_values_preserve_rationals_and_derived_light():
    result = MODULE.capture_exposure(tags(compensation=(-1, 1)))
    assert result['iso'] == 200 and result['compensation'] == -1
    assert result['unavailable_exposure_fields'] == []
    assert result['shutter_seconds_rational'] == dict(numerator=1, denominator=125)
    assert result['aperture_f_number_rational'] == dict(numerator=28, denominator=10)
    assert math.isclose(result['light'], (1 / 125) / 2.8 ** 2)
    json.dumps(result, allow_nan=False)


@pytest.mark.parametrize('values,field,number', [
    (dict(shutter=(0, 0)), 'shutter_seconds', None),
    (dict(aperture=(0, 0)), 'aperture_f_number', None),
    (dict(aperture=(0, 1)), 'aperture_f_number', 0),
    (dict(shutter=(0, 1)), 'shutter_seconds', 0)])
def test_unknown_or_zero_exposure_cannot_claim_derived_light(values, field, number):
    result = MODULE.capture_exposure(tags(**values))
    assert result[field] == number
    assert result['unavailable_exposure_fields'] == [field]
    assert result['light'] is None
    raw = values['shutter' if field == 'shutter_seconds' else 'aperture']
    assert result[field + '_rational'] == dict(zip(('numerator', 'denominator'), raw))
    json.dumps(result, allow_nan=False)


def test_nonfinite_compensation_remains_a_failed_capture_check():
    with pytest.raises(ValueError, match='compensation is not finite'):
        MODULE.capture_exposure(tags(compensation=(0, 0)))
