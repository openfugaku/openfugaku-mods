"""The declared mod text a camera shows in its current UI language.

A body whose image loads the language pack (decomp/mods/locales/README.md)
draws a declared label, and runtime text a mod marks with FM_N or FM_T, from
its locale's catalog, keyed as decomp/mods/lib/actions/fm_i18n.py keys it;
every other body, language and untranslated key shows the declared English.
Unmarked text a mod sets itself stays English.
"""
from functools import cache

from emulator.testbed.guest_calls import guest_call


@cache
def _locales(firmware_id):
    from decomp.mods.lib.actions.fm_i18n import delivers_pack, target_languages
    languages, _ = target_languages(firmware_id)
    return languages if languages and delivers_pack(firmware_id) else {}


@cache
def _catalogs():
    from decomp.mods.lib.actions.fm_i18n import locale_catalogs
    return locale_catalogs()


def shown_locale(camera):
    """The locale whose catalog the camera draws declared text from, or None
    for the declared English."""
    if 'FM_Text_setPack' not in camera.symbols:
        return None
    # FM_Text_language(): the stock UI language setting value plus one, 0 unknown.
    value = guest_call(camera.board, camera.symbols['FM_Text_language']) & 0xffffffff
    locale = _locales(camera.catalog.firmware_id).get(value - 1) if value else None
    return locale if locale in _catalogs() else None


def shown_text(locale, key, english):
    """`key`'s text as a camera showing `locale` (from shown_locale) draws it:
    its translation there, or the declared English."""
    if locale is None:
        return english
    return _catalogs()[locale].get(key) or english
