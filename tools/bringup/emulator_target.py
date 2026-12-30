"""Emulator-only ff80 transport bootstrap with explicit, firmware-specific execution recipes."""
from contextlib import asynccontextmanager
from dataclasses import dataclass, asdict, replace
import hashlib
import json
import sys
from types import SimpleNamespace
from unittest.mock import patch

from tools import catalog_records

from .remote import SessionTransport
from .state_value import read_field


@dataclass(frozen=True)
class UpdaterInputs:
    """Stock SD updater inputs after power-on, checked on this firmware's strict board.

    ``keys`` answer the FIRMWARE UPGRADE dialogs in order. ``battery`` is an
    explicit (ADC channel, sample) fixture the stock battery classifier reads
    as fully charged; the updater refuses any lower level. On a body whose
    battery voltage is a power-controller register (``battery_source``
    'power-controller'), ``battery`` is (register, value) and
    ``power_registers`` are the further (register, value) pairs a charged,
    reporting battery needs.
    """
    keys: tuple[str, ...]
    battery: tuple[int, int]
    battery_source: str = 'adc'
    power_registers: tuple[tuple[int, int], ...] = ()


@dataclass(frozen=True)
class ExecutionRecipe:
    option_overlay_id: str
    boot_instructions: int
    configuration_id: str
    overlays: tuple[str, ...]
    # The recipe's checked USB transport, named in run records: the overlay of
    # its connected-cable run, or the service transport its body's board provides.
    usb_transport_id: str | None = None
    persistence_template: str | None = None
    private_options: bool = False
    private_overlays: tuple[str, ...] = ()
    transport_overlays: tuple[str, ...] = ()
    still_option_overlay_id: str | None = None
    ordinary_still_option_overlay_id: str | None = None
    movie_option_overlay_id: str | None = None
    updater: UpdaterInputs | None = None
    # Applied only when the recipe prepares a browser camera, after `overlays`.
    browser_overlays: tuple[str, ...] = ()
    private_browser_overlays: tuple[str, ...] = ()
    # Repository path of the FujiMod lens part mounted for mod image boots, and for
    # stock boots that ask for it (the stock focus walkthrough).
    lens: str | None = None
    # Instructions a walkthrough waits for the live view's scene to show.
    render_instructions: int = 400_000_000
    # CPU seconds one walkthrough may take (tools/walkthroughs/__main__.py
    # catalog_time_limit); None uses the shared 60 s default. A body whose
    # guides do many verified SD replaces (recipes/edit) declares more.
    walkthrough_cpu_seconds: int | None = None
    # Instructions an SD card image boot (a walkthrough's) may take to reach REC,
    # when it differs from `boot_instructions`, the ff80 boot's budget.
    image_boot_instructions: int | None = None

    @property
    def image_budget(self):
        return self.boot_instructions if self.image_boot_instructions is None else self.image_boot_instructions


# The stock SD updater asks the same five questions on most EXR II bodies: BODY,
# OK/CANCEL, UP to OK, OK, YES. ADC5 = 680 is BATT_STS_FULL against the body
# calibration's 656/612/560 levels; the shared 640 reads HALF. Each body's stage
# is the receipt that its own updater answers these.
EXR2_UPDATER = UpdaterInputs(('EXE_M', 'EXE_M', 'UP', 'EXE_M', 'EXE_M'), (5, 680))
# The X100T 1.11 updater asks fewer questions: after the first OK its OK/CANCEL
# choice is a horizontal selector that opens on CANCEL, so LEFT moves to OK
# and OK confirms it (EXE there cancels the upgrade); the last OK answers the
# final FIRMWARE UPGRADE "OK YES / BACK CANCEL" confirmation.
X100T_UPDATER = UpdaterInputs(('EXE_M', 'LEFT', 'EXE_M', 'EXE_M'), (5, 680))

