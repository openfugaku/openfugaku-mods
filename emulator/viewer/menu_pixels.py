"""Image checks shared by the checked native menu templates.

Only completed OSD PNGs and passive menu observations participate. These
checks never render replacement UI or modify guest/device state.
"""
from collections import Counter
from io import BytesIO
from functools import lru_cache
from itertools import groupby

from PIL import Image


@lru_cache(maxsize=4)
def _rgb_image(png):
    """Decode each recent captured PNG once for all pixel observations."""
    return Image.open(BytesIO(png)).convert('RGB')


@lru_cache(maxsize=4)
def _rgba_image(png):
    """Decode each recent captured PNG once for alpha-aware observations."""
    return Image.open(BytesIO(png)).convert('RGBA')


TREE_COLUMNS = tuple(range(94, 675, 12))
# RAW CONVERSION's list is a panel right of the preview, x248..698.
RAW_DEVELOP_COLUMNS = tuple(range(256, 687, 12))


@lru_cache(maxsize=4)
def _tree_row_pixel_scan(png, expected, window, columns=TREE_COLUMNS, *, gradient_platter=False):
    """Cache the pure image scan for one exact frame and row geometry."""
    image = Image.open(BytesIO(png)).convert('RGB')
    if image.size != (720, 480):
        raise RuntimeError('Menu tree exceeds the checked LCD geometry')

    def row_color(y):
        color, count = Counter(image.getpixel((x, y)) for x in columns).most_common(1)[0]
        return color if count > len(columns) // 2 else None

    def near(left, right):
        # CUPERTINO's selection plate is a vertical gradient (249 to 240):
        # one exact color per scanline, all within a few levels.
        return right is not None and max(abs(a - b) for a, b in zip(left, right)) <= 12

    rows = tuple(row_color(y) for y in range(*window))
    highlight = _highlight_colors(rows, expected, window)
    band = rows[expected - window[0]:expected - window[0] + 48]
    band_counts = Counter(color for color in band if color is not None)
    color, _ = band_counts.most_common(1)[0] if band_counts else (None, 0)
    count = sum(near(color, row) for row in band) if color is not None else 0
    total = sum(near(color, row) for row in rows) if color is not None else 0
    # Stock tree captions and icons cut into the white selection band. The
    # row-wide majority can briefly disappear at a glyph-heavy scanline, so
    # qualify a majority of slot rows while still requiring one unique band.
    # Some native highlights include both slot edges in the 49 sampled rows.
    passed = color is not None and count > len(band) // 2 and total <= 49
    if gradient_platter:
        # CUPERTINO paints the focused row with the near-white vertical
        # gradient from qart.py. Its dark unfocused platters cannot match it.
        def light(sample):
            return sample is not None and min(sample) >= 224 and max(sample) - min(sample) <= 8

        count = sum(map(light, band))
        passed = count > len(band) // 2 and sum(map(light, rows)) - count <= 1
    # Keep cached values immutable; callers receive fresh containers below.
    runs = tuple(tuple(run) for run in highlight['runs'])
    return highlight['expected_y'], runs, passed, color, count


def confirmation_dialog_pixels(png):
    """Recognize the stock two-button confirmation panel and its selection."""
    image = _rgb_image(png)
    if image.size != (720, 480):
        raise RuntimeError('Confirmation dialog exceeds the checked LCD geometry')
    header = tuple(image.crop((68, 24, 720, 72)).get_flattened_data())
    red = sum(r >= 160 and r - g >= 60 and r - b >= 60 for r, g, b in header)
    if red < len(header) * .7:
        return None
    dark = []
    for top in (240, 288):
        pixels = tuple(image.crop((158, top, 608, top + 48)).get_flattened_data())
        dark.append(sum(max(pixel) < 80 for pixel in pixels) / len(pixels))
    selected = [index for index, fraction in enumerate(dark) if fraction >= .4]
    return dict(kind='confirmation-dialog', selected=selected,
                dark_fractions=dark, passed=len(selected) == 1)


def raw_develop(camera, menu):
    """Whether `menu` is stock RAW CONVERSION or one of its pickers, which keep its menu id.

    The id is per body (X70 0x44, X100T 0x3d); the stock node's first word holds it."""
    node = camera.symbols.get('ui_raw_conversion_node')
    return node is not None and menu.get('menu_id') == camera.word(node)


