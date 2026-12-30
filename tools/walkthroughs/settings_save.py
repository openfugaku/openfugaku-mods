"""Wait for native settings owners to load, or to save their current revision."""
from tools.emulator.prepare.card import CardBusy

# struct x70_settings_file (lib/settings/include/x70_settings.h): eight
# words, the fifteen-word x70_settings_io, then revision, requested,
# completed and failed.
LOADS = 8*4 + 5*4
LAST_ERROR = 8*4 + 8*4
REVISION = 8*4 + 15*4
COMPLETED = REVISION + 8
FAILED = REVISION + 12


def wait_loaded(camera, *, seconds=10):
    """Wait until every settings owner this image links has read its section from the SD card.

    lib/settings reads the documents a few seconds after REC is drawn, and only while no menu is
    open. A menu opened before that shows every choice of a setting it saves as unavailable."""
    owners = [camera.word(address) for name, address in camera.symbols.items()
              if name.startswith('xpp_settings_entry_')]
    signed = lambda value: value - (1 << 32) if value >> 31 else value
    camera.wait_until(lambda: all(camera.word(owner + LOADS) or signed(camera.word(owner + LAST_ERROR)) < 0
                                  for owner in owners),
                      'the settings to load from the SD card', seconds=seconds)


def wait_saved(camera, symbol, persisted, description, *, seconds=10):
    """Wait until `symbol`'s owner saved its current revision and
    `persisted()` reads the expected document from the SD card."""
    settings = camera.symbols[symbol]
    revision = camera.word(settings + REVISION)
    assert revision, f'{symbol} has no edit to save'

    def ready():
        assert camera.word(settings + FAILED) < revision, f'{description}: save failed'
        if camera.word(settings + COMPLETED) < revision:
            return False
        try:
            return persisted()
        except CardBusy:
            return False

    try:
        camera.wait_until(ready, description, seconds=seconds)
    except TimeoutError as error:
        # lib/settings writes only while no menu, chooser or popup is open
        # (settings.c idle()), so a wait inside a menu never sees its save.
        if camera.menu_is_open():
            raise AssertionError(f'{description}: a menu is still open, and lib/settings saves only '
                                 'after it closes; return to shooting before waiting') from error
        raise
