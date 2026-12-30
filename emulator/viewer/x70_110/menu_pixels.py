"""Match a choice's live stock cursor to its OSD-memory highlight.

The popup geometry is stock's seven-slot template with the parent's window
capacity (lib/menu's conformance cursor oracle). The native retry-09 image
highlighted 16:9 at y=168 while raw cursor 4 selected 65:24 at y=216.
"""
from .. import menu_pixels as pixels
from functools import lru_cache
from io import BytesIO
from PIL import Image
import numpy as np


@lru_cache(maxsize=2)
def themed_grid_cursor_pixels(png, *, cursor, theme, rows, columns):
    """Match the selected Q plate where flat themes replace stock triangles.

    Sample the blank strip above each tile's glyphs: Cupertino lifts a light
    glass plate; Teenage and EVA use an orange face. Require exactly one
    selected plate and the current native cursor, including on stale frames.
    """
    image = Image.open(BytesIO(png)).convert('RGBA')
    if image.size != (720, 480) or (rows, columns) != (4, 4) or not 0 <= cursor < rows * columns:
        raise RuntimeError('Grid cursor exceeds the checked LCD geometry')
    if theme not in (2, 3, 4):
        raise ValueError('Unknown flat Q theme')
    selected = []
    for index in range(rows * columns):
        x, y = 90 + index % columns * 180, 64 + index // columns * 96
        samples = image.crop((x - 8, y - 1, x + 9, y + 2)).get_flattened_data()
        def highlighted(pixel):
            red, green, blue, alpha = pixel
            return (min(red, green, blue) >= 140 and alpha >= 150 if theme == 2
                    else red >= 160 and red - green >= 60 and red - blue >= 100 and alpha >= 200)
        if sum(highlighted(pixel) for pixel in samples) > len(samples) * .8:
            selected.append(index)
    return dict(kind='themed-grid-cursor', theme=theme, cursor=cursor,
                visible=selected, passed=selected == [cursor])


