"""A community build shows its publisher's username, whatever letters it has."""
import ctypes
import json
from pathlib import Path
import shutil
import subprocess

import pytest

from decomp.mods.fujimod import gen_build_info, gen_rle_assets, render_assets
from decomp.mods.fujimod.footer_layout import text_width

HERE = Path(__file__).resolve().parents[1]
GLYPHS = {g['ch']: g for g in json.loads((HERE / 'assets/glyphs.json').read_text())['glyphs']}
BASELINES = json.loads((HERE / 'assets/baselines.json').read_text())
USERNAME_CHARACTERS = 'abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-@'


def build_info_source(monkeypatch, builder, firmware=None):
    monkeypatch.setenv('FUJIMOD_SHA', 'abc1234')
    monkeypatch.setenv('FUJIMOD_DATE', '2026-12-24')
    monkeypatch.delenv('FUJIMOD_VERSION', raising=False)
    monkeypatch.setenv('FUJIMOD_BUILDER', builder)
    return gen_build_info.source(gen_build_info.build_info('X70', '1.10'), GLYPHS, 110, BASELINES, (), firmware)


def test_the_font_draws_every_github_username():
    assert set(USERNAME_CHARACTERS) <= set(GLYPHS)


def test_every_letter_looks_different():
    drawn = {}
    for ch in render_assets.FONT:
        drawn.setdefault(tuple(render_assets.glyph_rows(ch)), []).append(ch)
    assert [same for same in drawn.values() if len(same) > 1] == []


def test_the_version_and_username_are_centered_on_the_word(monkeypatch):
    source = build_info_source(monkeypatch, 'MariMul')
    assert 'fujimod_live_brand_at = {5, 14}' in source             # caps on rows 14..35
    assert 'fujimod_live_version = {129, 8, ' in source            # first caps from row 8
    assert 'fujimod_live_builder = {129, 28, "@MariMul"}' in source    # last caps to row 41


def test_the_username_is_under_the_word_where_nothing_fits_beside_it(monkeypatch):
    source = build_info_source(monkeypatch, 'MariMul', 'xt4-212')
    assert 'fujimod_live_builder = {5, 52, "@MariMul"}' in source   # down to row 69 of the 72 shown
    assert 'fujimod_live_version = {5, 72, ' in source
    official = build_info_source(monkeypatch, '', 'xt4-212')
    assert 'fujimod_live_version = {5, 52, ' in official


def test_the_username_is_under_the_version_and_replaces_the_repository(monkeypatch):
    source = build_info_source(monkeypatch, 'MariMul')
    assert source.count('"@MariMul"') == 3      # live view and both footer sides
    assert 'github.com/openfugaku' not in source


def test_other_builds_name_nobody(monkeypatch):
    source = build_info_source(monkeypatch, '')
    assert 'fujimod_live_version = {129, 22, ' in source           # on the word's baseline
    assert 'fujimod_live_builder = {129, 28, ""}' in source
    assert source.count('github.com/openfugaku') == 2


@pytest.mark.parametrize('firmware', [None, 'xt4-212'])
def test_the_longest_username_fits_on_the_screen(firmware):
    widest = max((ch for ch in USERNAME_CHARACTERS if ch != '@'), key=lambda ch: GLYPHS[ch]['advance'])
    text = '@' + widest * 39
    _, (x, _) = gen_build_info.live_lines(110, BASELINES['brand'], BASELINES['detail'], firmware)
    assert x + text_width(text, GLYPHS) <= 720
    footer = gen_build_info.layout([300, text_width(text, GLYPHS)], 110, BASELINES['brand'], BASELINES['detail'])
    assert footer['brand'][0] >= 0


def test_a_build_ships_only_the_username_letters_it_shows(monkeypatch):
    def shipped(name):
        monkeypatch.setenv('FUJIMOD_BUILDER', name)
        return {glyph['ch'] for glyph in gen_rle_assets.shown_glyphs()}
    official = shipped('')
    assert not official & set(render_assets.USERNAME_ONLY)
    assert shipped('MariMul') == official
    assert shipped('Zoe-KJ') == official | set('ZKJ')
    assert len(list(gen_rle_assets.images())) == 1 + len(official) + 3


def test_only_a_saved_choice_overrides_an_overlay_that_starts_on(tmp_path):
    source, library = tmp_path / 'saved.c', tmp_path / 'saved.so'
    source.write_text('#include "build_overlay_saved.h"\n'
                      'int saved(const char *text, int length) { return overlay_saved(text, length); }\n')
    subprocess.run([shutil.which('cc') or 'cc', '-shared', '-fPIC', f'-I{HERE}', str(source), '-o', str(library)],
                   check=True)
    saved = ctypes.CDLL(str(library)).saved
    for text, expected in ((b'{}', 0), (b'{"overlay_rendering":"off"}', 0),
                           (b'{"build_overlay":false}', 1), (b'{"build_overlay":true}', 1)):
        assert saved(text, len(text)) == expected, text
    assert saved(b'{"build_overlay":false}', 10) == 0      # never reads past the section
