"""Native checkbox, keyboard, menu, Fn, and Q coverage for ratio catalogs."""
from emulator.viewer.menu_rows import row_statuses
from fujimod.walkthroughs import open_menu, ref, walkthrough
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.framing.size import SIZE_KEYS, choose_size, size_item
from tools.walkthroughs.settings_save import wait_saved
from tools.walkthroughs.menu_frames import no_stock_menu_frames
from tools.walkthroughs.text_entry import accept, keyboard, press_key, shown_texts, type_text
from tools.walkthroughs.stock_settings import value
from tools.walkthroughs.framing.outcomes import (
    ASPECTS, OPTIONAL_ASPECTS, apply_menu_choice, image_size, select_choice,
)
from tools.walkthroughs.framing.function import assign_function
from tools.walkthroughs.framing.quick import _dial_to
from decomp.mods.focalized_ui.walkthroughs.hero import _page_title
from tools.walkthroughs.framing.rows import ADD_RATIO, RATIO_EDITOR, ratio_row
from .quick_menu import assign_with_q
from tools.walkthroughs import saved_settings

CUSTOM=((2,1),(3,4),(2,3),(9,16),(7,3),(4,5),(5,3),(11,7))
def proportion_order(pairs):
    return tuple(sorted(pairs,key=lambda pair:pair[0]/pair[1],reverse=True))
def pair(aspect):
    return (aspect.code&0xffff,aspect.code>>16)
ENABLED=tuple(map(pair,ASPECTS))
OPTIONAL=tuple(map(pair,OPTIONAL_ASPECTS))
PRESETS=proportion_order((*ENABLED,*OPTIONAL))  # EDIT ASPECT RATIOS rows
LABELS={pair(item):item.label for item in (*ASPECTS,*OPTIONAL_ASPECTS)}

def label(width,height):
    return LABELS.get((width,height),f'{width}:{height}')
ORDERED=proportion_order((*ENABLED,*CUSTOM))  # enabled choices once every custom is added
EDITOR=proportion_order((*PRESETS,*CUSTOM))
SETTINGS='FUJIMOD/SETTINGS.JSN'

def screen(camera):
    document=saved_settings.saved(camera)
    assert isinstance(document,dict),document
    return document.get('screen',{})

def pairs(values):
    return {(value.get('width',3),value.get('height',2)) for value in values}

def saved(camera,predicate):
    # Read FAT only after the atomic save of the current revision finishes.
    wait_saved(camera,'shape_settings',lambda: predicate(screen(camera)),
               'persisted aspect ratio settings')

def editor(camera):
    camera.select_menu_item(ref(menu=RATIO_EDITOR))
    camera.open_menu_item(ref(menu=RATIO_EDITOR))

def row(camera,index,custom=False):
    camera.select_menu_item(ref(menu=ratio_row(camera, index,custom=custom)))

def open_custom(camera,width,height,label):
    """Open the custom ratio's page from wherever the last case left the menu,
    and focus `label` on it. The page is computed, so the tree knows its rows
    by the handles the mod gives them (the mod's records for them are stock's
    own menu style), not by a record name; the ratio's row moves as ratios are
    edited, so find it by the catalog's index."""
    from emulator.testbed.guest_calls import guest_call
    from tools.walkthroughs.navigation import select_value
    index=guest_call(camera.board,camera.symbols['shape_aspect_ratio_index'],
                     width|height<<16,0)&0xffffffff
    assert index!=0xffffffff,'the catalog holds %d:%d' % (width,height)
    row(camera,index,custom=True)
    with no_stock_menu_frames(camera,f'{width}:{height} options'):
        camera.press('menu')
        menu=camera.menu()
        target=next(row for row,status in zip(menu['raw_items'],menu['item_statuses'])
                    if status!=3 and camera.menu_row(row['index'])['label']==label)
        select_value(camera,target['value'])

def type_ratio(camera,text):
    type_text(camera,text)
    assert keyboard(camera)['text']==text
    accept(camera)

def add(camera,guide,width,height):
    camera.select_menu_item(ref(menu=ADD_RATIO))
    with no_stock_menu_frames(camera,'ADD RATIO'):
        with guide.step('ADD RATIO'):
            camera.press('menu')
            assert keyboard(camera)['text']==''
            assert 'ADD RATIO' in shown_texts(camera,title=True)
        with guide.step(f'Enter {width}:{height}'):
            type_ratio(camera,f'{width}:{height}')
            saved(camera,lambda value:(width,height) in pairs(value.get('custom_aspect_ratios',[])))