def root_menu_pixels(image, *, opacity=100):
    if image.size != (720,480):
        raise RuntimeError('Menu tree exceeds the checked LCD geometry')
    alpha = image.convert('RGBA').getchannel('A').crop((40,80,640,380))
    assert opacity in (25, 50, 75, 100), opacity
    covered = sum(alpha.histogram()[240*opacity//100:]) / (600*300)
    return dict(kind='menu-tree-presence',opacity=opacity,covered_fraction=covered,passed=covered>.95)


def text_entry_keyboard_pixels(png, *, key):
    """Require the live key's unique stock plate, plus the text-entry field."""
    image=Image.open(BytesIO(png)).convert('RGB')
    if image.size!=(720,480) or not 0<=key<43:
        raise RuntimeError('Text keyboard exceeds the checked LCD geometry')
    # Stock three-page layout: 13 columns, three character rows, then the
    # cursor-left/right, DEL and SET plates. Sample above the glyphs.
    centers=[(124+45*(index%13),172+48*(index//13)) for index in range(39)]
    centers.extend(((128,340),(195,340),(270,340),(495,340)))
    selected=[]
    for index,(x,y) in enumerate(centers):
        sample=tuple(image.crop((x-2,y,x+3,y+3)).get_flattened_data())
        light=sum(min(pixel)>=180 and max(pixel)-min(pixel)<30 for pixel in sample)
        if light>len(sample)*.8:
            selected.append(index)
    field=tuple(image.crop((114,100,658,142)).get_flattened_data())
    white=sum(min(pixel)>=180 for pixel in field)/len(field)
    return dict(kind='text-entry-keyboard',key=key,selected=selected,
                field_white_fraction=white,passed=selected==[key] and white>.35)




# overlay_draw_advanced_category_notice draws these RAW CONVERSION settings
# through overlay_draw_value_list_panel instead of the centered value popup.
VALUE_LIST_SETTINGS = ('UI_SETP_RAW_DEV_FSIM', 'UI_SETP_RAW_DEV_WB', 'UI_SETP_RAW_DEV_WB_KELVIN',
                       'UI_SETP_RAW_DEV_COLOR', 'UI_SETP_RAW_DEV_HIGHLIGHT', 'UI_SETP_RAW_DEV_SHADOW')


def value_list_settings(camera):
    from tools.bringup.reference_inputs import firmware_document
    names = firmware_document(camera.catalog.entry, root=camera.catalog.root)['facts']['menu_setting_names']['value']
    return {names[name] for name in VALUE_LIST_SETTINGS}


def selected_choice_pixels(camera, png):
    active = camera.word(camera.symbols['menu_cursor'] + camera.inventory.menu['cursor_active'])
    if not active:
        return None
    menu = camera.menu()
    from .dialog_notice import message_pixels
    message = message_pixels(camera, png)
    if message is not None:
        return message
    from ..dialog_memory import owned_review
    review = owned_review(camera)
    if review is not None:
        return pixels.review_dialog_pixels(png, **review)
    keyboard=camera.symbols.get('FM_TextEntry_nativeState')
    if keyboard:
        if camera.inventory.symbol_sizes.get('FM_TextEntry_nativeState') != 4:
            raise ValueError('Unsupported published native text keyboard size')
        opened,layout,key,first=bytes(camera.board.read_memory(keyboard,4,0))
        if opened not in (0,1) or layout>=3 or key>=43 or first>63:
            raise ValueError('Invalid published native text keyboard state')
        if opened:
            return text_entry_keyboard_pixels(png,key=key)
    if menu['pointer'] in (camera.symbols.get('ui_shooting_menu_node'),
                           camera.symbols.get('ui_setup_menu_node'),
                           camera.symbols.get('ui_menu_tabs_node')):
        # Root cursor/page fields precede the tree's actual paint. A REC HUD
        # can complete in that interval and must not qualify as an open menu.
        opacity = 100
        if ('opacity_menu' in camera.symbols and
                camera.session.state_reader(camera.board)['ui']['mode'] == camera.catalog.modes['record']):
            opacity = camera.word('opacity_menu')
        return root_menu_pixels(Image.open(BytesIO(png)), opacity=opacity)
    if menu['pointer'] == camera.symbols.get('x70_qfn_fn_view'):
        return pixels.fn_panel_pixels(png, cursor=menu['cursor'])
    editing = menu['pointer'] == camera.symbols.get('ui_edit_quick_menu_node')
    if editing or menu.get('menu_id') == 0xad:
        # The stock Q template's marker centers are also checked by
        # lib/resources/tests/render_qfn.py's independent conformance oracle.
        grid = camera.catalog.grid
        theme = camera.word('x70_menu_style_selected') if 'x70_menu_style_selected' in camera.symbols else 0
        if theme in (2, 3, 4):
            return themed_grid_cursor_pixels(png,
                cursor=menu['selected_item']['value'] if editing else menu['cursor'],
                theme=theme, rows=grid['rows'], columns=grid['columns'])
        return pixels.grid_cursor_pixels(png,
            cursor=menu['selected_item']['value'] if editing else menu['cursor'],
            rows=grid['rows'], columns=grid['columns'], origin=(90, 53), spacing=(180, 96))
    nodes = camera._nodes()
    parents = [owner for owner, item in camera.inventory.items.items()
               if (item.get('parent') or nodes.get(item.get('parent_item'))) == menu['pointer']]
    if parents and menu.get('type_code') == 0 and menu['rows_per_page'] == 6:
        if dialog := pixels.confirmation_dialog_pixels(png):
            return dialog
        if menu['pointer'] not in nodes.values() and sum(status < 3 for status in menu['item_statuses']) < 6:
            # Native short lists, including Film Simulation BKT, use the
            # centered seven-slot renderer. Sample across the menu width so
            # long labels cannot hide the highlight. Mounted mod pages keep row 5.
            return pixels.tree_row_pixels(menu, png, capacity=7, raw_develop=pixels.raw_develop(camera, menu))
        return pixels.tree_row_pixels(menu,png,raw_develop=pixels.raw_develop(camera, menu))
    compiled = pixels.compiled_popup_pixels(camera,menu,png,nodes=nodes)
    if compiled is not None:
        return compiled
    # K shares WHITE BALANCE's menu ID but uses the temperature carousel,
    # not the centered value-popup template (ov48_draw_status_panel_01b0915c).
    # Its selected plate is OSD (540, 218), 100 x 44; LCD x610 precedes
    # the digits and arrows. The plate stays centered while choices scroll.
    if menu.get('menu_id') == 1 and menu.get('setting_id') == 0x174:
        return pixels.highlight_pixels(png, 216, (0, 440), column=610) | dict(
            kind='kelvin-picker', cursor=menu['cursor'])
    if pixels.raw_develop(camera, menu) and menu.get('setting_id') in value_list_settings(camera):
        return pixels.value_list_choice_pixels(menu, png)
    parent = menu.get('parent_pointer')
    # ui_menu_classify_report_destination (0x8a0a8c): a standard child
    # retaining its parent's menu ID is a value popup, including choices
    # that open another card. DIRECT/Fn and VALLIST have other templates.
    if (menu.get('type_code') == 0 and menu.get('menu_id') and parent
            and camera.word(parent) == menu['menu_id']):
        # A completed display wait can publish the empty popup background
        # before stock draws its rows. Require the live choice's band too.
        return pixels.popup_choice_pixels(menu, png, capacity=camera.word(parent + 12)) | dict(
            kind='stock-popup')
    return None