def tree_row_pixels(menu, png, *, capacity=None, gradient_platter=False, raw_develop=False):
    # Captions, values and icons can cross any single column. Require one
    # unique selection band across a majority of the native row width.
    statuses, cursor = menu['item_statuses'], menu['cursor']
    if not 0 <= cursor < len(statuses) or statuses[cursor] >= 2:
        return dict(passed=False, error='Menu cursor selects an unavailable row')
    filtered = sum(status < 3 for status in statuses[:cursor])
    if menu['subcursor'] != filtered:
        return dict(passed=False, error='Raw and filtered menu cursors differ')
    if capacity is None:
        # Stock's menu tree: six rows from grid row 5 ((5-1)*24, X70) or
        # seven from grid row 4 (X-E2S), each 48 high.
        slots = menu['rows_per_page']
        origin = {6: 96, 7: 72}[slots]
        window = origin, origin + slots * 48
        expected = origin + filtered % slots * 48
        kind = 'menu-row'
    else:
        visible = sum(status < 3 for status in statuses)
        if not 1 <= capacity <= 7:
            raise RuntimeError('Choice popup has unresolved stock window geometry')
        slots = min(capacity, visible)
        # Short trees center on complete rows; an odd leading gap rounds up.
        origin = 48 + (7 - capacity) * 24 + (capacity - slots + 1) // 2 * 48
        expected = origin + (filtered - menu['value_cursor']) * 48
        window = max(0, origin - 16), min(480, max(origin + slots * 48, expected + 48) + 16)
        kind = 'stock-short-tree'
    columns = RAW_DEVELOP_COLUMNS if raw_develop else TREE_COLUMNS
    expected_y, runs, band_passed, color, count = _tree_row_pixel_scan(
        png, expected, window, columns, gradient_platter=gradient_platter)
    return dict(passed=band_passed, expected_y=expected_y, runs=list(runs),
                band_color=color, band_rows=count, columns=columns, kind=kind,
                cursor=cursor, filtered=filtered)



def compiled_popup_pixels(camera,menu,png,*,nodes):
    owners = [owner for owner, pointer in nodes.items() if pointer == menu['pointer']
              and camera.inventory.items[owner]['choice_capacity']
              and not camera.inventory.items[owner].get('page')
              and not camera.inventory.items[owner].get('native')]
    if not owners:
        return None
    if len(owners) != 1:
        raise RuntimeError('Choice pixels lack one compiled popup owner')
    if raw_develop(camera, menu):
        # RAW CONVERSION draws its pickers, stock and mod, as the value-list panel.
        # Mod rows have no icon; their labels can reach x700, so sample the
        # plate's left margin (x428 to the text at x452).
        return value_list_choice_pixels(menu, png, column=440) | dict(owner=owners[0])
    capacity = camera.word(menu['parent_pointer'] + 12) if menu['parent_pointer'] else menu['rows_per_page']
    return popup_choice_pixels(menu, png, capacity=capacity) | dict(owner=owners[0])


def popup_choice_pixels(menu, png, *, capacity):
    """Match the current choice in stock's centered seven-slot template."""
    statuses, cursor = menu['item_statuses'], menu['cursor']
    if not 0 <= cursor < len(statuses) or statuses[cursor] >= 2:
        return dict(passed=False, error='Choice cursor selects a missing or unavailable row')
    filtered = sum(status < 3 for status in statuses[:cursor])
    visible = sum(status < 3 for status in statuses)
    if menu['subcursor'] != filtered:
        return dict(passed=False, error='Raw and filtered choice cursors differ')
    if not 1 <= capacity <= 7:
        raise RuntimeError('Choice popup has unresolved stock window geometry')
    slots = min(capacity, visible)
    origin = 48 + (7 - capacity) * 24 + (capacity - slots) // 2 * 48
    expected = origin + (filtered - menu['value_cursor']) * 48
    window = max(0, origin - 16), min(480, max(origin + slots * 48, expected + 48) + 16)
    return highlight_pixels(png, expected, window, column=282) | dict(
        cursor=cursor, filtered=filtered, top=menu['value_cursor'])