RECIPES = {
    'x70-110': ExecutionRecipe('x70-110-recorded-rec',75_000_000,
        'x70-110-rec', (), 'x70-110-browser-usb',
        'tools/bringup/shutdown_recipes/x70-110-rec-shutdown.json',
        private_options=True, private_overlays=('x70-110-browser-usb-inputs',)),
    **{fid: ExecutionRecipe('xm1-rec-ui',300_000_000,
        # X-M1's camera run is its construction; the host factory boots its driver run.
        fid+'-driver' if fid == 'xm1-150' else fid, (), fid+'-browser-usb',
        'tools/bringup/recipes/xm1-150-rehearsal.json',
        # X-M1's default body profile has no USB service; its named transport
        # overlay supplies the connected cable the ff80 menu proof needs.
        transport_overlays=((fid+'-browser-usb',) if fid == 'xm1-150' else ()),
        updater=EXR2_UPDATER)
       for fid in ('xm1-150','xa1-150','xa2-130')},

    **{fid: ExecutionRecipe('xe2s-rec-discovery',300_000_000,
        # Their camera runs are their constructions; the host factory boots their driver runs.
        fid+'-driver', (), fid+'-browser-usb',
        f'tools/bringup/shutdown_recipes/{fid}-rec-shutdown.json',
        private_overlays=(fid+'-browser-usb-inputs',),
        still_option_overlay_id=fid+'-still-capture-inputs' if fid in ('xe2-411','xe2s-111') else None,
        # X-E2S still capture supplies no face results, so it is the ordinary still input.
        ordinary_still_option_overlay_id={'xe2-411': 'xe2-411-ordinary-still-inputs',
                                          'xe2s-111': 'xe2s-111-still-capture-inputs'}.get(fid),
        lens=catalog_records.record_relative('part', 'xf23mmf1.4-r-lens') if fid in ('xe2-411','xe2s-111') else None,
        movie_option_overlay_id='xe2s-111-movie-recording-inputs' if fid == 'xe2s-111' else None,
        # BODY, OK/CANCEL, UP to OK, OK, YES. ADC5=680 is BATT_STS_FULL against the
        # profile calibration's 656/612/560 levels; the shared 640 reads HALF.
        updater=EXR2_UPDATER)
       for fid in ('xe2-411','xe2s-111','xt10-131')},
    # The stock SD-card boot reaches REC at 594_043_505 instructions (measured
    # 2026-11-18), 1% under the shared 600 M floor, so it keeps its own budget.
    'x100t-111': ExecutionRecipe('x100t-rec-discovery',700_000_000,
        'x100t-111', (), 'x100t-service-transports',
        'tools/bringup/shutdown_recipes/x100t-111-rec-shutdown.json',
        private_overlays=('x100t-111-browser-usb-inputs',),
        browser_overlays=('x100t-111-browser-camera',),
        # The walkthrough boot's own frames: sensor-timed frames stall X100T capture.
        still_option_overlay_id='x100t-111-still-capture-inputs',
        ordinary_still_option_overlay_id='x100t-111-still-capture-inputs',
        movie_option_overlay_id='x100t-111-movie-recording-inputs',
        # recipes/edit edits many rows, each two verified SD replaces; the
        # shared 60 s walkthrough budget is too small.
        walkthrough_cpu_seconds=120,
        updater=X100T_UPDATER),
    # The SD-card boot reaches REC at 627_050_970 instructions with the section
    # reader taking its sections from the card, so it needs more than the 600 M
    # shared floor its REC proof does not.
    'x30-103': ExecutionRecipe('x30-rec-discovery',700_000_000,
        'x30-103', (), 'x30-service-transports',
        'tools/bringup/shutdown_recipes/x30-103-rec-shutdown.json',
        private_browser_overlays=('x30-103-browser-camera-inputs',),
        still_option_overlay_id='x30-103-still-capture-inputs',
        ordinary_still_option_overlay_id='x30-103-still-capture-inputs',
        updater=EXR2_UPDATER),
    # SD-card boot reaches REC at 736_141_700 instructions (measured 2026-11-12).
    'xt1-552': ExecutionRecipe('xt1-rec-discovery',800_000_000,
        'xt1-552', (), 'xt1-service-transports',
        private_browser_overlays=('xt1-552-browser-camera-inputs',),
        transport_overlays=('xt1-552-browser-usb',), updater=EXR2_UPDATER),
    **{fid: ExecutionRecipe('xq-rec-ui',500_000_000,
        fid, (), fid+'-browser-usb',
        f'tools/bringup/shutdown_recipes/{fid}-rec-shutdown.json')
       for fid in ('xq1-121','xq2-101')},
    'x100s-121': ExecutionRecipe('x100s-rec',300_000_000,
        'x100s-121', (), 'x100s-121-browser-usb',
        'tools/bringup/recipes/xm1-150-rehearsal.json'),
    'x20-103': ExecutionRecipe('x20-rec',350_000_000,
        'x20-103', (), 'x20-103-browser-usb',
        'tools/bringup/shutdown_recipes/x20-103-rec-shutdown.json'),
    'xa3-222': ExecutionRecipe('xa3-222-rec-discovery',400_000_000,
        'xa3-222', (), 'xa3-222-browser-usb'),
}
# The X-E2 and X-E2S live views are their sensor's, so they show the scene only
# once stock's AE leaves its minimum exposure. Measured on the X-E2S after an
# image boot (default scene, welcome-sheet show_welcome): the exposure stays at
# its minimum for 186 frames (3.4 s virtual) from the scene's publication, so the
# scene shows about 410 M instructions after the boot reaches REC, against the
# 400 M every other body gets. Its image boot itself takes between 350 M and 450 M.
# The ff80 boot keeps the 300 M budget: it holds the USB cable detached until
# that budget ends, and without the cable the stock X-E2S releases its power hold
# (FFF88084 bit 0) at 418 M instructions, before the strict boot observes REC.
RECIPES['xe2-411'] = replace(RECIPES['xe2-411'], render_instructions=600_000_000)
RECIPES['xe2s-111'] = replace(RECIPES['xe2s-111'], image_boot_instructions=600_000_000,
                              render_instructions=600_000_000)
# The X-T10's CONTROLS page takes about 440 M instructions to finish its frame
# after ISO is chosen for a lower row (measured 2026-12-29, AE-L and AF-L guides).
RECIPES['xt10-131'] = replace(RECIPES['xt10-131'], render_instructions=600_000_000)


@dataclass(frozen=True)
class ApplicationRecipe:
    """A Rust application board from its configuration and a generated user profile."""
    boot_instructions: int
    storage_profile: str | None
    camera_settings: tuple[tuple[str, str], ...]
    # Instruction budget of the ff80 menu proof after REC (application_menu).
    # Exact execution counts both cores' instructions while guest time
    # advances in parallel, so the budget is measured per body.
    menu_instructions: int = 1_000_000_000
    configuration_id: str | None = None
    # Scanned-out layers the REC screen holds once the firmware has drawn it (video
    # plus OSD planes); the stage waits for this many before it settles.
    rec_layers: int = 1
    # How long the menu proof holds an injected ff80 key or a GPIO key contact before releasing it.
    key_hold_seconds: float = .005
    # Guest seconds each XP5 ff80 key or GPIO key waits before it is sent, and the one wait before the
    # first key of a closed REC visit (application_menu's X-T5 values when None). A key sent while the
    # menu is still being drawn is dropped, so the gap must exceed the body's menu draw time.
    key_gap_seconds: float | None = None
    # Guest words the stock key handler requires to read zero before it acts on a key: the UI's
    # outstanding request tokens. With these, each ff80 key of the menu proof waits until they read
    # zero instead of waiting key_gap_seconds (application_menu.press).
    key_ready_words: tuple[int, ...] = ()
    remote_ready_seconds: float | None = None
    return_to_rec_after_identity: bool = False
    # Delay before each screenshot. On the X100F a menu can still be
    # painting the previous page after three guest seconds. Give the
    # bounded NAME retries time to see two complete, identical frames.
    capture_delay_seconds: float = .15
    # 'armv7a' builds RustApplicationBoard from a generated user profile. 'xpp' uses the
    # X-Processor Pro graph for devices outside the legacy constructor. 'xp5' builds the
    # X-Processor 5 catalog session (tools.emulator.prepare.xp5.Xp5Board) from the run
    # configuration and the original update file; storage 'profile' seeds the user profile
    # (header and journal record) built from camera_settings and the catalog settings layout.
    board: str = 'armv7a'
    # Run configuration overlays, such as the setup start of an XP5 body whose loader start is
    # not brought up. For XP5 the engine, policy and quantum have their own fields.
    overlays: tuple[str, ...] = ()
    engine: str | None = None
    execution_policy: str | None = None
    quantum: int | None = None
    stock_rec_quantum: int | None = None
    # Physical key presses (guest milliseconds after power-on, key name) that answer
    # first-start pages on a board with no settings input. They are external inputs and
    # are recorded with the run.
    startup_keys: tuple[tuple[int, str], ...] = ()
    startup_key_hold_ms: int = 150
    # XP4 ADC samples (instructions after power-on, channel, 12-bit sample).
    startup_adc: tuple[tuple[int, int, int], ...] = ()
    # Guest time the REC state and a drawn display must hold before an XP5 boot settles;
    # live view keeps changing the frame, so the frame sequence cannot settle.
    rec_settle_seconds: float = 0.0
    # Checked stock SD updater inputs (tools.bringup.xp5_install); None until they are.
    updater: UpdaterInputs | None = None
    # The system-mode word the firmware holds at REC. The X-T5 holds 1; the X-H2's stock code
    # maps UI mode 3 to system mode 3 (0x13165ac..0x13165b0, stored to 0x2730270).
    rec_system_mode: int = 1
    # Publish the located REC facts for a verified Armv7-A application boot.
    publish_rec_readiness: bool = False
    # Hypervisor boots run in the entitled runner (tools.bringup.hvf_rec): the guest time and
    # host-time bound of the run whose end state is read.
    rec_seconds: float = 0.0
    rec_wall_seconds: int = 900
    # Instructions (all cores) one ff80 USB transaction may take before it times out.
    usb_transaction_instructions: int = 200_000_000


