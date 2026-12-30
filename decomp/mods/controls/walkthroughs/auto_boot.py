"""A saved FLASH mapping owns the Auto lever from the first stock mode read."""

from fujimod.emulator.processor import InstructionAction
from fujimod.walkthroughs import ref, walkthrough
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs
from tools.raw_exposure.remote import connect_controls
from tools.walkthroughs.applicability import needs
from tools.walkthroughs.fixtures import settings_loaded
from ._menu import choose, new_style, position_path
from .auto import ITEM, _lever
from .controls import STOCK_ACTIONS, _choose, _option
from .picker import choose_row
from tools.walkthroughs import saved_settings


LEVER = 'auto_mode_selector_lever'
# X70 1.10 UI_SETP_FLASH option keys and ui_input_settings enums.
FORCED = ('1', 2)
SUPPRESSED = ('2', 6)
PASM_MODES = (33, 34, 35, 36)


def _choose_flash_position(camera, guide, notch, choice, description):
    index = next(index for index, value in enumerate(STOCK_ACTIONS['flash']['values'])
                 if value['name'] == choice)
    if new_style(camera):
        with guide.step(description):
            choose(camera, position_path(camera, ITEM, LEVER, notch), index)
    else:
        camera.open_menu_item(ITEM)
        choose_row(camera, guide, f'bindings_position_{notch}', index, description)


def _power_cycle(camera, guide, position):
    first_stock_mode = []

    def prepare(board):
        # The ordinary walkthrough restores positions after REC. The report
        # requires the switch contact to be set before the cold boot starts.
        connect_controls(board)
        board.session.set_position(LEVER, position)
        # X70 1.10: 0x901730 is the next instruction after ui_init_record_state
        # writes frame_policy.field_e348. Bit 30 of mode_flags[8] is raw AUTO.
        frame_policy = camera.symbols['frame_policy']
        def observe(cpu, core, pc):
            raw = int.from_bytes(board.read_memory(frame_policy + 0xc538, 4, core), 'little')
            selected = int.from_bytes(board.read_memory(frame_policy + 0xe348, 4, core), 'little')
            first_stock_mode.append((bool(raw & (1 << 30)), selected))
            board.instruction_points(core, [])
            board.instruction_observer = None
            return InstructionAction.CONTINUE

        board.instruction_observer = observe
        board.instruction_points(0, [0x901730])

    with guide.fixture(f'Turn POWER off and on with the lever held at {position.upper()}'):
        camera.power_cycle(after_power_off=prepare)
    assert first_stock_mode == [(position == 'AUTO', 1)], first_stock_mode
    assert camera.control_position(LEVER) == position


def _saved_flash(camera):
    document = saved_settings.saved(camera)
    if not isinstance(document, dict):
        return None
    try:
        mapping = document['controls']['dial'][LEVER]
        if mapping['action'] == 'flash' and len(mapping['positions']) == 2:
            return mapping['positions']
    except KeyError:
        return None


@needs(ref(menu=ITEM))
@walkthrough('Assign FLASH MODE without editing the Auto lever positions', role='test')
def save_flash_defaults(camera, guide):
    _choose(camera, guide, ITEM, _option('flash'))
    camera.return_to_shooting()
    camera.wait_until(lambda: _saved_flash(camera), 'the flash lever saved to the SD card', seconds=15)


@walkthrough('Restart and use FLASH MODE with the default positions', start_from=save_flash_defaults,
             role='test', feature='unlocked_controls')
def flash_default_cold_boot(camera, guide):
    flash_mode = camera.symbols['ui_input_settings'] + 0x18
    positions = _saved_flash(camera)
    controls = StockInputs(camera.catalog.firmware_id).profile['binding_controls']
    lever_notch = camera.symbols['fujimod_binding_notch'] + 4 * controls.index(LEVER)
    detents = [position['id'] for position in camera.control_positions(LEVER)]

    def move(position, description):
        # Wait for the native key filter to consume the physical edge. An
        # unavailable flash choice can be rejected after the edge is consumed.
        with guide.step(description):
            _lever(camera, guide, position, lambda: camera.word(lever_notch) == detents.index(position))

    if camera.control_position(LEVER) != 'AUTO':
        move('AUTO', 'Move to AUTO before power-off')
    _power_cycle(camera, guide, 'AUTO')
    settings_loaded(camera, 'fujimod_bindings_settings')
    modes = [camera.word(flash_mode)]

    for position in ('manual', 'AUTO'):
        move(position, f'Move the lever to {position.upper()} in live view')
        modes.append(camera.word(flash_mode))

    assert (positions, modes) == ([FORCED[0], SUPPRESSED[0]], [FORCED[1], SUPPRESSED[1], FORCED[1]]), (
        f'Saved positions {positions}; native flash modes at boot, MANUAL, and AUTO: {modes}'
    )


