"""Prepare checked firmware images, profile memory and isolated caller state."""
from fujimod.emulator.driver_harness import DriverHarness
from fujimod.emulator.harness_inputs import CallerLayout, CodeImage, HarnessInputs
from .routine_profile import prepare
from tools import firmware_registry as registry
from .harness_board import HarnessBoard
from .harness_symbols import CorpusSymbols

RETURN_ADDRESS = 0x1fff0000
STACK_POINTER = 0x1ff00000
STACK_BELOW = 0x1000
ALLOC_BASE = 0x1fe00000
ALLOC_LIMIT = STACK_POINTER - 0x1000
CORTEX_A7_RUNTIME_MODEL = 'cortex-a7'


def selected_profile(firmware, profile):
    """A registered firmware's run configuration, or an explicitly resolved profile."""
    if (firmware is None) == (profile is None):
        raise TypeError('Choose a registered firmware or an explicit profile')
    if profile is not None:
        return profile
    if type(firmware) is not str:
        raise TypeError('firmware must be a registered firmware id')
    return registry.registered_emulator_profile(firmware)


class FirmwareHarness(DriverHarness):
    """Prepare an isolated caller; stock_units adds checked registry image units.

    The sections argument still explicitly selects the images to load. Added
    units reserve their declared spans and appear in caller result identity.
    """
    def __new__(cls, *args, **kwargs):
        if cls is FirmwareHarness:
            firmware = kwargs.get('firmware')
            if isinstance(firmware, str) and registry.load(firmware)['cpu']['arch'] == 'aarch64':
                if kwargs.get('profile') is not None:
                    raise TypeError('Choose registered firmware, not a boot profile, for this AArch64 caller')
                from .routine_profile import prepare_aarch64
                allowed = {'firmware', 'sections', 'aarch64_caller', 'ram_fixture', 'patches', 'quantum', 'interrupts'}
                if args or set(kwargs) - allowed:
                    raise TypeError('Unsupported AArch64 preparation options: ' + str(set(kwargs) - allowed))
                inputs = prepare_aarch64(firmware, sections=kwargs['sections'], caller=kwargs.get('aarch64_caller'))
                return DriverHarness(inputs, ram_fixture=kwargs['ram_fixture'],
                                     patches=kwargs.get('patches', ()), quantum=kwargs.get('quantum', 1000),
                                     interrupts=kwargs.get('interrupts'))
            profile = selected_profile(kwargs.get('firmware'), kwargs.get('profile'))
            prepared = prepare(profile, stock_units=kwargs.get('stock_units', ()))
            if prepared.cpu_model == CORTEX_A7_RUNTIME_MODEL:
                from .armv7a_harness import Armv7aDriverHarness
                options = {key: value for key, value in kwargs.items() if key not in ('firmware', 'stock_units')}
                return Armv7aDriverHarness(*args, **dict(options, profile=prepared))
        return super().__new__(cls)

    def __init__(self, *, sections, ram_fixture, firmware=None, profile=None, cpu=0, quantum=1000, transaction_limit=4096,
                 patches=(), payloads=(), fetch_guard=False, data_overrides=(), cpu_identity=None,
                 devices=(), wires=None, scene=None, assets=None, irq_arbitration='unique', stock_units=()):
        if type(quantum) is not int or quantum < 1:
            raise ValueError('Driver quantum must be a positive integer')
        profile = prepare(selected_profile(firmware, profile), stock_units=stock_units)
        registered = registry.load(profile.firmware_id)
        if profile.update_sha256 != registered['source']['sha256']:
            raise ValueError('Resolved profile DAT differs from registry')
        if profile.ram_size < 0x200000:
            raise ValueError('Driver profile requires at least 2 MiB DRAM')
        names = tuple(sections)
        if not names or len(set(names)) != len(names):
            raise ValueError('Choose distinct mapped section names')
        board = HarnessBoard(profile=profile, quantum=quantum, cpu=cpu, devices=devices,
                             wires=wires, scene=scene, assets=assets, irq_arbitration=irq_arbitration)
        images = []
        for name in names:
            if name == 'rom':
                images.append(CodeImage('rom', profile.rom_address, board.rom, readonly=True))
                continue
            entries = [item for item in profile.sections if item['name'] == name]
            if len(entries) != 1:
                raise ValueError('Unknown mapped section: ' + str(name))
            section = entries[0]
            data = profile.section_bytes(section)
            images.append(CodeImage(name, section['address'], data))
        size = profile.ram_size
        inputs = HarnessInputs(board=board, memory=board.memory_layout, images=tuple(images),
            reserved_images=tuple((item['address'], item['address'] + item['size'])
                                  for item in profile.sections),
            caller=CallerLayout(size - 0x10000, size - 0x100000, (size - 0x200000, size - 0x101000)),
            symbols=CorpusSymbols(profile.firmware_id),
            observed_memory=tuple(board.harness_memory['observed']), irq_cores=(0, 1),
            identity=profile.identity)
        super().__init__(inputs, ram_fixture=ram_fixture, cpu=cpu, transaction_limit=transaction_limit,
                         patches=patches, payloads=payloads, fetch_guard=fetch_guard,
                         data_overrides=data_overrides, cpu_identity=cpu_identity)