XT5_BOOT_INSTRUCTIONS = 12_000_000_000
# The X-H2 reaches REC at about 9.5 s of guest time and 2.5G instructions of all cores.
XH2_BOOT_INSTRUCTIONS = 12_000_000_000

# The X-T5 4.31 updater asks the EXR II questions: the attention page (OK = YES), BODY (OK),
# OK/CANCEL with CANCEL selected (UP, OK) and the last YES (OK). Its battery is not an ADC
# channel: the start check 0x2aef8d4 wants the power-controller voltage sample, register 3,
# above configuration word 0x3b7 (609; the board's default 600 is refused with "INSERT A
# BATTERY THAT IS FULLY CHARGED") and below the external-power threshold 0x3eb (752). The
# other registers are the battery's own data, without which the battery driver reports external
# power: 0x2f full capacity and 0x30 remaining capacity (2200 of 2200: status FULL), 0x32 its
# temperature in 0.1 K (2982 = 25.0 C). Scenario values, not measurements.
XT5_UPDATER = UpdaterInputs(('EXE_M', 'EXE_M', 'UP', 'EXE_M', 'EXE_M'), (3, 700), 'power-controller',
                            ((0x2f, 2200), (0x30, 2200), (0x32, 2982)))
# X-E5 1.12 updater: attention page (EXE_M), BODY (EXE_M), OK/CANCEL with CANCEL selected (8DIR_U,
# EXE_M), and the final YES (EXE_M). Battery check 0x2f43a30 compares power-controller register 3
# strictly above config tag 0x3b7; external-supply classifier 0x14f4378 compares register 3 against
# tag 0x3eb. UNVERIFIED: the numeric scenario register values (3=700, 0x2f=2200, 0x30=2200,
# 0x32=2982) are carried over from XT5_UPDATER rather than measured from X-E5 calibration tags.
XE5_UPDATER = UpdaterInputs(('EXE_M', 'EXE_M', '8DIR_U', 'EXE_M', 'EXE_M'), (3, 700), 'power-controller',
                            ((0x2f, 2200), (0x30, 2200), (0x32, 2982)))

