#!/usr/bin/env python3
"""HIGHLIGHT metering artwork, drawn by us in highlight-meter/icons/*.svg.

Brackets around a six-arm asterisk, one SVG per native role (picker 36x36,
Q 80x48, status 36x30, playback 60x30): a plate and one outlined subject,
keyed like stock role icons by tools.gvff_from_svg.keyed_icon, and
one icon-font glyph (icons/highlight-fdl.svg, F6FF) compiled by
tools.fdl_from_svg. No stock artwork is read: the firmware supplies only the
FONT_ICON loader and sizing hook sites below.

    .venv/bin/python -m tools.gvff_from_svg decomp/mods/highlight-meter/icons/highlight-q.svg --preview /tmp/q.png
"""
from __future__ import annotations
import hashlib
from pathlib import Path

ROOT=Path(__file__).resolve().parents[6]
from decomp.mods.lib.native_ui import instruction_site
from tools import fdl_from_svg, gvff_from_svg
from tools.fdl import stock_firmware

ICONS=ROOT/'decomp/mods/highlight-meter/icons'
ROLES=('picker','q','status','playback')
SIZES={'picker':(36,36),'q':(80,48),'status':(36,30),'playback':(60,30)}
HIGHLIGHT_FDL_CODE=0xf6ff
HIGHLIGHT_FDL_UNITS=800


def role_icons(directory,stem):
    """{role: GVFF bytes} compiled from DIRECTORY/STEM-ROLE.svg for every native role."""
    icons={}
    for role in ROLES:
        vector=gvff_from_svg.keyed_icon(gvff_from_svg.compile_svg(Path(directory)/f'{stem}-{role}.svg'))
        if vector.size!=SIZES[role]:raise ValueError(f'{stem}-{role}.svg is {vector.size}, not {SIZES[role]}')
        icons[role]=vector.serialize()
    return icons


def glyph_program(directory,stem,code,firmware=None):
    """(FDL program, code) compiled from DIRECTORY/STEM-fdl.svg for an unassigned FONT_ICON code."""
    from tools.fdl import FDL
    if FDL.from_firmware(firmware).glyph(code) is not None:raise ValueError(f'{code:#x} already assigned')
    return fdl_from_svg.compile_svg(Path(directory)/f'{stem}-fdl.svg'),code


def highlight_icons():
    return role_icons(ICONS,'highlight')


def highlight_fdl(firmware=None):
    return glyph_program(ICONS,'highlight',HIGHLIGHT_FDL_CODE,firmware)


# The guarded loader and 800-unit hooks below are independent of artwork.

