#!/usr/bin/env python3
"""RAW HIGHLIGHT [→] metering artwork, drawn by us in raw-exposure/icons/*.svg.

The design: HIGHLIGHT's brackets around a bold right arrow with an
open 45-degree head, filling the same center footprint as HIGHLIGHT's
asterisk. One SVG per native role, compiled through highlight_icons.py's
role_icons, and one icon-font glyph (icons/raw-highlight-fdl.svg, F6FE).
No stock artwork is read.
"""
from __future__ import annotations
from pathlib import Path

ROOT=Path(__file__).resolve().parents[6]
from decomp.mods.lib.exposure.exr2.added_photometry import highlight_icons as highlight

ICONS=ROOT/'decomp/mods/raw-exposure/icons'
RAW_HIGHLIGHT_FDL_CODE=0xf6fe


def raw_highlight_icons():
    """{role: GVFF bytes} for picker, q, status and playback."""
    return highlight.role_icons(ICONS,'raw-highlight')


def raw_highlight_fdl(firmware=None):
    """(FDL program, code) of the RAW HIGHLIGHT glyph."""
    return highlight.glyph_program(ICONS,'raw-highlight',RAW_HIGHLIGHT_FDL_CODE,firmware)