# Strict boot attempts; passing receipts qualify REC and scanout.
# tools.bringup.application_menu adds an emulated ff80 USB session after boot.
APPLICATION_RECIPES = {
    # Setup-complete stock boot draws the Movie screen. FF80 opens it after
    # the 0.5 s readiness wait and moves the cursor with a 0.3 s key gap.
    'xh2s-730': ApplicationRecipe(12_000_000_000, 'profile', (('setup', 'done'), ('language', 'en')),
                                  board='xp5', configuration_id='xh2s-730',
                                  engine='unicorn', execution_policy='interactive', quantum=1000,
                                  rec_settle_seconds=2.0, menu_instructions=8_000_000_000,
                                  key_hold_seconds=.2, remote_ready_seconds=.5, key_gap_seconds=.3,
                                  return_to_rec_after_identity=True),
    # Menu proof measured at 1.134G instructions on FujiMod 8786aee2 (2026-11-01).
    'xt20-211': ApplicationRecipe(400_000_000, 'profile', (('setup', 'done'), ('language', 'en')),
                                  menu_instructions=1_500_000_000, publish_rec_readiness=True),
    'x100f-212': ApplicationRecipe(1_200_000_000, 'profile', (('setup', 'done'), ('language', 'en')),
                                   board='xpp', quantum=100, menu_instructions=3_500_000_000,
                                   key_hold_seconds=.2, key_gap_seconds=.5, remote_ready_seconds=1.0,
                                   capture_delay_seconds=2.0, return_to_rec_after_identity=True,
                                   publish_rec_readiness=True),
    # A 5 ms ff80 press opens the menu but moves no cursor; 0.2 s does (2026-11-15). An X-T3 guest second is
    # about 370M instructions on four cores, so the proof needs a multi-billion budget.
    'xt3-511': ApplicationRecipe(1_500_000_000, 'profile', (('setup', 'done'), ('language', 'en')),
                                 menu_instructions=7_000_000_000, rec_layers=2, key_hold_seconds=.2,
                                 publish_rec_readiness=True),
    # Initial bounded XP4 application boot budget; not yet measured on this body.
    'xpro3-200': ApplicationRecipe(1_500_000_000, None, (), configuration_id='xpro3-200'),
    # Same processor as the X-T20; budgets copied from it, not yet measured on this body.
    'xt2-441': ApplicationRecipe(400_000_000, 'profile', (('setup', 'done'), ('language', 'en')),
                                 menu_instructions=1_500_000_000),
    # REC drawn at 0.30G instructions; the menu proof took 0.90G and its NAME ending stayed within
    # the same budget (2026-12-24). The overlay holds the inputs the ROM boot loader hands over,
    # without which the body has no checked REC start.
    'xpro2-511': ApplicationRecipe(400_000_000, 'profile', (('setup', 'done'), ('language', 'en')),
                                   menu_instructions=1_500_000_000, overlays=('xpro2-511-rec',)),
    # Same processor as the X-T20; the boot budget is copied from it. The menu proof took 1.58G
    # instructions with the waits below (2026-12-18); a guest second is about 110M instructions.
    # Back in REC from SETUP, UI machine 70 (state word 0x1eab56c) stays in state 0, which drops
    # MENU, until message 0x804b returns it to state 5 about 2.7 guest s after the UI mode
    # reads REC; an EXE_M 0.7 s after the mode change was lost (2026-12-18). Each closed REC
    # visit waits 5 s before its first key.
    'xh1-215': ApplicationRecipe(500_000_000, 'profile', (('setup', 'done'), ('pairing', 'done'), ('language', 'en')),
                                 menu_instructions=2_500_000_000, configuration_id='xh1-215',
                                 remote_ready_seconds=5.0),
    # The X-T30 counts one instruction per tick at 1.0G, so a 0.2 s key hold is
    # 10.8M instructions and the eight-key sequence with its settles fits inside
    # 3G. REC scans out video plus OSD. Incomplete X-T30 hardware declarations
    # refuse before CPU execution; registration does not supply sibling wiring.
    'xt30-201': ApplicationRecipe(1_000_000_000, 'profile', (('setup', 'done'), ('language', 'en')),
                                 menu_instructions=3_000_000_000, configuration_id='xt30-201-boot',
                                 rec_layers=2, key_hold_seconds=.2),
    # X-T4 2.12 on the X-T3's processor and board family; the boot budget is the X-T3's. The menu
    # proof presses the keys' GPIO contacts (application_menu): a 0.2 s hold, and a 1 s gap so a key
    # does not arrive while the menu is still drawn.
    'xt4-212': ApplicationRecipe(1_500_000_000, 'profile', (('setup', 'done'), ('language', 'en')),
                                 menu_instructions=7_000_000_000, rec_layers=2, key_hold_seconds=.2,
                                 key_gap_seconds=1.0),
    # The virtual startup inputs are declared in the X-E4 handoff profile.
    # The identity ending exceeded 1.0G instructions with one BACK press
    # remaining.
    'xe4-201': ApplicationRecipe(1_500_000_000, 'profile', (('setup', 'done'), ('language', 'en')),
                                configuration_id='xe4-201-handoff', rec_layers=2,
                                menu_instructions=1_500_000_000),
    # X-S10 3.11 boots a generated user profile (setup done, English) from its
    # X-E4-form settings layout, so stock code picks REC at power-on (system
    # mode 1) without the first-start pages. Measured: UI mode REC at about 90M
    # instructions and both layers at 460M. At the body's 6:1 execution clock a guest
    # second is about 500M instructions. The menu proof's 37 keys took 1.75G of the
    # 4G budget (2026-12-19); with a fixed 1 s gap between ff80 keys they took 6.0G.
    # The menu drops a key sent before the REC parameter change started by EXE_M
    # completes (about 58 ms of guest time): the key handler's busy check (0x011728e0)
    # refuses keys while the UI holds an outstanding category-2 request token, the bits of
    # the words 0x01c1afb0 and 0x01c1afb4 (set by ui_allocate_event_token 0x020bcb2c, cleared
    # when the REC task posts COMPLETE). Each ff80 key waits until both read zero.
    "xs10-311": ApplicationRecipe(
        1_800_000_000, 'profile', (('setup', 'done'), ('language', 'en')),
        configuration_id="xs10-311", rec_layers=2,
        menu_instructions=4_000_000_000, key_hold_seconds=.2,
        key_ready_words=(0x01c1afb0, 0x01c1afb4)),
    # X-T5 4.31 on the XP5 catalog board (four A53 cores and the M-core). The generated user
    # profile has the first-start pages done and English selected, so stock code picks REC at
    # power-on (system mode 1). Unicorn with the exact policy and a 100-instruction quantum is
    # the combination that boots to the shooting screen (the interactive policy is slower).
    # Measured: about 145M instructions per guest second.
    'xt5-431': ApplicationRecipe(XT5_BOOT_INSTRUCTIONS, 'profile', (('setup', 'done'), ('language', 'en')),
                                 board='xp5', configuration_id='xt5-431',
                                 engine='unicorn', execution_policy='exact', quantum=100,
                                 rec_settle_seconds=2.0,
                                 # About 150M instructions per guest second; the ff80 menu workflow and
                                 # its 0.2 s key holds (as on the X-T3) are not yet measured on this body.
                                 menu_instructions=8_000_000_000, key_hold_seconds=.2,
                                 updater=XT5_UPDATER),
    # Step A uses the X-T5 4.31 boot budget, without its updater or menu timings.
    'xt5-432': ApplicationRecipe(XT5_BOOT_INSTRUCTIONS, 'profile', (('setup', 'done'), ('language', 'en')),
                                 board='xp5', configuration_id='xt5-432',
                                 engine='unicorn', execution_policy='exact', quantum=100,
                                 rec_settle_seconds=2.0),
    # X-E5 1.12 on the XP5 catalog board starts from setup. The stock REC check's
    # larger quantum reduces Unicorn exits and produces the same composed frame.
    # The key gap exceeds the 3.0 guest seconds the menu takes to draw after
    # EXE_M (a 1 s gap lost the next key; 5 s passed but needed 8.03 billion instructions for the
    # identity ending, over the 8 billion limit of each menu budget).
    'xe5-112': ApplicationRecipe(XT5_BOOT_INSTRUCTIONS, 'profile', (('setup', 'done'), ('language', 'en')),
                                 board='xp5', configuration_id='xe5-112', overlays=('xe5-112-setup-start',),
                                 engine='unicorn', execution_policy='exact', quantum=100, stock_rec_quantum=500,
                                 rec_settle_seconds=2.0, key_gap_seconds=4.0,
                                 menu_instructions=8_000_000_000, updater=XE5_UPDATER),
    # X-M5 1.30 on the XP5 catalog board, from the setup start like the X-E5 above: its profile is
    # the X-E5 design. The shooting-screen OSD is composed at
    # about 8.4 s of guest time; before it the letterboxed live-view plane alone already counts as
    # a drawn screen, so the settle runs 10 s from REC entry. Boot budget, quantum and key gap are
    # copied from the X-E5, not yet measured on this body. Each menu key costs about 1.2G
    # instructions once the DV720 completes its jobs (the AI worker runs about 17 jobs a second
    # in live view), about twice the X-E5's, so the menu proof takes the 20G maximum: a run with
    # it reaches SETUP and the setup pages.
    'xm5-130': ApplicationRecipe(XT5_BOOT_INSTRUCTIONS, 'profile', (('setup', 'done'), ('language', 'en')),
                                 board='xp5', configuration_id='xm5-130',
                                 overlays=('xm5-130-setup-start', 'xm5-130-unicorn-execution'),
                                 engine='unicorn', execution_policy='exact', quantum=100,
                                 rec_settle_seconds=10.0, key_gap_seconds=4.0,
                                 menu_instructions=20_000_000_000,
                                 # The updater's questions are the X-E5's: the body has no
                                 # selector pad, so CANCEL-to-OK is the focus stick's up. The
                                 # battery fixture is the X-T5's scenario, not measured here.
                                 updater=XE5_UPDATER),
    # X-H2 5.30 on the XP5 catalog board under the hypervisor with the interactive policy.
    # The first-start pages are
    # answered by physical key presses (BACK x3, then MENU x2) rather than a settings profile;
    # the shooting screen draws at about 9.5 s of guest time and live view keeps redrawing.
    'xh2-530': ApplicationRecipe(XH2_BOOT_INSTRUCTIONS, None, (),
                                 board='xp5', configuration_id='xh2-530',
                                 engine='hypervisor', execution_policy='interactive', quantum=1000,
                                 rec_system_mode=3, rec_seconds=14.0,
                                 # A guest second is about 400M instructions of all cores; the 0.2 s ff80
                                 # key holds are the X-T3's and X-T5's, not yet measured on this body.
                                 menu_instructions=14_000_000_000, key_hold_seconds=.2,
                                 usb_transaction_instructions=2_000_000_000,
                                 startup_keys=((1300, 'BACK'), (2800, 'BACK'), (4300, 'BACK'),
                                               (7300, 'MENU'), (8500, 'MENU')),
                                 rec_settle_seconds=2.0,
                                 # The updater's questions and battery fixture are the X-T5's until an X-H2
                                 # run shows otherwise (the stock updater is the EXR II design).
                                 updater=XT5_UPDATER),
    # X-S20 3.30 on the XP5 catalog board, from the declaration in the FujiMod catalog. Like the X-T5,
    # it boots from a set-up English user profile (the catalog settings layout's profile), so no
    # first-start page is shown. With no SD card the shooting screen carries the same card-error banner
    # as the X-T5's. Budget, settle time and the ff80 menu values are copied from the X-T5, not measured here.
    # From the profile the system-mode word holds 1 at REC, as on the X-T5 (it held 3 after the
    # earlier key-press first start). The menu workflow passes with the
    # XP5 default key gap since the 30 fps frame period.
    'xs20-330': ApplicationRecipe(XT5_BOOT_INSTRUCTIONS, 'profile', (('setup', 'done'), ('language', 'en')),
                                  board='xp5', configuration_id='xs20-330',
                                  engine='unicorn', execution_policy='interactive', quantum=1000,
                                  rec_settle_seconds=2.0, menu_instructions=8_000_000_000,
                                  key_hold_seconds=.2,
                                  # The X-S20 has no selector pad, so the updater's CANCEL-to-OK move
                                  # is the focus stick's up, as on the X-E5. The battery fixture is
                                  # the X-T5's scenario.
                                  updater=XE5_UPDATER),
}