def fdl_assets(firmware=None, *, glyphs=()):
    """One guarded FONT_ICON loader/sizing hook set for all supplied glyphs.

    Extra entries are (program, code, C symbol). Artwork stays with its owner;
    this mechanism preserves the same stock font identity and 800-unit metrics.
    """
    from tools.fdl import FDL
    firmware=firmware or stock_firmware()
    program,code=highlight_fdl(firmware)
    entries=[(program,code,'highlight_fdl_program'),*glyphs]
    if len({entry[1] for entry in entries})!=len(entries):raise ValueError('Duplicate FDL code')
    font=FDL.from_firmware(firmware)
    for blob,identifier,symbol in entries:
        if font.glyph(identifier) is not None:raise ValueError('FDL code already assigned')
        if not blob or not symbol.isidentifier():raise ValueError('Invalid FDL program/symbol')
    c='\n'.join('const unsigned char '+symbol+'[] = {'+','.join(str(v) for v in blob)+'};'
                for blob,_,symbol in entries)
    assembly=[];guards=[]
    def hook(address,name,expected,body):
        if firmware.u32(address)!=expected:raise ValueError(f'FDL stock guard changed at {address:#x}')
        assembly.extend([f'.section .text.{name},"ax"',f'.global {name}',f'.type {name},%function',
                         name+':',*body,f'.size {name}, .-{name}',
                         f'fm_hook_insn {instruction_site(address).expression}, {name}, {expected:#x}'])
        guards.append(dict(address=hex(address),expected=hex(expected),value=name))
    def match(register,name,fallback):
        body=[]
        for _,identifier,_ in entries:
            body += [f'movw ip, #{identifier}',f'cmp {register}, ip',f'beq {name}_font']
        return body+[f'b {fallback}',name+'_font:']
    for address,symbol,data,count,cursor in [
        (0x19b4ddc,'overlay_font_program_load_glyph',8,0x60,0x64),
        (0x19bc190,'overlay_font_raster_load_glyph',0x48,0xa0,0xa4)]:
        name='highlight_fdl_'+('program' if data==8 else 'raster')+'_load'
        body=['push {r1, ip}','mrs ip, cpsr','push {ip}',
              *match('r1',name,name+'_stock'),f'ldr ip, [r0, #{data}]',
              'cmp ip, #0x00640000',f'bne {name}_stock',
              'pop {ip}','msr cpsr_f, ip','add sp, sp, #8']
        for index,(blob,identifier,storage) in enumerate(entries):
            body += [f'movw ip, #{identifier}','cmp r1, ip',f'bne {name}_entry_{index+1}',
                     f'ldr ip, ={storage}',f'ldr r1, [r0, #{data}]','sub ip, ip, r1',
                     f'str ip, [r0, #{cursor}]',f'movw r1, #{len(blob)}',f'b {name}_outputs',
                     f'{name}_entry_{index+1}:']
        body += [name+'_outputs:',f'str r1, [r0, #{count}]','mov r1, #0',
                 'strh r1, [r2]','strh r1, [r3]','ldr ip, [sp]','strh r1, [ip]',
                 'ldr ip, [sp, #4]','strh r1, [ip]','mov r0, #1','bx lr',
                 name+'_stock:','pop {ip}','msr cpsr_f, ip','pop {r1, ip}',
                 'push {r4, r5, r6, r7, r8, r9, r10, fp}',f'b {symbol}+4','.ltorg']
        hook(address,name,0xe92d0ff0,body)
    for address,symbol,offset,backend,glyph in [
        (0x19bde20,'overlay_font_raster_render_bitmap',0x43c,'r4','ldr r0, [r6]'),
        (0x19bce90,'overlay_font_raster_glyph_advance',0x110,'r5','mov r0, r9')]:
        name='highlight_fdl_'+('bitmap' if backend=='r4' else 'advance')+'_units'
        body=['orr r3, r3, ip, lsl #8','push {r0, ip}','mrs ip, cpsr','push {ip}',
              glyph,*match('r0',name,name+'_done'),f'ldr ip, [{backend}, #0x48]',
              'cmp ip, #0x00640000',f'moveq r3, #{HIGHLIGHT_FDL_UNITS}',name+'_done:',
              'pop {ip}','msr cpsr_f, ip','pop {r0, ip}',f'b {symbol}+{offset:#x}']
        hook(address,name,0xe183340c,body)
    name='highlight_fdl_layout_properties'
    body=['push {ip}','mrs ip, cpsr','push {ip}',*match('r1',name,name+'_stock'),
          'ldr ip, [r0, #0x3c]','cmp ip, #0x00640000','movweq r1, #0xf091',
          name+'_stock:','pop {ip}','msr cpsr_f, ip','pop {ip}',
          'push {r4, r5, r6, r7, r8, r10, fp, lr}','b overlay_font_raster_property+4']
    hook(0x19bf240,name,0xe92d4df0,body)
    return dict(c=c,assembly='\n'.join(assembly),guards=guards,code=code,units=800,
                advance=2048,program_sha256=hashlib.sha256(program).hexdigest(),
                glyphs=[dict(code=identifier,symbol=symbol,sha256=hashlib.sha256(blob).hexdigest())
                        for blob,identifier,symbol in entries])
