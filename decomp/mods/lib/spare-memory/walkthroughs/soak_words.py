"""The words the memory soak judges refusals and failures by. A soak that cannot read one of them would pass
without checking it, so every one must resolve in the build's symbols. A word that does not exist on a body (its mod
is not built there) is listed here by firmware and name, never skipped silently."""

# Last-shot statuses that mean the pass's working memory was refused.
REFUSED_STATUS = {
    'color_chrome_last_status': 7,
    'smooth_skin_last_status': 7,
    'halation_last_status': 7,
    'light_leaks_last_status': 5,
}
# Counters any increase of which is a refusal.
REFUSAL_COUNTERS = ('x70_effect_arena_failed', 'x70_effect_arena_refusals', 'resident_failed',
                    'film_tables_missing', 'FM_FocalRenderer_glyphsRefused')
# bug-report's phase and result: a failed report, or one that ends in -12, is a refusal.
REPORT_WORDS = ('report_phase', 'report_error')
REQUIRED = (*REFUSAL_COUNTERS, *REFUSED_STATUS, *REPORT_WORDS)

# {firmware id: {word: why it does not exist there}}. Every soak body has all of them today.
ABSENT = {}


class MissingWords(AssertionError):
    pass


def check(symbols, firmware):
    """Raises MissingWords for a required word the build does not define and the body does not list as absent."""
    absent = ABSENT.get(firmware, {})
    missing = [name for name in REQUIRED if name not in symbols and name not in absent]
    if missing:
        raise MissingWords(f'{firmware}: the soak cannot read {", ".join(missing)}; '
                           'list a word that does not exist on this body in soak_words.ABSENT')
    return [name for name in REQUIRED if name not in absent]