def profile_digest(profile):
    """The selected run-configuration digest (the removed ResolvedProfile.profile_sha256)."""
    selection = getattr(profile, 'run_selection', None)
    return selection.digest if selection is not None else None


def open_xp5(document, recipe, run, *, update=None):
    """The recipe's XP5 catalog board, its startup keys scheduled and recorded as external inputs.

    `update` is the original update file when the registry's copy is not materialized
    (an LFS pointer); it must have the registered digest.
    """
    from pathlib import Path
    from tools import firmware_registry as registry
    from tools.emulator.prepare.xp5 import Xp5Board
    entry = registry.load(document['firmware_id'])
    path = Path(update) if update is not None else registry.source_path(entry)
    if not path.is_file() or path.stat().st_size != entry['source']['size'] \
            or registry.file_sha256(path) != entry['source']['sha256']:
        raise ValueError(f'{path} is not the registered update file for {entry["id"]}; '
                         'pass the original DAT with --update')
    if recipe.storage_profile not in (None, 'profile') or (recipe.storage_profile is None and recipe.camera_settings):
        raise ValueError('XP5 boards take camera settings through the user profile only')
    board = Xp5Board(configuration_id=recipe.configuration_id or entry['id'], overlays=recipe.overlays,
                     engine=recipe.engine,
                     quantum=recipe.quantum or 1000, update=path,
                     camera_settings=dict(recipe.camera_settings) if recipe.storage_profile else None,
                     execution_policy=recipe.execution_policy)
    start = board.virtual_ticks
    inputs = run.setdefault('external_inputs', [])
    for at_ms, key in recipe.startup_keys:
        press = start + at_ms * 1_000_000
        release = press + recipe.startup_key_hold_ms * 1_000_000
        board.input(key, True, at=press)
        board.input(key, False, at=release)
        inputs.append(dict(key=key, pressed_at_ticks=press, released_at_ticks=release,
                           purpose='first-start date page'))
    run.update(update_sha256=entry['source']['sha256'], configuration_id=recipe.configuration_id or entry['id'],
               execution_backend=board._backend, execution_policy=board._native.execution_policy())
    return board


def boot_application(document, run, *, execution_mode='strict', boot_limit=None, instruction_limit=300_000_000,
                     on_progress=None, stop_when=None, chunk=10_000_000, on_board=None, update=None,
                     camera_settings=None, scheduler_quantum=None):
    """Strict boot to the recipe's budget; on_board sees the constructed board before its first instruction."""
    if type(instruction_limit) is not int or instruction_limit <= 0:
        raise ValueError('Instruction limit must be positive')
    if execution_mode != 'strict':
        raise ValueError('Application boards record strict boots only')
    recipe = APPLICATION_RECIPES[document['firmware_id']]
    if camera_settings:
        if recipe.storage_profile != 'profile':
            raise ValueError('Requested camera settings require an application profile')
        requested = {**dict(recipe.camera_settings), **camera_settings}
        recipe = replace(recipe, camera_settings=tuple(requested.items()))
    budget = min(recipe.boot_instructions if boot_limit is None else boot_limit, instruction_limit)
    from tools.emulator.prepare.provenance import provenance
    if recipe.board == 'xp5':
        if scheduler_quantum is not None:
            recipe = replace(recipe, quantum=scheduler_quantum)
        board = open_xp5(document, recipe, run, update=update)
        profile_sha256 = None
    else:
        from emulator.boards.boot_profile import resolve_boot
        from tools.emulator.prepare.armv7a import RustApplicationBoard
        profile = resolve_boot(document['firmware_id'], configuration_id=recipe.configuration_id,
                               overlays=recipe.overlays)
        if recipe.board == 'xpp':
            from tools.emulator.prepare.xpp import GraphApplicationBoard
            board = GraphApplicationBoard(profile, storage_profile=recipe.storage_profile,
                                          camera_settings=dict(recipe.camera_settings), quantum=recipe.quantum)
        else:
            board = RustApplicationBoard(firmware_profile=profile, storage_profile=recipe.storage_profile,
                                         camera_settings=dict(recipe.camera_settings))
        profile_sha256 = profile_digest(profile)
    if on_board is not None:
        on_board(board)
    origin = board.instructions
    run.update(started_from=dict(kind='cold', execution_mode=execution_mode), instruction_limit=instruction_limit,
               instruction_budget_origin=origin, native_identity=provenance(), scheduler_quantum=board.quantum,
               recipe=dict(asdict(recipe), boot_limit=budget, profile_sha256=profile_sha256))
    if recipe.startup_adc:
        from collections import deque
        adc = deque(recipe.startup_adc)
        adc_history = run.setdefault("external_inputs", [])
    else:
        adc = ()
    while board.instructions < origin + budget and board.failure is None:
        while adc and board.instructions >= origin + adc[0][0]:
            _, channel, sample = adc.popleft()
            board.set_adc_input(channel, sample)
            adc_history.append(dict(kind="adc", channel=channel, sample=sample,
                                    instructions=board.instructions, virtual_ticks=board.virtual_ticks))
        target = min(origin + budget, origin + adc[0][0]) if adc else origin + budget
        try:
            board.run(min(chunk, target - board.instructions))
        except Exception:
            if board.failure is None:
                raise
        if on_progress is not None:
            on_progress(board)
        if not adc and stop_when is not None and stop_when(board):
            break
    if board.failure is not None:
        reason = 'execution failure'
    elif board.instructions >= origin + budget:
        reason = 'instruction limit'
    else:
        reason = 'observed REC and scanout'
    run['initial_execution_complete'] = dict(instructions=board.instructions, virtual_ticks=board.virtual_ticks,
                                            reason=reason)
    return board


