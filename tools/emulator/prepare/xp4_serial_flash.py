"""Declared serial-flash inputs for XP4 runs that need a strict NOR model.

`mapped_read_gate` lists the controller states (`0xfffd8000`) in which CPU reads of the mapped NOR aperture
(`0xf0000000`) reach the array; a read in any other state fails the run (fujimod `MappedReadGate`). The sample-point
window of a real part is unmeasured, so it is an explicit argument that callers report with their results.

Evidence for each state (ROM SHA-256 `2a8b6998…24a4`;
X-T3 5.11 stage one and loader disassembly from the registered update):

- `rom-scan`: `boot_flash_initialize` (`0xfff033c4`) sets control bit 0 and bit 6, clears bits 4 and 5 and puts 1 into
  field 19..22, then writes pad register `0xfff4108c` = `0xffff5545`; `boot_flash_scan_sampling` (`0xfff03490`) reads the
  prefix at clock `0x0800000b`, mode `0x00101002` (mode 1) and sample register `1 | s << 1`, s = 0..15. [S]
- `stage-one`: stock stage one (flash `0x8a4`, stores at `0x900..0x920`) switches to clock `0x13`, mode `0x00101003`
  without rescanning, and the flash boot continues to read the NOR at the ROM's sample point. [S]
- `reset`: the SD-card start replays the stage-one setup in FFINIT, whose DDR setup reads the per-unit word
  `0xf3fffffc` (stage one `0x1290`) before anything writes control, pad or sample registers (emulator trace at 106.0M
  instructions, ROM start of `xt3-511-ar-full-6`) [E]; SD-card boots run normally on the camera
  (2026-11-11) [M]. What that read returns on hardware is not measured; the gate serves
  array data.
- `application`: the 5.11 application reads `0xf3fffffc` and `0xf34e0680` with control bits 3 and 6 set, field 19..22
  zero, clock `0x100334fd`, mode `0x00111003`, sample register 1, after the stock loader wrote the pad register [E]
  (same trace, 990M to 999M instructions). Control bit 0 is whatever the boot left (clear after an SD-card start, set
  after the ROM's initialization), so it is not part of the state.
- `driver-cpu-read`: the application's flash driver `nor_flash_read` (`0x01075670`) reads small ranges with CPU loads after its
  own controller setup: control bit 6 set, bits 4 and 5 clear, field 19..22 = 1, clock `0x100338cc`, mode `0x00111003`,
  sample register 5, pad register as above [E] (emulator run of the SD autostart installer, `nor_flash_read` of block 0
  after the camera reached REC). The driver programs these itself; the declared good sample is the one it selects.
- updater states (opt-in, `updater_mapped_read_gate`): a stock updater started from the SD card may read the aperture
  in states of its own. Each firmware declares them, with their evidence, in its `updater-emulator.json`
  (`tools/verify_xp4_updater_emulator.py`); the X-E4 2.01 declares two, the X-T3 5.11 none.
"""

PAD_REGISTER = 0xfff4108c
PAD_FUNCTION = (0xffff, 0x5545)
ROM_CONTROL = (0x00780071, 0x00080041)
# Hypothesis, not measured: sample indices whose sample point captures data at the ROM's and stage one's clocks.
# Eight of the sixteen with misses below them, so the ROM's scan reads misses first and keeps index 3.
DEFAULT_SAMPLE_WINDOW = range(2, 10)
MISS_BYTE = 0xa5


def sample_register(index):
    return 1 | index << 1


def mapped_read_gate(sample_window=DEFAULT_SAMPLE_WINDOW, miss_byte=MISS_BYTE, pad_function=PAD_FUNCTION):
    """The XP4 gate as a board option (`storage_mapped_read`). `sample_window` is the declared good sample indices of
    the ROM and stage-one states; `pad_function` the (mask, value) the pad register must hold."""
    window = [sample_register(index) for index in sample_window]
    def state(control, clock, mode, samples, pad=True):
        return dict(control=list(control), clock=clock, mode=mode, samples=list(samples), pad=pad)
    return dict(
        states=[
            state(ROM_CONTROL, 0x0800000b, 0x00101002, window),
            state(ROM_CONTROL, 0x13, 0x00101003, window),
            state((0xffffffff, 0), 0x13, 0x00101003, [0], pad=False),
            state((0x00780078, 0x48), 0x100334fd, 0x00111003, [1]),
            state((0x00780070, 0x00080040), 0x100338cc, 0x00111003, [sample_register(2)]),
        ],
        miss_byte=miss_byte,
        pad=[PAD_REGISTER, *pad_function],
    )


def updater_mapped_read_gate(states):
    """The gate with a firmware's declared updater states added.

    `states` are `updater-emulator.json` `mapped_read_states` rows: a (mask, value) control predicate, the clock,
    mode and good sample registers, and whether the pad register must hold its function. Their numbers are strings
    (`"0x800000c9"`), as the declaration writes them.
    """
    gate = mapped_read_gate()
    for state in states:
        mask, value = (int(word, 0) for word in state['control'])
        gate['states'].append(dict(control=[mask, value], clock=int(state['clock'], 0), mode=int(state['mode'], 0),
                                   samples=[int(sample, 0) for sample in state['samples']], pad=bool(state['pad'])))
    return gate


def serial_flash_options(serial_flash, *, storage_size=None):
    """Translate declared XP4 serial-flash inputs into native board options."""
    unknown = set(serial_flash) - {'executable_range', 'mapped_read', 'media_bytes', 'write_protect'}
    if unknown:
        raise ValueError(f'Unknown serial-flash options: {sorted(unknown)}')
    options = dict(storage_mapped_read=serial_flash.get('mapped_read'),
                   storage_write_protect=bool(serial_flash.get('write_protect', False)))
    if (region := serial_flash.get('executable_range')) is not None:
        options['storage_executable_range'] = dict(region)
    if (capacity := serial_flash.get('media_bytes')) is not None:
        if type(capacity) is not int or storage_size is None or not 0 < storage_size <= capacity:
            raise ValueError('Declared NOR capacity must cover the nonempty medium')
        options['storage_strict_backing'] = True
        if storage_size < capacity:
            options['storage_erased_ranges'] = [dict(offset=storage_size, length=capacity - storage_size)]
    return options


def nor_overlay(device_states):
    """The written pages of a run's serial-flash model: `{page index: 256-byte page}` and the page size, from
    `Board.device_state_json()` decoded (the `xp4-serial-flash` entry). Pages the run erased read back as 0xff."""
    state = device_states['xp4-serial-flash']
    page = state['nor']['page_bytes']
    return page, {int(index): bytes(data) for index, data in state['nor']['overlay'].items()}


def modified_storage(base, device_states):
    """`base` (the NOR image the run started from) with the run's programmed and erased pages applied: the storage
    image for the next boot of the same camera. Pages past the end of `base` extend it with erased bytes."""
    page, overlay = nor_overlay(device_states)
    image = bytearray(base)
    for index, data in sorted(overlay.items()):
        if len(data) != page:
            raise ValueError('A NOR overlay page has the wrong length')
        start = index * page
        if start + page > len(image):
            image += b'\xff' * (start + page - len(image))
        image[start:start + page] = data
    return bytes(image)
