"""The transition oracle rejects transient looks and missing frame evidence."""
import importlib.util
from pathlib import Path

import pytest

from emulator import film_stage

spec = importlib.util.spec_from_file_location(
    'film_preview_transition', Path(__file__).parents[1] / 'walkthroughs/preview_transition.py')
transition = importlib.util.module_from_spec(spec)
spec.loader.exec_module(transition)


def frames(values, numbers=(10, 11, 12, 13)):
    return [dict(frame=number, words=[value if offset == 0x400 else 17
                                     for offset in film_stage.MODEL_WORDS])
            for number, value in zip(numbers, values, strict=True)]


def test_only_endpoint_looks_pass():
    transition.assert_transition(frames((1, 1, 2, 2)), {0x400: 1}, {0x400: 2})


def test_single_frame_flash_fails_even_when_final_look_is_correct():
    with pytest.raises(AssertionError, match='third look'):
        transition.assert_transition(frames((1, 0, 2, 2)), {0x400: 1}, {0x400: 2})


def test_missing_preview_frame_fails():
    with pytest.raises(AssertionError, match='Missed preview frames'):
        transition.assert_transition(frames((1, 1, 2, 2), (10, 11, 13, 14)),
                                     {0x400: 1}, {0x400: 2})


def test_old_look_without_refresh_fails():
    with pytest.raises(AssertionError, match='never reached'):
        transition.assert_transition(frames((1, 1, 1, 1)), {0x400: 1}, {0x400: 2})


def test_gain_table_flash_fails_even_when_recipe_fields_match():
    samples = frames((1, 1, 2, 2))
    samples[1]['words'][film_stage.MODEL_WORDS.index(0x304)] = 0
    with pytest.raises(AssertionError, match='third look'):
        transition.assert_transition(samples, {0x400: 1}, {0x400: 2})
