"""Explicit single-site contract for an emulator-only XPP runtime hook probe.

The ordinary Body keeps its zero-hook profile. This opt-in contract permits one
reviewed instruction hook and exactly one four-byte external read, never a
general stock-memory window. Firmware addresses come from the mod target.
"""
from dataclasses import asdict, dataclass
import struct


@dataclass(frozen=True)
class HookProfile:
    name: str
    firmware: str
    firmware_sha256: str
    symbol: str
    address: int
    old: int
    handler: str

    def __post_init__(self):
        if any(not isinstance(value, str) or not value for value in (
                self.name, self.firmware, self.symbol, self.handler)):
            raise ValueError('hook profile names must be nonempty strings')
        if (not isinstance(self.firmware_sha256, str) or len(self.firmware_sha256) != 64
                or any(c not in '0123456789abcdef' for c in self.firmware_sha256)):
            raise ValueError('hook profile needs the exact firmware SHA-256')
        if type(self.address) is not int or not 0 < self.address <= 0xfffffffc or self.address & 3:
            raise ValueError('hook site must be an aligned nonzero 32-bit address')
        if type(self.old) is not int or not 0 <= self.old <= 0xffffffff:
            raise ValueError('hook old word must be a 32-bit integer')

    @classmethod
    def from_target(cls, target, name):
        row = (target.get('runtime', {}).get('hook_profiles') or {}).get(name)
        if not isinstance(row, dict) or row.get('kind') != 'insn' or row.get('emulator_only') is not True:
            raise ValueError('no emulator-only instruction hook profile with that name')
        number = lambda value: int(value, 0) if isinstance(value, str) else value
        return cls(name, target['firmware'], target['firmware_sha256'], row['symbol'],
                   number(target['symbols'][row['symbol']]), number(row['old']), row['handler'])

    def identity(self):
        return asdict(self)

    def check_image(self, facts, data, code_size):
        """Check hook/table identity and return its validated owned entry point."""
        hooks = facts.get('hooks')
        if not isinstance(hooks, list) or len(hooks) != 1 or not isinstance(hooks[0], dict):
            raise ValueError('hook profile requires exactly one hook')
        hook = hooks[0]
        if hook.get('address') != self.address or hook.get('old') != self.old:
            raise ValueError('hook site or original word differs from the declared profile')
        new = hook.get('new')
        if type(new) is not int or not 0 <= new <= 0xffffffff or new >> 24 != 0xea:
            raise ValueError('hook replacement must be an unconditional A32 branch')
        displacement = (new & 0xffffff) << 2
        if displacement & 0x2000000:
            displacement -= 0x4000000
        destination = self.address + 8 + displacement
        base = facts['link_base']
        if not base < destination < base + code_size or destination & 3:
            raise ValueError('hook branch must enter the owned immutable prefix after control')
        table = facts.get('hook_table')
        if not isinstance(table, dict) or table.get('address_bytes') != 4:
            raise ValueError('hook profile requires the standard A32 word table')
        offset = table.get('offset')
        if type(offset) is not int or offset & 3 or not 0 <= offset <= min(code_size, len(data)) - 16:
            raise ValueError('hook table and count must be inside the immutable prefix')
        if struct.unpack_from('<4I', data, offset) != (self.address, self.old, new, 1):
            raise ValueError('image hook table or count differs from its metadata')
        return destination
