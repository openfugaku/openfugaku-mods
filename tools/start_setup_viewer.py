#!/usr/bin/env python3
"""Boot stock firmware and serve guest-rendered menu controls.

PYTHONPATH=fujimod/bindings/python/python:. .venv/bin/python tools/start_setup_viewer.py

The default uses captured ROM and the declared rec-ui peripheral profile. A
portable SETUP snapshot can skip that prefix; its model identity is checked by
the native checkpoint loader. No camera I/O or guest memory writes are used.
"""
from __future__ import annotations

import argparse
import ast
import json
from pathlib import Path
import subprocess
from uuid import uuid4

ROOT = Path(__file__).resolve().parents[1]




def require_running(state):
    if state.get('failure') or state.get('execution_error'):
        raise RuntimeError('Stock SETUP boot stopped: ' + json.dumps(
            state.get('failure') or state['execution_error']))
    return state


def enter_shooting_menu(session):
    """Enter the shooting menu and wait for its native readiness events."""
    from fujimod.emulator.waits import wait_until

    board = session.board

    def word(address):
        return int.from_bytes(board.read_memory(address, 4), 'little')

    def ready():
        # ui_names_tail.c names 0xe3 UILIB_SUB_SCR_RECMENU. Cursor metadata
        # can already name this root while the REC overlay is still shown.
        return (word(0xcbd3e0) == 3 and not word(0xcbd3ec)
                and not word(0xcbf3a0) and word(0xc91c68)
                and word(0xc90900) == 0xa9cc2c
                and int.from_bytes(board.read_memory(0x18d10c8, 2), 'little') == 0xe3
                and session.inputs.availability()['ready'])

    if not ready():
        require_running(session.press('menu'))
        wait_until(board, ready, 'idle shooting menu', instruction_limit=60_000_000)
    from emulator.viewer.x70_110.render import read_render_state

    wait_until(
        board, lambda: read_render_state(board)['ui_idle'],
        'shooting menu draw completion', instruction_limit=600_000_000)
    return require_running(session.sample(pixels=False, diagnostics=False))


def wait_for_setup_tabs(session):
    """Drain the requested REC → SETUP transition without sending more keys.

    UI mode 5 precedes rebuilding the tab list at C90900: REC's five rows
    can still hide D0..D2. Extra DOWN pulses during that interval can be
    consumed after the rebuild, skipping wrench 1 or wrapping back to REC.
    Keep the existing 180M-instruction allowance and watch the state read by
    the readiness predicate, so the wait ends on the guest's transition.
    """
    from fujimod.emulator.waits import wait_until

    board = session.board

    def word(address):
        return int.from_bytes(board.read_memory(address, 4), 'little')

    def ready():
        return (word(0xcbd3e0) == 5 and not word(0xcbd3ec)
                and not word(0xcbf3a0) and word(0xc90900) == 0xa9018c
                and word(0xc90910) == 3 and word(0xc90908) == 8)

    wait_until(board, ready, 'SET-UP tabs', instruction_limit=180_000_000)
    return require_running(session.sample(pixels=False, diagnostics=False))


def boot_setup(session):
    """The bounded, observed stock REC → shooting menu → SETUP button path."""
    board = session.board
    board.run(65_002_000, pause_after=65_000_000)
    require_running(session.sample())
    enter_shooting_menu(session)
    for key in ('left', 'down', 'down', 'down', 'down', 'down'):
        require_running(session.press(key))
    wait_for_setup_tabs(session)
    state = require_running(session.press('right', render=True))
    if state['navigation']['render_settle']['status'] != 'finished-memory-frame':
        raise RuntimeError('Stock SETUP root draw did not complete')
    menu = state['navigation']['current_menu']
    if menu['pointer'] != 0xa93fe0 or menu.get('cursor') != 0:
        raise RuntimeError('Unexpected stock SETUP root descriptor')
    return state
