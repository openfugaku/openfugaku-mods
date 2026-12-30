"""The memory soak refuses to pass without the words it judges refusals by: a renamed or unbuilt counter fails
the soak unless its body lists it as absent by name."""
import importlib

import pytest

words = importlib.import_module('decomp.mods.lib.spare-memory.walkthroughs.soak_words')
ALL = {name: 0x1000 + 4 * i for i, name in enumerate(words.REQUIRED)}


def test_every_word_present_reads_them_all():
    assert words.check(ALL, 'xe2s-111') == list(words.REQUIRED)


@pytest.mark.parametrize('name', words.REQUIRED)
def test_a_missing_word_fails(name):
    symbols = {key: value for key, value in ALL.items() if key != name}
    with pytest.raises(words.MissingWords, match=name):
        words.check(symbols, 'xe2s-111')


def test_a_word_listed_absent_for_its_body_is_skipped_only_there(monkeypatch):
    monkeypatch.setitem(words.ABSENT, 'x70-110', {'halation_last_status': 'halation not built'})
    symbols = {key: value for key, value in ALL.items() if key != 'halation_last_status'}
    assert 'halation_last_status' not in words.check(symbols, 'x70-110')
    with pytest.raises(words.MissingWords, match='halation_last_status'):
        words.check(symbols, 'xe2s-111')


def test_the_report_words_are_required():
    assert {'report_phase', 'report_error'} <= set(words.REQUIRED)
