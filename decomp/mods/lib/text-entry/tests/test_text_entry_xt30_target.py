"""text-entry builds the same shared XP4 sources for X-T30 2.01 as for X-T3 5.11."""

from decomp.tools import mod_xp4

SOURCES = ['text_entry.c', 'layouts.c', 'editing.c']


def test_xt30_201_reuses_the_shared_xp4_sources():
    resolved = mod_xp4.resolve_libraries([dict(libs=['text-entry'])], 'xt30-201')
    entry = resolved['text-entry']
    assert entry['sources'] == SOURCES
    assert entry['libs'] == ['libc']


def test_xt30_201_and_xt3_511_resolve_the_same_graph():
    xt3 = mod_xp4.resolve_libraries([dict(libs=['text-entry'])], 'xt3-511')
    xt30 = mod_xp4.resolve_libraries([dict(libs=['text-entry'])], 'xt30-201')
    assert set(xt30) == set(xt3)
    for name in xt3:
        assert xt30[name]['sources'] == xt3[name]['sources']
        assert xt30[name]['libs'] == xt3[name]['libs']
