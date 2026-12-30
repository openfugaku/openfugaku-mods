"""Stock-firmware facts of the EXR II USB RAM tools, one record per firmware.

The CPU-local capture (`x70_core_dump`), the REC probe (`x70_rec_probe`) and
the runtime installer (`x70_mod_install`) run code on stock firmware through
the diagnostic query callback and the stock worker tasks. Every firmware
address they name comes from one `BodyFacts` record. Allocation, cache and
callback-table facts are read from the FujiMod catalog (`execution` and
`bulk` records); the rest are hand-authored here.

A fact a firmware has not located is None; `BodyFacts.need` refuses it by
name, so a tool stops before it reads or writes anything it cannot check.
"""
from dataclasses import dataclass
from functools import lru_cache
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CATALOG = ROOT / 'fujimod/catalog/firmware'


@dataclass(frozen=True)
class BodyFacts:
    firmware_id: str
    product: str                      # camera Product info, upper case without '-'
    catalog: str                      # fujimod/catalog/firmware/<body>/<version>
    # Diagnostic query borrowing: 32-byte bootstrap scratch, callback slot, output fields.
    bootstrap: int
    callback: int
    output_fields: int
    # Stock cross-core worker dispatch.
    dispatch: int                     # cpu_submit_async
    range_sync: int                   # cpu_interrupt_job (range cache sync)
    slots: int                        # uncached worker slot table (5 rows of 5 words)
    worker_entry: int                 # service_callback_worker
    channel_ids: int                  # dispatch_channel_interface_ids (uncached)
    semaphore_owners: int             # coordination semaphore owner table (uncached)
    heap_lock: int                    # heap lock owner and depth words (uncached)
    heap: tuple                       # main heap (begin, end)
    kernel_roots: int                 # kernel API roots (uncached), with their expected values
    kernel_root_values: tuple
    # Service state.
    ui_mode: int
    system_mode: int
    state_words: dict                 # x70_service_exit.STATE_WORDS form: name -> (address, value)
    callback_table: int               # service callback table (17 words)
    callback_words: tuple
    debug_callbacks: int              # registered debug event/command callback pair
    normal_debug_callbacks: tuple
    normal_debug_code: tuple          # (name, address, size)
    # Code the tools check before running: (name, address, size).
    code_regions: tuple
    allocator_spans: tuple
    # REC state.
    movdc: int | None
    av: int | None
    lcd: int | None
    lcd_init: int | None
    lcd_irq: int | None
    display: int | None
    settings: tuple | None            # (name, address, size)
    # Runtime installer.
    fixed_region: tuple               # (base, size) code region outside the heap
    e0_upload: bool                   # the X70 E0 bulk upload (fujicam.x70_runtime_upload)
    heap_break: int | None            # allocator break and top-chunk words, recorded on failure
    top_chunk: int | None

    def need(self, name):
        value = getattr(self, name)
        if value is None:
            raise RuntimeError(f'{self.firmware_id}: {name} is not located')
        return value

    def execution(self):
        return json.loads((CATALOG / self.catalog / 'execution.generated.json').read_text())['mechanism']

    @property
    def malloc(self):
        return self.execution()['allocation']['allocate']

    @property
    def free(self):
        return self.execution()['allocation']['release']

    @property
    def clean(self):
        return self.execution()['cache']['data_clean']

    @property
    def icache(self):
        return self.execution()['cache']['instruction_invalidate']

    @property
    def dsb(self):
        return self.execution()['cache']['data_barrier']

    @property
    def isb(self):
        return self.execution()['cache']['instruction_barrier']

    @property
    def stock_callback(self):
        bulk = json.loads((CATALOG / self.catalog / 'bulk.generated.json').read_text())
        return bulk['source']['stock_callback']


def _callback_words(*stock):
    return (*stock, *([0] * 13))


X70_110 = BodyFacts(
    firmware_id='x70-110', product='X70', catalog='x70/1.10',
    bootstrap=0x02068080, callback=0x017d291c, output_fields=0x017d548c,
    dispatch=0x00951fac, range_sync=0x00951c0c, slots=0x40be0744, worker_entry=0x0095cbb8,
    channel_ids=0x40af479c, semaphore_owners=0x40cc8444, heap_lock=0x40dd3468,
    heap=(0x00dd86a0, 0x00f586a0), kernel_roots=0x40cc74c0, kernel_root_values=(0x60880, 0xf0860),
    ui_mode=0xcbd3e0, system_mode=0xca84e4,
    state_words={
        'ui_mode': (0xcbd3e0, 12),
        'system_mode': (0xca84e4, 7),
        'configuration_ram_pointer': (0xbe39fc, 0x42068000),
        'service_callback_table_pointer': (0x1638394, 0x17d2910),
        'debug_event_callback': (0xbe2f9c, 0),
        'debug_command_callback': (0xbe2fa0, 0),
    },
    callback_table=0x417d2910,
    callback_words=_callback_words(0x10eee74, 0x10eef20, 0x10ef104, 0x10ef130),
    debug_callbacks=0x40be2f9c, normal_debug_callbacks=(0x011eb984, 0x010b2434),
    normal_debug_code=(('normal_debug_registration', 0x9150d4, 0xc4),
                       ('normal_debug_callback_callsite', 0x11e9880, 20),
                       ('normal_debug_event_callback', 0x11eb984, 0xb4),
                       ('normal_debug_command_callback', 0x10b2434, 0x294)),
    code_regions=(
        ('reader', 0x915868, 0x5c), ('query_packet', 0x10acb9c, 0xec),
        ('query_dispatch', 0x10ae300, 0x90), ('query_callback', 0x10b0308, 0x8c),
        ('cache', 0x42624, 0x214), ('barrier', 0x43b34, 0x28),
        ('worker_apis', 0x951b1c, 0x5ec), ('worker', 0x95cbb8, 0xe0),
        ('critical_sections', 0x9c1300, 0x178),
        ('message_send', 0x9c2d64, 0x1d8), ('message_receive', 0x9c3040, 0x1ec),
        ('allocator_and_free', 0xbd8504, 0x5194), ('heap_locks', 0x9c8ee0, 0x100),
    ),
    allocator_spans=(('allocator_wrappers', 0xbd8504, 0x40),
                     ('allocator_malloc', 0xbd8544, 0x714),
                     ('allocator_free', 0xbdd338, 0x358)),
    movdc=0x41625f5c, av=0x40c64338, lcd=0x40c6431c, lcd_init=0x40ccbb4c, lcd_irq=0x40ccbb0c,
    display=0x40c651f4,
    settings=(('main-settings', 0xd08368, 0xe74), ('custom-settings', 0xd0925c, 0x700),
              ('hdmi-policy', 0x8f9cec, 72)),
    # Resource reads end at 0x390000, stock pages resume at 0x600000.
    fixed_region=(0x390000, 0x270000), e0_upload=True,
    heap_break=0x40b650ec, top_chunk=0x40bd8c60,
)

