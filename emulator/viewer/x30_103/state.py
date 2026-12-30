"""X30 1.03 checked facts, probe plan and strict REC boot.

UI fields, readiness and REC predicates are the bring-up strict-REC ones
(tools.bringup.strict_rec) over firmware/x30/1.03/facts.json.
"""
from __future__ import annotations

from functools import cache
import json
from tools import stock_facts

FIRMWARE_ID = 'x30-103'


@cache
def selected():
    """The registered firmware's facts document and probe plan, identity-checked."""
    from tools import firmware_registry as registry
    from tools.bringup.probe_plan import prepare
    entry = registry.load(FIRMWARE_ID)
    document = json.loads(stock_facts.firmware_file(entry, 'facts.json').read_text())
    if document['firmware_id'] != entry['id'] or document['firmware_sha256'] != entry['source']['sha256']:
        raise ValueError('Facts differ from the registered firmware')
    return entry, document, prepare(FIRMWARE_ID)


def ui_state(board):
    from tools.bringup.strict_rec import state, ready
    _, document, plan = selected()
    value = state(board, document, plan)
    return dict(mode=value['ui_mode'], system_mode=value['system_mode'], menu_active=value['menu_active'],
                menu_node=value['menu_node'], cursor=value['cursor'],
                pending=value['pending_mode'] or value['readiness']['pending'],
                busy=bool(board.nand.state()['busy']), rec_ready=ready(value, plan))


def boot(run, *, image_build=None):
    """Strict cold boot to idle REC by the body's execution recipe."""
    import asyncio
    from tools.bringup.emulator_target import RECIPES
    from tools.bringup.strict_rec import boot as strict_boot
    _, document, plan = selected()
    return asyncio.run(strict_boot(document, plan, run, image_build=image_build,
                                   instruction_limit=RECIPES[FIRMWARE_ID].boot_instructions))