def progress(board, on_progress=None):
    state=on_progress(board) if on_progress else dict(instructions=board.instructions,virtual_ticks=board.virtual_ticks)
    hero=getattr(board,'_probe_hero_path',None)
    run=getattr(board,'_probe_run',{})
    continuous=getattr(board,'_probe_continuous_gate_watch',False)
    if run.get('cfgdata_base') and not continuous and not getattr(board,'_probe_gate_watch_cleared',False):
        for core in (0,1):
            board._native.instruction_points(core,[])
        board._probe_gate_watch_cleared=True
        board.instruction_observer=hero.observe if hero is not None else None
    if hero is not None:
        hero.progress(state)
        if continuous or not board._probe_run.get('cfgdata_base'):
            board.instruction_observer=board._probe_observer
    runtime=getattr(board,'discovery_runtime',None)
    if runtime is not None:
        runtime.progress(state)
    return state


def advance(board, instructions, *, on_progress=None, stop_when=None, pause_at_tick=None):
    target = board.instructions + instructions
    while board.instructions < target:
        if stop_when is not None and stop_when():
            return
        stop = min(target, board.instructions + 1_000_000)
        before = board.instructions
        limits=dict(pause_after=stop)
        if pause_at_tick is not None:limits['pause_at_tick']=pause_at_tick
        board.run(stop - board.instructions + 2 * board.quantum, **limits)
        progress(board,on_progress)
        if board.failure:
            failure = board.failure
            raise RuntimeError(f'{failure.get("device", "emulator")} {failure.get("operation", "")} '
                               f'{failure.get("address", "")} at {failure.get("pc", "?")}: '
                               f'{failure.get("message", failure)}')
        if pause_at_tick is not None and board.virtual_ticks >= pause_at_tick:
            return
        if stop_when is not None and stop_when():
            return
        if board.instructions == before:
            raise RuntimeError('Execution made no instruction progress')


def advance_ticks(board, ticks, *, on_progress=None):
    target = board.virtual_ticks + ticks
    start = board.instructions
    while board.virtual_ticks < target:
        advance(board, 50_000, on_progress=on_progress, pause_at_tick=target)
        if board.instructions - start > 100_000_000:
            raise RuntimeError('Guest virtual time did not reach key deadline')


def attach_usb(board, profile, recipe, run):
    """Bind host transfers to the selected board USB controller."""
    from tools import firmware_registry as registry
    from emulator.usb_endpoint import USBEndpointContract, USBEndpointEngine
    power = next((d for d in board.devices if type(d).__name__ == 'PowerInputs'), None)
    if power is None:
        return
    from tools.emulator.prepare.reference_profiles import resolve_parts
    from tools.emulator.prepare import catalog_blocks
    references = resolve_parts(registry.load(profile.firmware_id), root=profile.root)
    spec=references.parts['board']['service_controllers']['usb']
    overrides = profile.board.get('block_overrides', ())
    core = catalog_blocks.device(profile.soc, 'usb', overrides)
    phy = catalog_blocks.device(profile.soc, 'usb_phy', overrides)
    if core is None or phy is None:
        raise ValueError('USB endpoint engine requires declared core and PHY blocks')
    contract=USBEndpointContract(core=registry.number(core.base), phy=registry.number(phy.base),
        irq=registry.number(core.interrupt('device')), dma_irq=registry.number(core.interrupt('host')),
        transfer_ticks=spec['transfer_ticks'],packet_bytes=spec['packet_bytes'],
        out_endpoints=tuple(tuple(row) for row in spec['out_endpoints']),
        in_endpoints=tuple(tuple(row) for row in spec['in_endpoints']))
    transport=dict(transport_id=recipe.usb_transport_id,
                   sha256=hashlib.sha256(references.raw['board']).hexdigest(),
                   contract=asdict(contract),at_instruction=board.instructions)
    native = next((d for d in board.devices if getattr(d, 'name', None) == 'usb'), None)
    if native is not None:
        from emulator.boards.usb_bus import NativeUSBEndpoint
        if not power.usb_connected:
            board.native.input_level('usb_cable', True)
            power.usb_connected = True
            board.record('Probe USB attachment', transport_id=recipe.usb_transport_id,
                         source='virtual-cable-attachment', virtual_ticks=board.virtual_ticks)
            run.setdefault('external_inputs', []).append(
                dict(usb_connected=True, virtual_ticks=board.virtual_ticks))
        endpoint = NativeUSBEndpoint(board, contract, node=native.name)
        if not power.usb_connected or not endpoint.connected:
            raise ValueError('Native USB host requires the selected connected cable input')
        options = endpoint.options
        if (options.get('packet_bytes') != contract.packet_bytes
                or options.get('transfer_ticks') != contract.transfer_ticks
                or tuple(tuple(row) for row in options.get('out_endpoints', ())) != contract.out_endpoints
                or tuple(tuple(row) for row in options.get('in_endpoints', ())) != contract.in_endpoints):
            raise ValueError('Native USB endpoint differs from the selected transport contract')
        control = SimpleNamespace(power=power, _endpoint=endpoint)
        board.usb_control = control
        run['usb_transport'] = dict(transport, input_origin='virtual-cable-attachment')
        return control

    control=next(d for d in board.devices if type(d).__name__ == 'USBControl')
    if control._endpoint is not None or power.usb_connected:
        if (run.get('started_from',{}).get('kind')!='rec-checkpoint'
                or type(control._endpoint) is not USBEndpointEngine
                or control._endpoint.board is not board or control._endpoint.contract!=contract
                or not power.usb_connected):
            raise ValueError('Connected USB state is not the selected REC checkpoint transport')
        # FIFO/DMA/IRQ state and the original cable input are already in the
        # checkpoint. Replacing the engine here would discard guest progress.
        run['usb_transport']=dict(transport,input_origin='rec-checkpoint')
        board.usb_control = control
        return control
    control._endpoint=USBEndpointEngine(board,contract)
    control._bind_power()
    # The device now owns FIFO/DMA ranges that its register-only form did not.
    board._ev.mmio=None
    board._ev.plain=None
    board._sync_plain_registers()
    power.usb_connected=True
    for device in board.devices:
        if type(device).__name__=='SecondaryControlBus' and device._reply_models.usb_connected is None:
            device.cable_input_changed()
    board.record('Probe USB attachment',transport_id=recipe.usb_transport_id,virtual_ticks=board.virtual_ticks)
    run['usb_transport']=dict(transport,input_origin='virtual-cable-attachment')
    run['external_inputs'].append(dict(usb_connected=True,virtual_ticks=board.virtual_ticks))
    board.usb_control = control
    return control




