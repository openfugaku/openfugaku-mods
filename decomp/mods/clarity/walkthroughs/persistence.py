"""CLARITY survives native POWER shutdown and a cold boot with the same SD
and NAND media."""

from decomp.mods.lib.settings.runtime_layout import COUNT_OFFSET, MAX_FILES
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.framing.outcomes import apply_menu_choice
from tools.walkthroughs import saved_settings

VALUES = tuple(range(5, -6, -1))  # clarity.c clarity_choices, top to bottom


def _section(camera):
    return saved_settings.section(camera, 'clarity')


def _value(camera):
    value = camera.word(camera.symbols['clarity_value'])
    return value - (1 << 32) if value >> 31 else value


def _choice(camera, guide, item, index, label):
    row = ref(menu=item)
    camera.select_menu_item(row)
    camera.open_menu_item(row)
    # The X100T places the popup's cursor on the current value a moment after it opens.
    # The X100T places the popup's cursor on the current value a moment after it opens.
    camera.advance(500_000_000)
    with guide.step(f'Read {label} after restarting'):
        assert camera.menu()['selected_item']['value'] == index
    camera.press('menu')


def _cycle(camera, guide, value):
    label = f'{value:+d}' if value else '0'
    apply_menu_choice(camera, guide, 'clarity_item', VALUES.index(value), label)
    # 0 is an all-default section: {} or omitted (lib/settings).
    saved = ({'value': value},) if value else ({}, None)
    camera.wait_until(lambda: _section(camera) in saved, f'CLARITY {label} saved', seconds=10)
    camera.return_to_shooting()
    with guide.fixture('Turn POWER off, then cold boot with the same SD and NAND media'):
        camera.power_cycle()
    camera.wait_until(lambda: _value(camera) == value, 'restore CLARITY', seconds=15)
    _choice(camera, guide, 'clarity_item', VALUES.index(value), label)
    assert _section(camera) in saved
    camera.return_to_shooting()


# One power cycle per guide: two in one exceeded the 60 CPU-s cap on the X30,
# whose cold boot costs more.
@walkthrough('Keep CLARITY after turning the camera off and on')
def power_cycle(camera, guide):
    owners = camera.word(camera.symbols['x70_settings_runtime'] + COUNT_OFFSET)
    guide.report['settings_owners'] = owners
    assert 0 < owners <= MAX_FILES, owners
    _cycle(camera, guide, -4)


@walkthrough('Keep CLARITY 0 after turning the camera off and on', start_from=power_cycle)
def power_cycle_zero(camera, guide):
    _cycle(camera, guide, 0)