opened=card_files({SETTINGS:b'{}'})(open_menu(ref(menu=RATIO_EDITOR),
    title='Open EDIT ASPECT RATIOS',role='hero',feature='aspect_ratio',
    hero=ref(menu=RATIO_EDITOR)))

def preset_case(index,previous):
    width,height=PRESETS[index]
    @walkthrough(f'Enable and disable {label(width,height)}',start_from=previous,role='test',feature='aspect_ratio')
    def check(camera,guide):
        row(camera,index)
        with no_stock_menu_frames(camera,f'Toggle {label(width,height)}'):
            if (width,height) in OPTIONAL:
                listed=lambda value:(width,height) in pairs(value.get('enabled_aspect_ratios',[]))
                with guide.step(f'Enable {label(width,height)}'):
                    camera.press('menu')
                    saved(camera,listed)
                with guide.step(f'Disable {label(width,height)}'):
                    camera.press('menu')
                    saved(camera,lambda value:not listed(value))
                return
            with guide.step(f'Disable {label(width,height)}'):
                camera.press('menu')
                saved(camera,lambda value:(width,height) in pairs(value.get('disabled_aspect_ratios',[])))
            with guide.step(f'Enable {label(width,height)}'):
                camera.press('menu')
                saved(camera,lambda value:(width,height) not in pairs(value.get('disabled_aspect_ratios',[])))
    return check

def optional_case(width,height):
    text=label(width,height)
    @walkthrough(f'Enable and apply {text}',start_from=opened,role='test',feature='aspect_ratio')
    def check(camera,guide):
        row(camera,PRESETS.index((width,height)))
        with guide.step(f'Enable {text}'):
            camera.press('menu')
            saved(camera,lambda value:(width,height) in pairs(value.get('enabled_aspect_ratios',[])))
        index=proportion_order((*ENABLED,(width,height))).index((width,height))
        apply_menu_choice(camera,guide,'shape_aspect_item',index,text)
        camera.return_to_shooting()
        def verify(camera,guide):
            with guide.step(f'{text} framing'):
                assert camera.word('shape_aspect_ratio')==width | height<<16
                assert value(camera,'aspect')==1
        camera.verify_option('shape_aspect_item',index,verify)
    return check

for _width,_height in OPTIONAL:
    _case=optional_case(_width,_height)
    _case.__name__=f'optional_{_width}_{_height}'
    globals()[_case.__name__]=_case

for _index in range(len(PRESETS)):
    _case=preset_case(_index,opened)
    _case.__name__=f'preset_{_index}'
    globals()[_case.__name__]=_case

def add_case(index,previous):
    width,height=CUSTOM[index]
    @walkthrough(f'Add custom ratio {width}:{height}',start_from=previous,role='test',feature='aspect_ratio')
    def check(camera,guide):
        add(camera,guide,width,height)
        assert len(screen(camera)['custom_aspect_ratios'])==index+1
        if index==7:
            menu=camera.menu()
            statuses=row_statuses(menu)
            assert len(menu['raw_items'])==len(EDITOR)+1 and statuses[len(EDITOR)]==2,statuses
    return check

_previous=opened
for _index in range(len(CUSTOM)):
    _case=add_case(_index,_previous)
    _case.__name__=f'add_{_index}'
    globals()[_case.__name__]=_case
    _previous=_case
full=_previous

@walkthrough('Assign the full ratio catalog to Fn',start_from=full,role='test',feature='aspect_ratio')
def fn_ready(camera,guide):
    camera.return_to_shooting()
    assign_function(camera,guide,'shape_aspect_item')

@walkthrough('Assign the full ratio catalog to Q',start_from=full,role='test',feature='aspect_ratio')
def q_ready(camera,guide):
    camera.return_to_shooting()
    assign_with_q(camera,guide)

def apply_case(index,kind,previous):
    width,height=ORDERED[index]
    text=label(width,height)
    @walkthrough(f'{kind}: apply {text}',start_from=previous,role='test',feature='aspect_ratio')
    def check(camera,guide):
        if kind=='Menu':
            apply_menu_choice(camera,guide,'shape_aspect_item',index,text)
        elif kind=='Fn':
            camera.open_function_picker(camera.symbols['x70_qfn_fn_view'])
            with guide.step(f'Fn: {text}'):
                select_choice(camera,index)
            camera.press('menu')
        else:
            camera.press('q')
            camera.select_q_tile(2,4)
            with guide.step(f'Q dial: {text}'):
                _dial_to(camera,'shape_aspect_item',index)
                assert camera.q_preview('shape_aspect_item')==index
            camera.press('q')
        camera.return_to_shooting()
        def verify(camera,guide):
            with guide.step(f'{text} framing'):
                assert camera.word('shape_aspect_ratio')==width | height<<16
                native=2 if (width,height)==(16,9) else 3 if (width,height)==(1,1) else 1
                assert value(camera,'aspect')==native
        camera.verify_option('shape_aspect_item',index,verify)
    return check

