"""Passive X70 media ownership using the existing published UI observers."""
from functools import lru_cache
from hashlib import sha256
import json
import struct
from typing import NamedTuple


# The scenes whose menus Focalized UI replaces while its menu style is selected.
FOCALIZED_MENU_SCENES = ('UILIB_SUB_SCR_RECMENU', 'UILIB_SUB_SCR_SETUP',
                         'UILIB_SUB_SCR_PLAYMENU', 'UILIB_SUB_SCR_RECQMENU')

STILL_PICTURE_SCENES = ('UILIB_SUB_SCR_OSDOFF_NOERR', 'UILIB_SUB_SCR_CONTSAVE')


@lru_cache(maxsize=8)
def stock_scene_names(firmware_id):
    """The firmware's checked UILIB scene names, read once per image."""
    from tools.bringup.locators.corpus import Corpus
    from tools.bringup.locators.menu_scenes import names
    return names(Corpus(firmware_id))


class RenderSurfaceDimensions(NamedTuple):
    width: int
    height: int
    buffers: tuple[int, int]
    allocation: int


class RenderSurfacePlaneMatch(NamedTuple):
    stage: int
    buffer: int
    source: str
    width: int
    height: int
    allocation: int


def render_surface_dimensions(camera):
    """Read the six typed native RenderSurfaceDimensions from target RAM."""
    table = camera.symbols.get('render_surface_dimensions')
    if table is None:
        return None
    data = camera.board.read_memory(table, 6 * 16, 0)
    if len(data) != 6 * 16:
        return None
    return tuple(RenderSurfaceDimensions(width, height, (first, second), allocation)
                 for width, height, first, second, allocation in struct.iter_unpack('<HHIII', data))


def match_render_surface_plane(plane, surfaces):
    """Match actual scanout geometry/source to one native surface allocation."""
    if (not surfaces or plane.get('layer') != 1 or plane.get('channel') != 0
            or plane.get('origin') != [0, 0] or plane.get('alpha_field') != 128):
        return None
    for stage, surface in enumerate(surfaces):
        for index, source in enumerate(surface.buffers):
            if (source and plane.get('source') == hex(source & 0x3fffffff)
                    and plane.get('width') == surface.width and plane.get('height') == surface.height
                    and plane.get('stride_bytes') == surface.width * 4):
                return RenderSurfacePlaneMatch(stage, index, plane['source'], surface.width,
                                               surface.height, surface.allocation)
    return None


def stock_menu_ownership(camera, scanout, *, style, opened, q, transition, compositor_owned, active, page,
                         handed_off=False):
    """Return factual stock-menu identity only with an active native OSD plane."""
    if (style not in range(6) or compositor_owned is not False or opened is not False
            or q is not False or (transition is not False and not handed_off)):
        return None
    if active is not True:
        # On MENU STYLE handoff the cursor can retire before RECMENU's
        # allocated OSD leaves scanout. Its native scene still owns that menu.
        record_menu = stock_scene_names(camera.catalog.firmware_id).get('UILIB_SUB_SCR_RECMENU')
        if (record_menu is None or page.get('current_page') != record_menu
                or page.get('ui_mode') != camera.catalog.modes['setup']):
            return None
    menu = camera.menu()
    pointer = menu.get('pointer')
    if (menu.get('owner') != 'stock' or type(pointer) is not int or pointer <= 0
            or type(menu.get('menu_id')) is not int or not menu.get('raw_items')):
        return None
    planes = [plane for plane in scanout.get('graphics', []) if plane.get('visible', True)]
    if not planes:
        return None
    surfaces = render_surface_dimensions(camera)
    if surfaces is None:
        return None
    matches = [match_render_surface_plane(plane, surfaces) for plane in planes]
    if any(match is None or match.allocation == 0 for match in matches):
        return None
    # Stock style is stock's own menu. Focalized style replaces these pages,
    # so only deeper native pages and pickers may still show stock's menu.
    replaced = False
    if style == 5:
        try:
            scenes = stock_scene_names(camera.catalog.firmware_id)
        except (OSError, ValueError):
            return None
        replaced = page.get('current_page') in {scenes.get(role) for role in FOCALIZED_MENU_SCENES}
    return dict(pointer=hex(pointer), menu_id=menu['menu_id'], screen_kind=menu.get('screen_kind'),
                replaced=replaced,
                planes=[dict(stage=match.stage, buffer=match.buffer, source=match.source,
                             width=match.width, height=match.height, allocation=hex(match.allocation))
                        for match in matches])


