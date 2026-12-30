"""Software ND shares stock DRIVE navigation and its SET/BACK transaction."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.drive import open_drive_menu
from tools.walkthroughs.fixtures import still_capture_inputs
from .controls import result,ITEM,LABELS

@still_capture_inputs
@walkthrough('Prepare the native Software ND DRIVE menu')
def ready(camera,guide):
    camera.prepare_still_capture()
    with guide.step('Select a one-second shutter'):
        camera.set_control_position('shutter_speed_dial','1',lambda:camera.word(camera.symbols['ui_input_settings']+0xb0)==28)
    camera.set_focus_mode('mf')
    assert camera.word('software_nd_drive_status')==0

def open_nd(camera):
    open_drive_menu(camera,'native DRIVE after capture-owner drain')
    target=camera.setting_id(camera.inventory.items[camera.symbols[ITEM]])
    for _ in range(9+camera.word('x70_drive_mode_count')):
        if camera.menu()['setting_id']==target:return
        camera.press('down')
    raise AssertionError('SOFTWARE ND is missing from DRIVE')

def option(index):
    @still_capture_inputs
    @walkthrough('Select '+LABELS[index+1]+' in DRIVE',start_from=ready)
    def selected(camera,guide):
        with guide.step('Select SOFTWARE ND in DRIVE'):
            open_nd(camera)
        generation=camera.word(camera.symbols['software_nd_control']+12)
        with guide.step('Choose '+LABELS[index+1]):
            for _ in range(index):camera.press('right')
            assert camera.menu()['selected_item']['value']==index+1
            assert camera.word(camera.symbols['software_nd_control']+12)==generation
        camera.press('menu')
        def verify(camera,guide):
            with guide.step('View '+LABELS[index+1]+' in shooting mode'):result(camera,index+1)
        camera.verify_option(ITEM,index+1,verify)
    selected.walkthrough_factory=True
    return selected
for _index,_name in enumerate(('auto','nd2','nd4','nd8','nd16')):
    globals()[_name]=option(_index)

@still_capture_inputs
@walkthrough('Cancel a stock DRIVE preview and resume Software ND',start_from=nd4)
def cancel(camera,guide):
    with guide.step('Preview continuous shooting in DRIVE'):
        open_nd(camera);camera.press('down')
        assert camera.menu()['setting_id']==0x2f8
    with guide.step('Cancel DRIVE and return to ND4'):
        camera.press('back');result(camera,3)

@still_capture_inputs
@walkthrough('Accept a stock DRIVE mode and release Software ND',start_from=nd4)
def stock(camera,guide):
    with guide.step('Select STILL IMAGE in DRIVE'):
        open_nd(camera);camera.press('up')
        assert camera.menu()['setting_id']==0x26a
        camera.press('menu')
    with guide.step('Return to ordinary shooting'):
        camera.wait_until(lambda:camera.word('software_nd_context')==0,'native DRIVE return',seconds=30)
        assert camera.word('software_nd_control')==camera.word('software_nd_user_selected')==0
        assert camera.word('software_nd')==0
        assert camera.word('ui_input_settings')==0x22

@still_capture_inputs
@walkthrough('Preserve every stock DRIVE category and its variants',start_from=ready)
def stock_modes(camera,guide):
    software=camera.setting_id(camera.inventory.items[camera.symbols[ITEM]])
    expected=[0x26a,software,0x2f8,0x1d2,0x226,0x270,0x22d,0x272,0x275,0x26f]
    if 'FM_customSettingsBkt_driveSetting' in camera.symbols:
        expected.insert(6,camera.word('FM_customSettingsBkt_driveSetting'))
    if 'recipe_qr_scan_item' in camera.symbols:
        scanner=camera.inventory.items[camera.symbols['recipe_qr_scan_item']]
        expected.append(camera.setting_id(scanner))
    with guide.step('Open STILL IMAGE in DRIVE'):
        camera.press('drive')
        assert camera.menu()['setting_id']==expected[0]
    for index,setting in enumerate(expected):
        with guide.step('View DRIVE category '+str(index+1)):
            menu=camera.menu()
            assert menu['setting_id']==setting, menu
            choices={row['value'] for row,status in zip(menu['raw_items'],menu['item_statuses']) if status<2}
            seen=set()
            for _ in range(len(choices)):
                seen.add(camera.menu()['selected_item']['value'])
                camera.press('right')
            assert seen==choices,(setting,seen,choices)
            if index+1<len(expected):camera.press('down')
    with guide.step('Cancel all DRIVE previews'):
        camera.press('back')
        assert camera.word('software_nd_control')==0
        assert camera.word('ui_input_settings')==0x22

@still_capture_inputs
@walkthrough('Capture one aligned photograph from the DRIVE entry',start_from=nd4)
def capture(camera,guide):
    from .status import capture as verify_capture
    verify_capture(camera,guide)