def value_list_choice_pixels(menu, png, *, column=700):
    """Match the current choice in stock's value-list panel (overlay_draw_value_list_panel):
    a right-hand column of 48-pixel rows from y72, rows_per_page to a page."""
    statuses, cursor = menu['item_statuses'], menu['cursor']
    if not 0 <= cursor < len(statuses) or statuses[cursor] >= 2:
        return dict(passed=False, error='Choice cursor selects a missing or unavailable row')
    filtered = sum(status < 3 for status in statuses[:cursor])
    rows = menu['rows_per_page']
    expected = 72 + (filtered - menu['value_cursor']) * 48
    # Stock rows: sample right of the row's icon glyph, inside the selected plate.
    return highlight_pixels(png, expected, (60, 72 + rows * 48 + 12), column=column) | dict(
        cursor=cursor, filtered=filtered, top=menu['value_cursor'], kind='value-list-panel')


def highlight_pixels(png, expected, window, *, column):
    image = _rgb_image(png)
    if image.size != (720, 480) or not window[0] <= expected < expected + 48 <= window[1]:
        raise RuntimeError('Choice popup exceeds the checked LCD geometry')
    # The left inner margin precedes glyphs and the right-side submenu arrow.
    # Native ISO in cohort 03 interrupted the old x670 sample at y320..328.
    # Theme fill must still occupy one correctly centered slot only.
    return _highlight_colors((image.getpixel((column,y)) for y in range(*window)),
                             expected, window) | dict(column=column)


def _highlight_colors(colors, expected, window):
    groups = []
    start = window[0]
    for color, pixels in groupby(colors):
        length = sum(1 for _ in pixels)
        groups.append((start, start + length, color))
        start += length
    counts = Counter()
    for low, high, color in groups:
        if high - low > 2:
            counts[color] += high - low
    # Some stock cursor plates include both slot edges, yielding 49 sampled
    # rows for one 48-pixel slot.
    runs = [(low, high, color) for low, high, color in groups if color is not None and 32 <= high - low <= 49]
    passed = any(abs(low + high - (2 * expected + 48)) <= 1 and counts[color] <= 49
                 for low, high, color in runs)
    return dict(passed=passed, expected_y=expected, runs=runs)


def grid_cursor_pixels(png, *, cursor, rows, columns, origin, spacing):
    """Match the native grid's directional marker to its passive cursor.

    Marker centers sit above the tiles, outside their icons and value text.
    Compare with the adjacent plain background so light and dark themes use
    the same rule. A completed preceding grid frame must still fail.
    """
    image = _rgb_image(png)
    if image.size != (720, 480) or not 0 <= cursor < rows * columns:
        raise RuntimeError('Grid cursor exceeds the checked LCD geometry')
    selected = []
    for index in range(rows * columns):
        x = origin[0] + index % columns * spacing[0]
        y = origin[1] + index // columns * spacing[1]
        if not 14 <= x < image.width or not 0 <= y < image.height:
            raise RuntimeError('Grid marker exceeds the checked LCD geometry')
        center, background = image.getpixel((x, y)), image.getpixel((x - 14, y))
        if max(abs(a - b) for a, b in zip(center, background)) > 30:
            selected.append(index)
    return dict(kind='grid-cursor', cursor=cursor, visible=selected, passed=selected == [cursor])