def stock_native_screen(camera, scanout, *, page, stock_osd):
    """A named stock scene with its own OSD, outside Focalized UI's menu pages."""
    current = page.get('current_page')
    try:
        scenes = stock_scene_names(camera.catalog.firmware_id)
    except (OSError, ValueError):
        return None
    if current in {scenes.get(role) for role in FOCALIZED_MENU_SCENES}:
        return None
    role = next((role for role, scene in scenes.items() if scene == current), None)
    if role is None:
        return None
    source = stock_osd.get('source')
    planes = {plane.get('source') for plane in scanout.get('graphics', []) if plane.get('visible', True)}
    if source is None or source not in planes:
        return None
    return dict(role=role, source=source)


def record_surface_composition(camera, scanout, probe):
    """Named recording/playback transitions, joined to native plane ownership.

    OSDOFF_NOERR is also selected during a still capture. The COLOR CHROME
    FX BLUE recording reached it first with the scene alone, then with the
    stock OSD's Snap Focus/build badges over the native capture blackout.
    """
    from emulator.scanout import main_plane_state
    mode = probe.get('ui_mode')
    if mode not in (camera.catalog.modes['record'], camera.catalog.modes['play']):
        return None
    scenes = stock_scene_names(camera.catalog.firmware_id)
    save_roles = ('UILIB_SUB_SCR_MOVIESAVE', 'UILIB_SUB_SCR_CONTSAVE')
    if mode == camera.catalog.modes['record']:
        roles = ('UILIB_SUB_SCR_RECSTART', *STILL_PICTURE_SCENES, 'UILIB_SUB_SCR_LCDOFF',
                 'UILIB_SUB_SCR_RECMODE_OSDOFF', 'UILIB_SUB_SCR_RECMODE_INFO', *save_roles)
    elif mode == camera.catalog.modes['play']:
        # photo_information_screen() covers the INFO pages only. Normal
        # playback and its DCF traversal already show decoded photographs.
        families = ('UILIB_SUB_SCR_PLAYSTART', 'UILIB_SUB_SCR_PLAYMODE', 'UILIB_SUB_SCR_PLAYINFO')
        # ZOOMMODE can publish the decoded JPEG alone before the locator
        # appears. Require the same native plane evidence as PLAYMODE.
        roles = ('UILIB_SUB_SCR_LCDOFF', 'UILIB_SUB_SCR_PLAYFASTFORWARD', 'UILIB_SUB_SCR_ZOOMMODE',
                 *(role for role in scenes if role.startswith(families)))
    else:
        return None
    for role in roles:
        page = scenes.get(role)
        if page is not None and probe.get('current_page') == page:
            # The saving screens must show the native main plane. A still
            # capture's CONTSAVE can instead own the full review plane, which
            # only the native still picture check below may qualify.
            save_unowned = role in save_roles and (
                not main_plane_state(scanout) or scanout.get('declared_backdrop_used'))
            if save_unowned and role not in STILL_PICTURE_SCENES:
                return None
            planes = [plane for plane in scanout.get('graphics', []) if plane.get('visible', True)]
            if not planes and main_plane_state(scanout) and not scanout.get('declared_backdrop_used'):
                return dict(current_page=page, role=role,
                            source_kind='native main plane without menu graphics')
            if role == 'UILIB_SUB_SCR_LCDOFF' and not planes and not main_plane_state(scanout):
                return dict(current_page=page, role=role, source_kind='native LCDOFF without visible planes')
            # DISP/BACK updates the target display mode before the clean REC
            # scene leaves scanout. Only its actual graphics-free sensor frame
            # qualifies during that handoff.
            if role == 'UILIB_SUB_SCR_RECMODE_OSDOFF':
                return None
            if not planes:
                return None
            if role == 'UILIB_SUB_SCR_RECSTART' and (
                    not main_plane_state(scanout) or scanout.get('declared_backdrop_used')):
                return None
            # The capture page's callback (X70 1.10, 0x19f0ef8) suppresses
            # stock OSD messages; resident badges can still paint its buffer.
            # A capture can change the saved shadow before scanout flips.
            # Identify the actual allocation in RenderSurfaceDimensions
            # (render_transition.c), rather than trusting that newer shadow.
            plane = planes[0]
            capture_started = getattr(camera, 'still_capture_in_progress', None)
            if (role in STILL_PICTURE_SCENES and capture_started is not None
                    and capture_started(role) and not main_plane_state(scanout)
                    and plane.get('layer') == 0 and plane.get('channel') == 0
                    and plane.get('packing') == 'yycbcr' and plane.get('alpha_field') == 128
                    and plane.get('origin') == [0, 0] and plane.get('enabled') is True
                    and plane.get('configured') is True and plane.get('source')
                    and plane['width'] == scanout['width'] and plane['height'] == scanout['height']
                    and plane['stride_bytes'] == plane['width'] * 2):
                picture = dict(current_page=page, role=role, source=plane['source'],
                               source_kind='native still image on the full review plane')
                if len(planes) == 1:
                    return picture
                if len(planes) == 2:
                    overlay = planes[1]
                    match = match_render_surface_plane(overlay, render_surface_dimensions(camera))
                    if (match is not None and match.allocation and overlay.get('enabled') is True
                            and overlay.get('configured') is True
                            and overlay.get('packing') == 'ABGR byte order, byte 0 straight alpha'):
                        return picture | {'stock_osd': match._asdict()}
            if save_unowned or len(planes) != 1:
                return None
            match = match_render_surface_plane(plane, render_surface_dimensions(camera))
            if match is not None:
                return dict(current_page=page, role=role,
                            stock_osd=dict(stage=match.stage, buffer=match.buffer, source=match.source,
                                           width=match.width, height=match.height,
                                           allocation=hex(match.allocation)),
                            source_kind='native stock OSD allocation on named image surface')
            return None
    return None


