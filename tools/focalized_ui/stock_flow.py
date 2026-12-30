"""Read the stock flow's first word using phase names from its C owner."""
from dataclasses import dataclass
from functools import lru_cache
import json
import re

from tools import firmware_registry as registry


@dataclass(frozen=True)
class StockFlowProtocol:
    symbol: str
    phases: dict[str, int]
    pending: frozenset[int]
    entered: frozenset[int]

    def read(self, camera):
        return camera.word(self.symbol)


def enum_values(source: str, name: str) -> dict[str, int]:
    """Resolve integer assignments and implicit successors; reject other syntax."""
    source = re.sub(r'/\*.*?\*/|//[^\n]*', '', source, flags=re.S)
    match = re.search(r'\benum\s+' + re.escape(name) + r'\s*\{([^}]+)\}', source)
    if match is None:
        raise ValueError(f'Missing C enum {name}')
    result = {}
    value = -1
    for member in match[1].split(','):
        if not member.strip():
            continue
        declaration = re.fullmatch(r'\s*([A-Za-z_]\w*)(?:\s*=\s*(0[xX][0-9a-fA-F]+|[0-9]+))?\s*', member)
        if declaration is None:
            raise ValueError(f'Unsupported {name} enumerator: {member.strip()}')
        value = int(declaration[2], 0) if declaration[2] else value + 1
        if declaration[1] in result:
            raise ValueError(f'Duplicate {name} enumerator: {declaration[1]}')
        result[declaration[1]] = value
    if len(set(result.values())) != len(result):
        raise ValueError(f'{name} phases must have distinct values')
    return result


def resolve_stock_flow(spec, root=registry.ROOT):
    source = (root / spec['source']).read_text()
    phases = enum_values(source, spec['enum'])
    # Reading the run symbol reads its phase without a separately published copy.
    run = re.search(r'\bstruct\s+stock_run\s*\{\s*(?:/\*.*?\*/\s*)?enum\s+'
                    + re.escape(spec['enum']) + r'\s+phase\s*;', source, flags=re.S)
    symbol = re.search(r'\}\s*' + re.escape(spec['symbol']) + r'\s*;', source)
    if run is None or symbol is None:
        raise ValueError('Stock flow protocol requires the run phase as its first word')
    groups = [spec[name] for name in ('pending', 'entered')]
    names = [name for group in groups for name in group]
    if len(names) != len(set(names)) or set(names) != set(phases):
        raise ValueError('Stock flow phase names differ from the C enum: '
                         f'missing={sorted(set(phases) - set(names))}, '
                         f'unknown={sorted(set(names) - set(phases))}')
    values = [frozenset(phases[name] for name in group) for group in groups]
    return StockFlowProtocol(spec['symbol'], phases, *values)


@lru_cache(maxsize=None)
def stock_flow_protocol(firmware):
    entry = registry.load(firmware)
    facts = json.loads(registry.path(entry, 'menu_parity').read_text())
    return resolve_stock_flow(facts['protocol']['stock_flow'])
