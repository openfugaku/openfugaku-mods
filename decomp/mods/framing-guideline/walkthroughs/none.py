"""NONE shares the stock display checkbox in both guideline pickers."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.framing.function import open_function
from tools.walkthroughs.framing.outcomes import GUIDELINES
from .framing_guideline import (
    assert_guideline_preview, assert_no_guideline, display_framing_guideline,
    framing, guideline_fn_ready, live_guideline_enabled,
)


def selected_type(camera):
    # Stock UI_SETP_OSD_FRAME in profile zero. X-E2's getter case 0x8a6914
    # loads profile +0x69 at 0x8a6930 and extracts bits 5..6 at 0x8a6934.
    # X-E2S: setting 0xe5 -> case 0x8a67f8 loads +0x69 of 0xcbd040 at 0x8a6814
    # and extracts bits 5..6.
    # X100T: setting 0xe2 -> ui_profile_setting_read 0x8a35b8 reads the whole
    # byte 0xc97bb1 + profile * 0x1710, as the X70 reads 0xc9bffa.
    # NONE must preserve both the stock type and the custom shape_guide.
    fields = {'x70-110': (0xc9bffa, 0, 0xff),
              'x100t-111': (0xc97bb1, 0, 0xff),
              'xe2-411': (0xcb6809, 5, 3),
              'xe2s-111': (0xcbd040 + 0x69, 5, 3)}
    address, shift, mask = fields[camera.catalog.firmware_id]
    stock_type = (camera.board.read_memory(address, 1, 0)[0] >> shift) & mask
    return camera.word('shape_guide'), stock_type


def checkbox(camera):
    return int(not live_guideline_enabled(camera))


@walkthrough('Prepare a retained guide for NONE checks',
             start_from=guideline_fn_ready, role='test', feature='framing_guideline')
def none_ready(camera, guide):
    with guide.step('Press Fn'):
        open_function(camera, 'shape_guideline_item')
    with guide.step('Choose GOLDEN SPIRAL - TOP RIGHT'):
        current = camera.menu()['selected_item']['value']
        for _ in range(8 - current):
            camera.dial(1)
        assert camera.menu()['selected_item']['value'] == 8
    camera.press('menu')
    def verify(camera, guide):
        camera.return_to_shooting()
        with guide.step('GOLDEN SPIRAL - TOP RIGHT shooting view'):
            assert checkbox(camera) == 0
            assert camera.word('shape_guide') == 8
        assert_guideline_preview(camera, guide, 7)
    camera.verify_option('shape_guideline_item', 8, verify)


def _none_case(surface):
    owner = 'shape_guideline_item' if surface == 'Fn' else 'shape_guideline_setup_item'

    def open_picker(camera, guide):
        if surface == 'Fn':
            with guide.step('Press Fn'):
                open_function(camera, 'shape_guideline_item')
        else:
            with guide.step(t'Choose {framing.path()}'):
                camera.select_menu_item(framing)
            camera.open_menu_item(framing)

    def choose(camera, guide, choice):
        label = 'NONE' if not choice else GUIDELINES[choice - 1]
        with guide.step(f'Choose {label}'):
            current = camera.menu()['selected_item']['value']
            # Step until the choice is selected: the X100T's Fn picker can let
            # its first dial step go while it settles.
            for _ in range(2 * abs(choice - current) + 2):
                value = camera.menu()['selected_item']['value']
                if value == choice:
                    break
                if surface == 'Fn':
                    camera.dial(1 if choice > value else -1)
                else:
                    camera.press('down' if choice > value else 'up', navigation=True)
            assert camera.menu()['selected_item']['value'] == choice

    def applied(camera, guide, choice, expected_type):
        camera.return_to_shooting()
        with guide.step(('NONE' if not choice else GUIDELINES[choice - 1]) + ' shooting view'):
            assert checkbox(camera) == (0 if choice else 1)
            assert selected_type(camera) == expected_type
        if choice:
            assert_guideline_preview(camera, guide, choice - 1)
        else:
            assert_no_guideline(camera, guide)

    @walkthrough(f'Use NONE and enable a guide from off through {surface}',
                 start_from=none_ready, role='test', feature='framing_guideline')
    def none(camera, guide):
        chosen = selected_type(camera)
        assert checkbox(camera) == 0 and chosen[0] == 8
        open_picker(camera, guide)
        choose(camera, guide, 0)
        if surface == 'Fn':
            assert_no_guideline(camera, guide)
            assert checkbox(camera) == 0
            assert selected_type(camera) == chosen
            with guide.step('Cancel the NONE preview'):
                camera.press('back')
                camera.return_to_shooting()
            assert checkbox(camera) == 0
            assert selected_type(camera) == chosen
            open_picker(camera, guide)
            choose(camera, guide, 0)
        camera.press('menu')
        camera.verify_option(owner, 0, lambda camera, guide: applied(camera, guide, 0, chosen))

        open_picker(camera, guide)
        assert camera.menu()['selected_item']['value'] == 0
        choose(camera, guide, 8)
        if surface == 'Fn':
            assert_guideline_preview(camera, guide, 7)
            assert checkbox(camera) == 1
        camera.press('menu')
        camera.verify_option(owner, 8, lambda camera, guide: applied(camera, guide, 8, chosen))

    @walkthrough(f'Open {surface} on NONE after disabling the stock checkbox',
                 start_from=none, role='test', feature='framing_guideline')
    def checkbox_none(camera, guide):
        chosen = selected_type(camera)
        assert checkbox(camera) == 0 and chosen[0] == 8
        # Changing the existing checkbox independently also selects NONE.
        with guide.step(t'Choose {display_framing_guideline.path()}'):
            camera.select_menu_item(display_framing_guideline)
        camera.press('menu')
        assert checkbox(camera) == 1
        camera.return_to_shooting()
        open_picker(camera, guide)
        assert camera.menu()['selected_item']['value'] == 0
        assert selected_type(camera) == chosen
        camera.press('back')
        camera.return_to_shooting()
        assert checkbox(camera) == 1
        assert selected_type(camera) == chosen

    none.walkthrough_factory = True
    checkbox_none.walkthrough_factory = True
    return none, checkbox_none


fn_none, fn_checkbox_none = _none_case('Fn')
screen_setup_none, screen_setup_checkbox_none = _none_case('SCREEN SET-UP')