def observe(camera, frame):
    from .focalized_ui_display import GL_OPENING, GL_RUNNING, GL_CLOSING
    display, menu, board = camera.focalized_ui_display, camera.focalized_ui_menu, camera.board
    compositor = display.owns_display(board) if display is not None else None
    session = display.session_state(board) if display is not None else None
    presented = display.frame_count(board) if display is not None else None
    # The shared compositor can belong to another renderer while Focal's own
    # display is closed. Its claim alone is not positive Focal ownership.
    scanout = json.loads(frame.state)
    active_display = compositor is True and session in (GL_OPENING, GL_RUNNING, GL_CLOSING)
    retained = display.retained_scanout(board, scanout) if active_display and not presented else None
    owns = active_display and bool(presented or retained)
    opened = menu.open(board) if menu is not None else False
    q = menu.native_q(board) if menu is not None else False
    transition = menu is not None and (menu.entering(board) or menu.pending(board) or menu.stock_shown(board))
    # A handoff is stock's screen: the app left it and BACK returns to the app.
    handed_off = menu is not None and menu.handing_off(board)
    # Native navigation identifies a menu surface only, never its owner.
    active = camera.menu_active()
    style_address = camera.symbols.get('x70_menu_style_selected')
    style = camera.word(style_address) if style_address is not None else None
    ui_page = camera.ui_page_state()
    stock_menu = stock_menu_ownership(camera, scanout, style=style, opened=opened, q=q,
        transition=transition, compositor_owned=compositor, active=active, page=ui_page,
        handed_off=handed_off)
    live_state = camera.live_view_state()
    live = live_state is not None
    playback = camera.photo_information_screen() is not None
    composition = None
    stock_osd = None
    native_screen = None
    if not (opened or q or active or transition):
        # The scene-required live-view predicate deliberately excludes the
        # sensor-free INFO state. The existing native composition observer
        # also covers that non-menu display and its return handoff.
        probe = camera.render_probe()
        composition = camera.display_composition_state(probe, allow_current_osd_composition=True)
        if composition is None and not live and not playback:
            composition = record_surface_composition(camera, scanout, probe)
            if composition is None:
                stock_osd = camera.osd_memory.describe_buffer(scanout['instance'])
    # A session publishes OPEN once the compositor is shown, before its first
    # frame reaches scanout. Until then the captured pixels are still stock's
    # display, so that opening frame is not the app's menu frame.
    opening = opened and compositor is True and not presented
    visible = bool(owns or q or transition or stock_menu or
                   ((opened or active) and not opening))
    if not visible and not live and not playback and stock_osd is not None:
        native_screen = stock_native_screen(camera, scanout, page=ui_page, stock_osd=stock_osd)
        visible = bool(native_screen)
    if not visible and not live and not playback and composition is None:
        visible = None  # Unknown native surfaces must not qualify as live view.
    surface = ('q' if q else 'transition' if transition else 'menu' if visible
               else 'unknown' if visible is None else 'playback' if playback
               else 'live-view' if live else 'record-composition')
    if opened and not opening:
        description = menu.describe(board)
        if description is not None:
            surface = description.kind
    elif stock_menu is not None and stock_menu['screen_kind']:
        surface = stock_menu['screen_kind']
    elif native_screen is not None:
        surface = 'native'
    # Fingerprint the *selected visible* native graphics, not a stock cursor.
    # Retained menu pixels cannot become non-menu proof merely by closing a flag.
    from tools.walkthroughs.display import graphics_bytes
    digest = sha256()
    planes = [plane for plane in scanout.get('graphics', []) if plane.get('visible', True)]
    for plane in planes:
        digest.update(json.dumps({key: plane.get(key) for key in
            ('layer', 'channel', 'width', 'height', 'origin', 'alpha_field')}, sort_keys=True).encode())
        digest.update(graphics_bytes(camera, plane))
    owner = ('focalized' if owns is True or (handed_off and stock_menu is None and presented) else
             # The app handed this screen to stock: a stock screen it has no
             # replacement for, even when it shares a replaced scene's page
             # (the ISO list and its profile settings live under RECMENU).
             'native' if handed_off and stock_menu else
             'stock' if stock_menu and stock_menu.get('replaced') else
             'native' if stock_menu or native_screen else 'unknown')
    # A retained GL session can claim the compositor before its first
    # displayed flip. The recorder may defer that sampling boundary until
    # there is an observed owner for the new view.
    proof = dict(menu_visible=visible, owner=owner,
        style=style, menu_open=bool(opened), q=bool(q), transition=bool(transition),
        surface=surface, presented_frames=presented, retained_scanout=retained, display_session=session,
        compositor_owned=compositor, live_view=live, playback=playback,
        record_composition=composition, ui_page=ui_page, scanout=scanout, stock_osd=stock_osd,
        stock_menu=stock_menu, native_screen=native_screen,
        graphics_sha256=digest.hexdigest() if planes else None,
        instructions=board.instructions, virtual_ticks=board.virtual_ticks)
    if (style == 5 and live and opened and not q and compositor is True
            and session in (GL_OPENING, GL_RUNNING) and presented == 0):
        proof['first_menu_frame_pending'] = True
    return proof