def arm_ff80(board, document, run, profile, probe_plan, *, execution_mode, index_path=None):
    """Install explicit debug-gate substitutions and passive request tracing."""
    from fujimod.emulator.registers import R0
    facts = document['facts']
    gate = facts['debug_gate']['value']
    location = facts['cfgdata_location']['value']
    reader = facts['cfgdata_reader']['value']
    def enable(cpu, core, pc):
        if cpu.reg_read(R0) != gate:
            return
        base = location['address']
        if location['kind'] == 'pointer':
            base = int.from_bytes(board.read_memory(base, 4, core), 'little')
        elif location['kind'] != 'direct':
            raise ValueError('Unknown cfgdata location kind')
        if not 0 < (base & 0x3fffffff) < profile.ram_size:
            raise RuntimeError('cfgdata pointer not initialized at first gate read')
        old = bytes(board.read_memory(base + gate, 1, core))
        run['cfgdata_base'] = base
        reads=run.setdefault('debug_gate_reads',[])
        if len(reads) < 64:
            from fujimod.emulator.registers import LR
            reads.append(dict(caller=cpu.reg_read(LR)-4,value=old[0],instructions=board.instructions,
                              virtual_ticks=board.virtual_ticks))
        if old == b'\x01':
            return
        board.write_memory(base + gate, b'\x01')
        run['substitutions'].append(dict(kind='volatile debug gate', address=base + gate,
            old=old.hex(), new='01', before_instruction=pc, core=core, virtual_ticks=board.virtual_ticks))
        run['cfgdata_base'] = base
    board.instruction_observer = enable
    hero=None
    if execution_mode == 'discovery':
        board.instruction_observer=None
        from emulator.boards.divergence import begin_recording
        run['recording_identity']=begin_recording(board,document['firmware_id'],index_path=index_path)
        from emulator.boards.hero_path import HeroPath
        hero=getattr(board,'_discovery_hero_path',None)
        if hero is None:
            hero=HeroPath(board,probe_plan['automatic'])
        board._probe_hero_path=hero
    def observe(cpu,core,pc):
        if hero is not None:
            hero.observe(cpu,core,pc)
        if pc == reader:
            enable(cpu,core,pc)
        trace=getattr(board,'_probe_key_trace',None)
        if trace is not None:
            trace.observe(cpu,core,pc)
    board._probe_observer=observe
    board._probe_run=run
    from .key_trace import KeyTrace
    if probe_plan is not None and 'key_trace' in probe_plan:
        board._probe_key_trace=KeyTrace(board,probe_plan['key_trace'],run)
        board._probe_continuous_gate_watch=True
    watched=[reader]+list(getattr(getattr(board,'_probe_key_trace',None),'sites',{}))
    board.instruction_observer=observe
    for core in (0, 1):
        try:
            board._native.instruction_points(core, watched)
        except Exception as error:
            if 'absent processor' in str(error):
                break
            raise
    return hero, observe, watched


