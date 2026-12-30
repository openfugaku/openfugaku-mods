"""Film icon artwork after each native pack change, without forcing stock menus."""
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import SETTINGS, card_files
from . import icon_packs as icons


if icons.ICON_PACKS:
    @card_files({SETTINGS: b'{"films":{"hidden":[]},"film_icons":{"pack":"stock"}}\n'})
    @walkthrough('Choose every FILM ICONS pack', role='hero', hero=ref(menu='film_icons_item'))
    def film_icons(camera, guide):
        icons.wait_pack(camera, 0)
        # The packs' blobs are built once and kept until teardown, as stock's
        # drawn objects key on their addresses. Build them before the menu
        # sessions so the session heap check does not read a cache as a leak.
        from emulator.testbed.guest_calls import guest_call
        with guide.fixture('Build every film icon pack'):
            for pack in (1, 2, 0):
                assert guest_call(camera.board, camera.symbols['film_icon_pack_select'], pack) == 0
        for pack in (1, 2, 0):
            icons._choose_pack(camera, guide, pack)

            def verify(camera, guide, pack=pack):
                camera.return_to_shooting()
                camera.set_display_level('standard')
                with guide.step(f'{icons.LABELS[pack]} film icons in shooting view'):
                    assert camera.word(camera.symbols['film_icon_pack_active']) == pack
                # Read the actual drawn REC icon object's data, not just the
                # setting or resource ID. This surface is not a stock menu.
                icons.check_surface(camera, guide, 'Shooting display: PROVIA', pack, need=('provia',))
            camera.verify_option('film_icons_item', pack, verify)
