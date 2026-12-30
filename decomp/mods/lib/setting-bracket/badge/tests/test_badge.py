"""badge.generated.c is a fresh generation of badge.svg, which stays in stock's badge cell."""
from decomp.mods.lib.setting_bracket.badge import generate


def test_the_generated_badges_are_current():
    items = generate.artwork()             # also checks the stock badge cell
    assert [name for name, _ in items] == ['FM_SettingBracket_badge', 'FM_SettingBracket_badgeCell']
    assert generate.OUTPUT.read_text() == generate.generated_source(items)