def boot(document, run, *, execution_mode='strict', boot_limit=None, on_progress=None, probe_plan=None, run_to_limit=False, instruction_limit=300_000_000, index_path=None, instructions_per_tick=None, board_options=None, camera=None):
    """camera: a tools.emulator.prepare.camera_run CameraProfile whose firmware
    profile and factory options replace the recipe's cold-boot preset (the
    browser camera's storage and hardware, e.g. scenario 'connected-usb')."""
    if type(instruction_limit) is not int or instruction_limit <= 0:
        raise ValueError('Instruction limit must be positive')
    facts = document['facts']
    from tools import firmware_registry as registry
    if execution_mode not in ('strict','discovery'):
        raise ValueError('Unknown execution mode')
    recipe = RECIPES[document['firmware_id']]
    budget = recipe.boot_instructions if boot_limit is None else boot_limit
    if not 1 <= budget <= 2_000_000_000:
        raise ValueError('Boot limit must be 1..2000000000 instructions')
    from tools.emulator.prepare.run_configuration import option_preset
    if camera is None:
        options = dict(option_preset(recipe.option_overlay_id, private=recipe.private_options),clock_seconds_2000=0)
    else:
        options = dict(camera.recipe['factory_options'], clock_seconds_2000=0)
        options.pop('firmware_profile', None)
        run['camera_profile'] = dict(storage_profile=options.get('storage_profile'))
    if board_options:
        options.update(board_options)
    if instructions_per_tick is not None:
        # A caller that times CPU-bound work against camera measurements
        # selects a calibrated rate; the recipe's rate is the default.
        options['instructions_per_tick'] = instructions_per_tick
    if 'discovery' in options or 'firmware_profile' in options:
        raise ValueError('Execution mode and firmware graph must be selected explicitly')
    from emulator.browser_factory import make_board
    from emulator.boards.profile import thaw
    from emulator.boards.boot_profile import resolve_boot
    from fujimod.emulator.registers import R0
    profile = (resolve_boot(document['firmware_id'], configuration_id=recipe.configuration_id,
                            overlays=recipe.overlays, private_overlays=recipe.private_overlays)
               if camera is None else camera.firmware)
    # The selected graph supplies the connected charger law. Do not also pass
    # rec-ui's mutually exclusive legacy disconnected-bus default.
    if 'control_bus1' in profile.board.get('service_controllers',{}):
        options.pop('secondary_bus_profile',None)
    if execution_mode == 'discovery' and (probe_plan is None or 'automatic' not in probe_plan):
        raise ValueError('Discovery probes require a compiled automatic hero plan')
    board = make_board(firmware_profile=profile, discovery=execution_mode == 'discovery', **options)
    origin = board.instructions
    started_from = dict(kind='cold', execution_mode=execution_mode)
    board.quantum=options.get('quantum',1000)
    run['scheduler_quantum']=board.quantum
    from tools.emulator.prepare.provenance import provenance
    run['native_identity']=provenance()
    board.instruction_ceiling = origin + instruction_limit
    run['started_from'] = started_from
    run['instruction_limit'] = instruction_limit
    run['instruction_budget_origin'] = origin
    power = next(d for d in board.devices if type(d).__name__ == 'PowerInputs')
    native_usb = any(getattr(d, 'name', None) == 'usb' for d in board.devices)
    if (native_usb and recipe.usb_transport_id is not None
            and run.get('started_from', {}).get('kind') != 'rec-checkpoint'):
        board.native.input_level('usb_cable', False)
        power.usb_connected = False
    run['recipe'] = dict(asdict(recipe), boot_limit=budget, options=options, profile_sha256=profile_digest(profile),
        body_sha256=hashlib.sha256(json.dumps(thaw(profile.board),sort_keys=True).encode()).hexdigest())
    run.setdefault('external_inputs',[dict(usb_connected=power.usb_connected, virtual_ticks=0)])
    run.setdefault('substitutions',[])
    mode_address = facts['ui_mode']['value']
    hero, observe, watched = arm_ff80(board, document, run, profile, probe_plan,
        execution_mode=execution_mode, index_path=index_path)
    print(f'{document["firmware_id"]}: {started_from["kind"]} ({execution_mode}, origin {origin:,})', file=sys.stderr, flush=True)
    try:
        advance(board, budget, on_progress=on_progress,
            stop_when=(lambda: hero.completed is not None and 'cfgdata_base' in run)
            if hero is not None and not run_to_limit else None)
    except RuntimeError:
        run.update(instructions=board.instructions, virtual_ticks=board.virtual_ticks, failure=board.failure)
        if execution_mode == 'discovery':
            run.update(board.discovery_report())
        raise
    run['initial_execution_complete']=dict(instructions=board.instructions,virtual_ticks=board.virtual_ticks,
        reason='observed hero REC and scanout' if hero is not None and hero.completed is not None else 'instruction limit')
    if 'cfgdata_base' in run:
        for core in (0,1):
            board._native.instruction_points(core,[])
        board.instruction_observer=hero.observe if hero is not None else None
    elif read_field(board.read_memory, probe_plan or {}, 'ui_mode', address=mode_address, core=0) == 0:
        raise RuntimeError('Application/debug gate not observed within boot limit')
    # Keep the gate and the request path observable throughout USB probing.
    board._probe_continuous_gate_watch=True
    for core in (0,1):
        board._native.instruction_points(core,watched)
    board.instruction_observer=observe
    if recipe.usb_transport_id is not None:
        attach_usb(board,profile,recipe,run)
    else:
        control=next(d for d in board.devices if type(d).__name__ == 'USBControl')
        if control._endpoint is None or not power.usb_connected:
            raise ValueError('Probe body lacks its connected USB contract')
        run['usb_transport']=dict(configuration_id=recipe.configuration_id, overlays=recipe.overlays,
            sha256=profile_digest(profile),
            contract=asdict(control._endpoint.contract),at_instruction=0)
        board.usb_control = control
    # The USB host waits on controller FIFO/IRQ completion. Start requests
    # immediately; firmware startup warnings may require those very requests.
    run['pending_mode_after_boot']=read_field(board.read_memory, probe_plan or {}, 'pending_ui_mode',
        address=facts['remote_menu']['value']['pending_mode_address'], core=0)
    return board



@asynccontextmanager
async def connect(document, *, instruction_limit=300_000_000, host_quantum=10000, on_progress=None, limits=None, board_options=None, camera=None):
    """limits: the session's ff80 limits; default the facts' remote-runtime limits.
    camera: boot this camera profile instead of the recipe's preset (see boot)."""
    record = {}
    if document['firmware_id'] not in RECIPES and document['firmware_id'] in APPLICATION_RECIPES:
        # X-Processor 4 bodies boot an application board instead (application_menu.remote_session).
        from .application_menu import remote_session
        async with remote_session(document, record, on_progress=on_progress) as transport:
            yield transport
        return
    board = boot(document, record, instruction_limit=instruction_limit, on_progress=on_progress,
                 probe_plan=None, board_options=board_options, camera=camera)
    async with session(board, document, record, host_quantum=host_quantum,
                       on_progress=on_progress, limits=limits) as transport:
        yield transport


@asynccontextmanager
async def session(board, document, record, *, host_quantum=10000, on_progress=None, limits=None):
    """An emulated ff80 session on a booted board whose USB controller is attached."""
    from emulator.boards.usb_host import USBHostSession
    from emulator.boards.ff80_transport import endpoint_session
    from fujimod import usb
    with patch('fujimod.usb.discover', side_effect=AssertionError('Physical USB forbidden')), \
         patch('fujimod.usb.discover_proxy', side_effect=AssertionError('Physical USB forbidden')):
        control = getattr(board, 'usb_control', None)
        if control is None:
            control = next(d for d in board.devices if type(d).__name__ == 'USBControl')
        def observe_host():
            record['usb_host_progress'] = dict(completed_operations=len(host.operations), last_wait=host.bus.last_wait)
            on_progress(board)
        host = USBHostSession(board, control, ticks_per_ms=12000, instructions_per_ms=288000, quantum=host_quantum,
                              progress_check=None if on_progress is None else observe_host)
        record['usb_host_quantum'] = host_quantum
        limits = limits or usb.FirmwareLimits(**document['facts']['ff80_limits']['value'])
        contract = control._endpoint.contract
        ep_in = next(address for address, port in contract.in_endpoints if port == 1)
        ep_out = next(address for address, port in contract.out_endpoints if port == 1)
        async with endpoint_session(host, limits, ep_in=ep_in, ep_out=ep_out) as connection:
            async def sleep(seconds):
                advance_ticks(board, round(seconds * 12_000_000))
            transport = SessionTransport(connection.session,
                sleep=sleep,
                monotonic=lambda: board.virtual_ticks / 12_000_000)
            async def wait_state(remote, *, expected, timeout):
                from .physical_keys import settled_state
                completed = settled_state(lambda: remote.observe(board.read_memory), expected)
                advance(board, max(1, board.instruction_ceiling-board.instructions),
                    on_progress=on_progress, stop_when=completed,
                    pause_at_tick=board.virtual_ticks + round(timeout * 12_000_000))
                if not completed():
                    from .remote import RemoteError
                    raise RemoteError('UI did not reach its expected state before the deadline')
                return completed.observed
            transport.wait_state = wait_state
            transport.board = board
            transport.record = record
            yield transport