def text_entry_keyboard_pixels(png, *, key):
    """Require the live key's unique stock plate, plus the text-entry field."""
    image=Image.open(BytesIO(png)).convert('RGB')
    if image.size!=(720,480) or not 0<=key<43:
        raise RuntimeError('Text keyboard exceeds the checked LCD geometry')
    # Stock three-page layout: 13 columns, three character rows, then the
    # cursor-left/right, DEL and SET plates. Read inside the top edge; the
    # symbol-page caret reaches the former row+4 sample (X-E2 key 30).
    centers=[(124+45*(index%13),169+48*(index//13)) for index in range(39)]
    centers.extend(((128,337),(195,337),(270,337),(495,337)))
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


@lru_cache(maxsize=2)
def fn_panel_pixels(png, *, cursor):
    """Require the native Fn panel, rather than a completed preceding REC frame.

    ov48_draw_option_panel_01b02214 uses the 640x480 option canvas. Its
    vertical sidebar rail and centered value band scale to 720x480 in LCD
    memory. The frontend intentionally abbreviates sidebar captions;
    the central caption stays complete (qfn_frontend.c). This is a panel
    presence check; it does not decode or certify the selected caption.
    """
    import numpy as np
    image = _rgba_image(png)
    if image.size != (720,480):
        raise RuntimeError('Fn panel exceeds the checked LCD geometry')
    pixels=np.asarray(image)
    alpha=pixels[:,:,3]>=128
    red,green,blue=pixels[:,:,0],pixels[:,:,1],pixels[:,:,2]
    visible=alpha
    light=visible & ((red>=100) | (green>=100) | (blue>=100))
    dark=visible & ~light
    white=visible & (red>=180) & (green>=180) & (blue>=180)
    marker=pixels[234:246,518:529].astype(np.int16)
    marker=int(np.count_nonzero((marker[:,:,3]>=128) & (marker[:,:,0]>=180)
        & (marker[:,:,0]-marker[:,:,1]>=100) & (marker[:,:,0]-marker[:,:,2]>=80)))
    rail=int(np.count_nonzero(dark[116:374,518:528]))
    band=int(np.count_nonzero(white[218:262,214:584]))
    title=int(np.count_nonzero(light[16:56,100:495]))
    caption=int(np.count_nonzero(dark[218:262,214:510]))
    sidebar=int(np.count_nonzero(dark[218:262,532:584]))
    # Long native labels occupy more of the white plate. Count their dark
    # glyphs toward panel area while retaining a minimum amount of the plate.
    band_present = band >= 9000 and band + caption >= 13000
    return dict(kind='fn-panel',cursor=cursor,rail_pixels=rail,selected_band_pixels=band,
        marker_pixels=marker,title_ink=title,caption_ink=caption,sidebar_ink=sidebar,
        # X-E2S panels can leave less than half of the sampled rail dark.
        # The marker and the other panel features remain required.
        passed=rail>=1000 and band_present and marker>=8 and title>=24 and caption>=12 and sidebar>=12)


@lru_cache(maxsize=4)
def confirmation_scene(firmware):
    """Use the same checked RESET callback row as the dialog compiler."""
    from tools.bringup.locators.corpus import Corpus
    from tools.bringup.locators.menu_scenes import callback_entry
    return callback_entry(Corpus(firmware),'UILIB_SUB_SCR_RESETOK')[2]['scene']


@lru_cache(maxsize=8)
def review_dialog_pixels(png, *, count, selected_button, top):
    """Require the selected native button, separate values and BACK help.

    The modal retains its parent's cursor and publishes its button/scroll
    state. Neither a stale button nor a parent screen qualifies as a review.
    """
    import numpy as np
    image=Image.open(BytesIO(png)).convert('RGB')
    if (image.size!=(720,480) or not 1<=count<=32 or selected_button not in (0,1)
            or not 0<=top<=max(0,count-6)):
        raise RuntimeError('Review exceeds the checked LCD geometry')
    pixels=np.asarray(image)
    header=pixels[24:72,68:720].astype(np.int16)
    red=float(np.mean((header[:,:,0]>=160)&(header[:,:,0]-header[:,:,1]>=60)
                      &(header[:,:,0]-header[:,:,2]>=60)))
    title_ink=int(np.count_nonzero(np.min(header,axis=2)>180))
    def ink(box):
        left,y,right,bottom=box
        samples=pixels[y:bottom,left:right]
        dark=int(np.count_nonzero(np.max(samples,axis=2)<80))
        light=int(np.count_nonzero(np.min(samples,axis=2)>180))
        return dark/(samples.shape[0]*samples.shape[1]),dark,light
    buttons=[ink((left,360,right,408)) for left,right in ((145,350),(392,598))]
    rows=[ink((90,72+i*48,698,120+i*48)) for i in range(min(6,count-top))]
    selected_buttons=[i for i,(fraction,_,_) in enumerate(buttons) if fraction>=.4]
    selected_rows=[top+i for i,(fraction,_,_) in enumerate(rows) if fraction>=.4]
    arrows=[ink((540,84+i*48,588,108+i*48)) for i in range(len(rows))]
    separators=[ink((410,80+i*48,432,112+i*48)) for i in range(len(rows))]
    up,down=ink((68,96,90,110))[1],ink((68,322,90,336))[1]
    help_ink=ink((0,432,240,480))
    passed=(red>=.7 and title_ink>=50 and not selected_rows
            and selected_buttons==[selected_button]
            and all(dark>=30 for _,dark,_ in rows)
            and all(dark>=60 for _,dark,_ in arrows)
            and all(dark==0 for _,dark,_ in separators)
            and (not top or up>=20) and (top+6>=count or down>=20)
            and help_ink[1]>=1000 and help_ink[2]>=50)
    return dict(kind='change-review-dialog',count=count,selected_button=selected_button,top=top,
        selected_rows=selected_rows,selected_buttons=selected_buttons,
        row_ink=[dict(dark=dark,light=light) for _,dark,light in rows],
        arrow_ink=[dict(dark=dark,light=light) for _,dark,light in arrows],
        separator_ink=[dark for _,dark,_ in separators],scroll_ink=dict(up=up,down=down),
        help_ink=dict(dark=help_ink[1],light=help_ink[2]),
        red_fraction=red,title_ink=title_ink,passed=passed)


def selected_native_menu_pixels(camera,png):
    menu=camera.menu()
    from .dialog_memory import owned_confirmation, owned_review
    if (review := owned_review(camera)) is not None:
        return review_dialog_pixels(png, **review)
    if menu['pointer']==camera.symbols.get('x70_qfn_fn_view'):
        panel=fn_panel_pixels(png,cursor=menu['cursor'])
        if camera.word(camera.inventory.qfn['session'])!=camera.catalog.data['observation']['fn_assignment_session']:
            # Closing the controller precedes REC's completed redraw. A stock
            # display wait can still finish the old picker in that interval.
            return panel | dict(kind='closed-fn-panel',passed=not panel['passed'])
        return panel
    active=camera.document['facts']['remote_menu']['value']['menu_active_address']
    if not camera.word(active):return None
    keyboard=camera.symbols.get('FM_TextEntry_nativeState')
    if keyboard:
        if camera.inventory.symbol_sizes.get('FM_TextEntry_nativeState') != 4:
            raise ValueError('Unsupported published native text keyboard size')
        opened,layout,key,first=bytes(camera.board.read_memory(keyboard,4,0))
        if opened not in (0,1) or layout>=3 or key>=43 or first>63:
            raise ValueError('Invalid published native text keyboard state')
        if opened:
            return text_entry_keyboard_pixels(png,key=key)
    if menu['menu_id']==camera.catalog.grid['menu_code']:
        # Q metadata is updated before VGLIB draws its grid. A completed REC
        # buffer can retain the new cursor context while that work is queued.
        # Require the same native tile markers used by the X70 Q oracle.
        grid=camera.catalog.grid
        theme=camera.word('x70_menu_style_selected') if 'x70_menu_style_selected' in camera.symbols else 0
        if theme in (2,3,4):
            return themed_grid_cursor_pixels(png,cursor=menu['cursor'],theme=theme,
                rows=grid['rows'],columns=grid['columns'])
        return grid_cursor_pixels(png,cursor=menu['cursor'],
            rows=grid['rows'],columns=grid['columns'],origin=(90,53),spacing=(180,96))
    nodes=camera._nodes()
    parents=[owner for owner,item in camera.inventory.items.items()
        if (item.get('parent')or nodes.get(item.get('parent_item')))==menu['pointer']]
    if parents and menu.get('type_code')==0 and menu['rows_per_page']in(6,7):
        card_backend = 'x70_dialog_card_backend' in camera.symbols
        if card_backend and camera._screen()==confirmation_scene(camera.catalog.firmware_id):
            # RESET retains the opener's cursor. Its real confirmation panel
            # must replace, rather than satisfy, the parent's row-band check.
            expected=owned_confirmation(camera)
            observed=confirmation_dialog_pixels(png)
            if observed is None:
                return dict(kind='confirmation-dialog',passed=False,
                    error='Native RESET scene has no confirmation panel')
            return observed | dict(expected=expected,
                passed=observed['passed'] and expected is not None and observed['selected']==[expected])
        # Stock dialogs such as FORMAT keep the opener's cursor too; their panel
        # replaces the row band.
        if dialog:=confirmation_dialog_pixels(png):
            if card_backend and owned_confirmation(camera) is not None:
                return dialog | dict(passed=False, error='Owned confirmation has not reached the checked RESET scene')
            return dialog
        if menu['pointer'] not in nodes.values() and sum(status<3 for status in menu['item_statuses'])<6:
            # Native short lists use the centered seven-slot renderer. Keep
            # the same unique-band/current-cursor checks as the source oracle.
            return tree_row_pixels(menu,png,capacity=7,raw_develop=raw_develop(camera,menu))
        gradient = ('x70_menu_style_selected' in camera.symbols
                    and camera.word('x70_menu_style_selected') == 2)
        return tree_row_pixels(menu,png,gradient_platter=gradient,raw_develop=raw_develop(camera,menu))
    return compiled_popup_pixels(camera,menu,png,nodes=nodes)