for _kind,_start in (('Menu',full),('Fn',fn_ready),('Q',q_ready)):
    _previous=_start
    for _index in range(len(ORDERED)):
        _case=apply_case(_index,_kind,_previous)
        _case.__name__=f'{_kind.lower()}_{_index}'
        globals()[_case.__name__]=_case
        _previous=_case

@walkthrough('Disable a custom ratio',start_from=full,role='test',feature='aspect_ratio')
def disable_custom(camera,guide):
    open_custom(camera,2,1,'ENABLED')
    with guide.step('Disable 2:1'):
        camera.press('menu')
        saved(camera,lambda value:(2,1) in pairs(value.get('disabled_aspect_ratios',[])))

@walkthrough('Edit a disabled custom ratio',start_from=disable_custom,role='test',feature='aspect_ratio')
def edit_custom(camera,guide):
    open_custom(camera,2,1,'EDIT RATIO')
    with no_stock_menu_frames(camera,'EDIT RATIO'):
        camera.press('menu')
        with guide.step('EDIT RATIO'):
            assert 'EDIT RATIO' in shown_texts(camera,title=True)
            while keyboard(camera)['text']:
                press_key(camera,lambda key:key['kind']=='delete')
            type_ratio(camera,'9:5')
            saved(camera,lambda value:(9,5) in pairs(value.get('custom_aspect_ratios',[])))
            assert (9,5) in pairs(screen(camera).get('disabled_aspect_ratios',[]))

@walkthrough('Delete a custom ratio',start_from=edit_custom,role='test',feature='aspect_ratio')
def delete_custom(camera,guide):
    open_custom(camera,9,5,'DELETE')
    with no_stock_menu_frames(camera,'DELETE'), guide.step('DELETE'):
        camera.press('menu')
        saved(camera,lambda value:len(value.get('custom_aspect_ratios',[]))==7)
        assert (9,5) not in pairs(screen(camera).get('disabled_aspect_ratios',[]))

@walkthrough('Reuse a deleted custom slot',start_from=delete_custom,role='test',feature='aspect_ratio')
def reuse_slot(camera,guide):
    add(camera,guide,2,1)

# Factories publish each case once under its descriptive binding above.
del _case,_previous,_start,full


@card_files({SETTINGS:b'{"screen":{"custom_aspect_ratios":[{"width":2,"height":1}]}}'})
@walkthrough('Open a custom ratio with a short title',role='test',feature='aspect_ratio')
def custom_title(camera,guide):
    editor(camera)
    row(camera,proportion_order((*PRESETS,(2,1))).index((2,1)),custom=True)
    with no_stock_menu_frames(camera,'2:1 options'), guide.step('2:1 options'):
        camera.press('menu')
        if 'FM_XppFocal_root' in camera.symbols:
            shown=lambda: camera.focalized_ui_menu.snapshot(camera.board)
            camera.wait_until(lambda: (page:=shown()) is not None and _page_title(page)=='2:1',
                              'the 2:1 page',seconds=5)
        else:
            assert shown_texts(camera,title=True)==['2:1']


@card_files({SETTINGS: b'{"screen":{"custom_aspect_ratios":[{"width":2,"height":1}]}}'})
@needs_linked('shape_current_image_size', 'Focalized_observedMenuTree')
@walkthrough('IMAGE SIZE keeps its checkmark across aspect ratios', role='test', feature='aspect_ratio')
def checked_size(camera, guide):
    # M rules out a picker falling back to its first option when no key matches.
    choose_size(camera, guide, 1)
    enabled = proportion_order((*ENABLED, (2, 1)))
    for ratio in ((4, 3), (2, 1), (16, 9)):
        text = label(*ratio)
        apply_menu_choice(camera, guide, 'shape_aspect_item', enabled.index(ratio), text)
        camera.return_to_shooting()
        camera.open_menu_item(size_item(camera))
        with guide.step(f'IMAGE SIZE M at {text}'):
            assert camera.word('shape_aspect_ratio') == ratio[0] | ratio[1] << 16
            assert image_size(camera) == 1
            seen = camera.focalized_ui_menu.observed(camera.board)
            assert seen.picker_current == SIZE_KEYS[1], (text, seen.picker_current)
            assert seen.picker_key == seen.picker_current
        camera.return_to_shooting()