# X100T 1.11. Kernel root values and the worker routing are those of the X70
# (kernel0 is byte-identical); the emulator rehearsal reads them.
X100T_111 = BodyFacts(
    firmware_id='x100t-111', product='X100T', catalog='x100t/1.11',
    bootstrap=0x02068080, callback=0x017c4fdc, output_fields=0x017c7b4c,
    dispatch=0x0095477c, range_sync=0x009543dc, slots=0x40bde304, worker_entry=0x0095f31c,
    channel_ids=0x40af6ab8, semaphore_owners=0x40cc29c4, heap_lock=0x40dcd8c8,
    heap=(0x00dd2b00, 0x00f52b00), kernel_roots=0x40cc1a40, kernel_root_values=(0x60880, 0xf0860),
    ui_mode=0xcb7df4, system_mode=0xca3fc4,
    state_words={
        'ui_mode': (0xcb7df4, 12),
        'system_mode': (0xca3fc4, 7),
        'configuration_ram_pointer': (0xbe0748, 0x42068000),
        'service_callback_table_pointer': (0x163d194, 0x17c4fd0),
        'debug_event_callback': (0xbdfce4, 0),
        'debug_command_callback': (0xbdfce8, 0),
    },
    callback_table=0x417c4fd0,
    callback_words=_callback_words(0x10ec9b4, 0x10eca60, 0x10ecc44, 0x10ecc70),
    debug_callbacks=0x40bdfce4, normal_debug_callbacks=(0x011e6898, 0x010afc30),
    normal_debug_code=(('normal_debug_registration', 0x917f44, 0xc4),
                       ('normal_debug_callback_callsite', 0x11e4794, 20),
                       ('normal_debug_event_callback', 0x11e6898, 0xb4),
                       ('normal_debug_command_callback', 0x10afc30, 0x294)),
    code_regions=(
        ('query_packet', 0x10aa3c8, 0xec),
        ('query_dispatch', 0x10abb2c, 0x90), ('query_callback', 0x10adb34, 0x8c),
        ('cache', 0x42624, 0x214), ('barrier', 0x43b34, 0x28),
        ('worker_apis', 0x9542ec, 0x5ec), ('worker', 0x95f31c, 0xe0),
        ('critical_sections', 0x9c4bb8, 0x178),
        ('message_send', 0x9c661c, 0x1d8), ('message_receive', 0x9c68f8, 0x1ec),
        ('heap_locks', 0x9cc798, 0x100),
    ),
    allocator_spans=(('allocator_wrappers', 0xbdb8f4, 0x40),
                     ('allocator_malloc', 0xbdb934, 0x714),
                     ('allocator_free', 0xbdcfb4, 0x358)),
    movdc=0x4162d6a4, av=0x40c604dc, lcd=0x40c604c0,
    # display_runtime_bank 0xcc6020 (literal-identical to X70 0xccbaa0), LCD
    # instance 1 fields +0x6c and +0xac as on the X70; display_saved_bank 0xc61398.
    lcd_init=0x40cc60cc, lcd_irq=0x40cc608c, display=0x40c61398,
    # Catalog service-workflow payloads: main 0xd027b8 (3844 bytes, X70 reads +0x10),
    # custom 0xd036bc; ui_hdmi_allowed_in_current_mode (identical grade).
    settings=(('main-settings', 0xd027c8, 0xe74), ('custom-settings', 0xd036bc, 0x700),
              ('hdmi-policy', 0x8fe9b0, 72)),
    # The x100t-111 mod target's located-0 region (strict cold boot through REC).
    fixed_region=(0x4d0000, 0x130000), e0_upload=False,
    heap_break=None, top_chunk=None,
)

FACTS = {facts.firmware_id: facts for facts in (X70_110, X100T_111)}


@lru_cache(maxsize=None)
def facts(firmware_id):
    if firmware_id not in FACTS:
        raise RuntimeError(f'{firmware_id}: no USB RAM tool facts')
    return FACTS[firmware_id]
