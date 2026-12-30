"""Hooks at stock sites core 1 runs (decomp/mods/CROSS_CORE.md, "What the build checks").

mod_core1_code.py checks the code core 1 runs, starting from the FM_CORE1_CODE records. A hook at a stock site is
core-1 code when stock runs that site on core 1, and nothing in the mods says so: without a record its handler is
checked as CPU0 code, and its cached storage shares lines with core 1's copy (lib/exposure's movie shutter stored a
cached word from the solver's call on both cores). decomp/mods/core1-stock-sites.json lists, by processor, the stock
functions known to run on core 1, each with its evidence. This check refuses a hook in a listed function, or an
override of one, whose handler core 1's checked code does not include.

A listed name has to be a stock symbol. The readable source (X70 1.10 for EXR II) has every name, and its link
refuses a list entry it lacks; a port's symbol map may lack some, where the site cannot be hooked by name either.
decomp/tools/test_mod_core1_sites.py checks the same without a build."""
import json
from pathlib import Path

SITES = Path(__file__).resolve().parents[1] / 'mods' / 'core1-stock-sites.json'
# Hook kinds that put mod code at a stock site (decomp/mods/include/fm_hook.h): BL, B, OVERRIDE, INSN, CALL,
# INSN_CALL, LONG_BRANCH and ENTRY. A WORD or PTR record changes data, and FINI runs at unload.
CODE_KINDS = frozenset((1, 2, 4, 5, 8, 11, 12, 13))
OVERRIDE = 4


def listed(processor, path=SITES):
    """{stock function: evidence} for a processor; empty when none of its stock code is known to run on core 1."""
    sites = json.loads(Path(path).read_text())
    for name, functions in sites.items():
        for function, evidence in functions.items():
            if not isinstance(evidence, str) or not evidence.strip():
                raise ValueError(f'{path}: {name} {function} has no evidence')
    return sites.get(processor, {})


def unknown(functions, names):
    """The listed functions `names` does not have, sorted. A misspelled or renamed entry matches no hook, so the
    check would stop looking at that site without a word."""
    return sorted(set(functions) - set(names))


def stock_function(symbolized):
    """The function of a symbolized stock address: "name" or "name+0xOFF" (decomp.tools.mod.symbolizer)."""
    return symbolized.partition('+')[0]


def check(records, core1, symbolize, functions):
    """Problems, one per hook: `records` are the linked hook records with their resolved stock sites, `core1(address)`
    says whether core 1's checked code includes the mod function at an address, `symbolize` names a stock address and
    `functions` is listed()'s answer for the image's processor."""
    problems = []
    for record in records:
        if record['kind'] not in CODE_KINDS:
            continue
        site = record['stock_address'] if record['kind'] == OVERRIDE else record['address']
        function = stock_function(symbolize(site))
        if function in functions and not core1(record['value']):
            problems.append(
                f"{record.get('mod') or 'a mod'}: {record['name']} is hooked at 0x{site:08x} in {function}, which "
                f'stock runs on core 1 ({functions[function]}). Record it with FM_CORE1_CODE({record["name"]}) so '
                'the build checks what it reaches (decomp/mods/CROSS_CORE.md)')
    return problems