@needs(ref(menu=ITEM))
@walkthrough('Save FORCED and SUPPRESSED FLASH on the Auto lever')
def save_flash_mapping(camera, guide):
    _choose(camera, guide, ITEM, _option('flash'))
    _choose_flash_position(camera, guide, 0, FORCED[0], 'Assign FORCED FLASH to AUTO')
    _choose_flash_position(camera, guide, 1, SUPPRESSED[0], 'Assign SUPPRESSED FLASH to MANUAL')
    camera.return_to_shooting()

    camera.wait_until(lambda: _saved_flash(camera) == [FORCED[0], SUPPRESSED[0]],
                      'the exact lever mapping saved to the SD card', seconds=15)


@walkthrough('Cold boot at AUTO with the lever assigned to FLASH', start_from=save_flash_mapping,
             role='test', feature='unlocked_controls')
def flash_cold_boot(camera, guide):
    input_settings = camera.symbols['ui_input_settings']

    def assert_pasm():
        assert camera.word(input_settings + 8) == 0, 'stock Auto is active'
        assert camera.word(input_settings) in PASM_MODES, camera.word(input_settings)

    def flash_is(choice):
        return camera.word(input_settings + 0x18) == choice[1]

    if camera.control_position(LEVER) != 'AUTO':
        with guide.step('Move to AUTO before power-off'):
            _lever(camera, guide, 'AUTO', lambda: flash_is(FORCED))
    _power_cycle(camera, guide, 'AUTO')
    settings_loaded(camera, 'fujimod_bindings_settings')
    with guide.step('Power on at AUTO in P/S/A/M with FORCED FLASH'):
        assert_pasm()
        assert flash_is(FORCED), camera.word(input_settings + 0x18)

    for position, choice in (('manual', SUPPRESSED), ('AUTO', FORCED)):
        with guide.step(f'Move the lever to {position.upper()} and change flash'):
            _lever(camera, guide, position, lambda: flash_is(choice))
            assert_pasm()
            assert flash_is(choice)


@walkthrough('Cold boot at MANUAL with the lever assigned to FLASH', start_from=save_flash_mapping,
             role='test', feature='unlocked_controls')
def flash_manual_cold_boot(camera, guide):
    input_settings = camera.symbols['ui_input_settings']
    if camera.control_position(LEVER) != 'manual':
        with guide.step('Move to MANUAL before power-off'):
            _lever(camera, guide, 'manual', lambda: camera.word(input_settings + 0x18) == SUPPRESSED[1])
    _power_cycle(camera, guide, 'manual')
    settings_loaded(camera, 'fujimod_bindings_settings')
    with guide.step('Power on at MANUAL in P/S/A/M with SUPPRESSED FLASH'):
        assert camera.word(input_settings + 8) == 0
        assert camera.word(input_settings) in PASM_MODES
        assert camera.word(input_settings + 0x18) == SUPPRESSED[1]


@walkthrough('Return the Auto lever to DEFAULT and use the stock switch', start_from=save_flash_mapping,
             role='test', feature='unlocked_controls')
def flash_stock_handoff(camera, guide):
    input_settings = camera.symbols['ui_input_settings']
    if camera.control_position(LEVER) != 'AUTO':
        with guide.step('Move the remapped lever to AUTO'):
            _lever(camera, guide, 'AUTO', lambda: camera.word(input_settings + 0x18) == FORCED[1])
    assert camera.word(input_settings + 8) == 0

    _choose(camera, guide, ITEM, 0)
    camera.return_to_shooting()

    with guide.step('Move the stock lever to MANUAL'):
        _lever(camera, guide, 'manual', lambda: camera.word(input_settings + 8) == 0)
        assert camera.word(input_settings) in PASM_MODES
    with guide.fixture('Move the stock lever to AUTO'):
        _lever(camera, guide, 'AUTO', lambda: camera.word(input_settings + 8) == 1)
    _choose(camera, guide, ITEM, _option('flash'))
    camera.return_to_shooting()
    with guide.step('FLASH takes over with the lever still at AUTO'):
        camera.wait_until(lambda: camera.word(input_settings + 8) == 0,
                          'FLASH gives the held AUTO position to the remap')
        assert camera.word(input_settings) in PASM_MODES
        assert camera.control_position(LEVER) == 'AUTO'
