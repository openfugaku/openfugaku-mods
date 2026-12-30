"""User instructions executed through physical inputs and the stock filesystem."""
from io import BytesIO
from contextlib import contextmanager
import json
import tarfile
import jsonschema
from PIL import Image
import zxingcpp
from pathlib import Path
from urllib.parse import urlparse,parse_qs
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.applicability import needs_capability

from tools.emulator.prepare.card import CardBusy, CardFiles, InvalidFile
from .archive_evidence import observe_request,assert_archive_capture
from .report_pixels import wait_for_loading_or_panel,wait_for_panel,wait_for_dismissal

shortcut = ref(menu='bug_report_shortcut')
FUNCTION_SETTING = ref(menu=0x2a)


def wait(camera,predicate,seconds=10,description='bug-report operation'):
    camera.wait_until(predicate, description, seconds=seconds)


def back_of(camera):
    """The body's DISP/BACK button, found by its stock DISP_B press
    (input_contract.py makes the same choice for the built shortcut)."""
    from tools.bringup.applicability import back_control,controls
    control=back_control(controls(camera.catalog.data['body_id']))
    if control is None:raise ValueError('The body has no single DISP/BACK control')
    return control


# REPORT_HOLD_MS (report.h): stock's own hold-to-assign time on Fn buttons.
HOLD_SECONDS=1.5
TICKS_PER_SECOND=12_000_000
# frame_policy.field_ce08 in playback (x70.c UI_MODE_PLAYBACK).
UI_MODE_PLAYBACK=4


def shortcut_of(camera):
    """The physical control the report shortcut holds: the body's delete button
    when it has one, else its explicit Fn control (input_contract.py makes the
    same choice for the built shortcut)."""
    from tools.bringup.applicability import controls,delete_control,target_delete_control
    present=controls(camera.catalog.data['body_id'])
    delete=delete_control(present,target_delete_control(camera.catalog.firmware_id))
    candidates={delete} if delete else set(present)&{'control_ring_options_button','fn7_button'}
    if len(candidates)!=1:raise ValueError('The body has no single report shortcut control')
    control,=candidates
    return control


def shortcut_name(camera):
    """How a step names the shortcut button."""
    from tools.bringup.applicability import controls,delete_control,target_delete_control
    present=controls(camera.catalog.data['body_id'])
    control=shortcut_of(camera)
    delete=delete_control(present,target_delete_control(camera.catalog.firmware_id))
    return 'delete button' if control==delete else present[control]['name']


def fn_row(camera):
    """The stock FUNCTION SETTING row that assigns the shortcut button: Fn<N>'s
    row key is N-1 (FUNCTION SETTING lists one row per Fn button, each opening
    the shared role list), found in the located menu."""
    import re
    from tools.bringup.applicability import controls
    from tools.walkthroughs.target import stock_menus
    number=int(re.search(r'\(Fn(\d+)\)',controls(camera.catalog.data['body_id'])[shortcut_of(camera)]['name'])[1])
    menus=stock_menus(camera.catalog.firmware_id)
    keys=[row['key'] for row in menus.nodes[menus.pointer(FUNCTION_SETTING.menu)]['rows']]
    if number-1 not in keys:raise ValueError(f'FUNCTION SETTING has no row for Fn{number}: {keys}')
    return ref(menu=FUNCTION_SETTING.menu,key=number-1)


def focal_picker(camera):
    """FocalUI's open picker as it publishes it, or None while FocalUI shows
    no picker (closed, or a body built without it)."""
    menu=getattr(camera,'focalized_ui_menu',None)
    if menu is None or not menu.open(camera.board):return None
    seen=menu.observed(camera.board)
    return seen if seen is not None and seen.picker else None


def focal_open(camera):
    menu=getattr(camera,'focalized_ui_menu',None)
    return menu is not None and not menu.closed(camera.board)


def stock_table(camera,setting):
    """Row keys of stock's table for the named setting, in stock order."""
    from tools.walkthroughs.target import stock_menus,stock_setting_ids
    menus=stock_menus(camera.catalog.firmware_id)
    code=stock_setting_ids(camera.catalog.firmware_id)[setting]
    node=next(menus.nodes[pointer] for pointer in menus.roots if pointer and menus.nodes[pointer]['setting']==code)
    return [row['key'] for row in node['rows']]


def lists_in_order(keys,table):
    """FocalUI lists the stock rows it shows in stock order, skipping hidden ones
    and adding FujiMod rows after or between them."""
    shown=[key for key in keys if key in table]
    return bool(shown) and shown==[key for key in table if key in shown]


def fn_roles_shown(camera):
    """The shortcut button's own Fn role list: stock opens it in SET-UP; FocalUI,
    where it owns the menus, opens its picker for the button's FUNCTION SETTING row."""
    picker=focal_picker(camera)
    if picker is None:
        return not focal_open(camera) and camera.render_probe()['ui_mode']==camera.catalog.modes['setup']
    from tools.walkthroughs.target import stock_menus
    row=camera.focalized_ui_menu.picker_row(camera.board)
    keys=list(picker.option_keys[:picker.options_listed])
    return (row is not None and row.value==fn_row(camera).key
            and row.parent==stock_menus(camera.catalog.firmware_id).pointer(FUNCTION_SETTING.menu)
            and lists_in_order(keys,stock_table(camera,'UI_SETP_FUNC_SET')))


def edge(camera,key,pressed):
    """One contact edge through the remote, accepted by the stock scanner."""
    camera.set_input(key,'pressed' if pressed else 'released',edge=pressed)
    # Stable contact publication follows the detector. Its own publication
    # proves the complete scan consumed this pose, including a disabled shortcut.
    held=[camera.control_position(button)!='released' for button in (shortcut_of(camera),back_of(camera))]
    contacts=int(held[0])|(int(held[1])<<1)
    wait(camera, lambda: camera.word('report_scan_contacts') == contacts, 3,
         'bug-report detector scanner pass')


def hold_for(camera,seconds):
    target=camera.board.virtual_ticks+round(seconds*TICKS_PER_SECOND)
    camera.wait_until(lambda:camera.board.virtual_ticks>=target,'held button',
                      seconds=seconds+1,until_tick=target)


def requested(camera):
    return camera.word('report_loading')==1 or camera.word('report_phase') in (1,2,3)


def long_press(camera,seconds=None):
    """Hold delete/Fn8 past the shortcut deadline, then release it.

    Enabled, the request arrives at the deadline while the button is still
    held, not before it; seconds=None releases right after the request."""
    enabled=camera.word('report_enabled') and not requested(camera)
    edge(camera,shortcut_of(camera),True)
    pressed=camera.board.virtual_ticks
    hold_for(camera,HOLD_SECONDS-.1)
    assert not requested(camera),'The shortcut fired before its hold deadline'
    if enabled:
        wait(camera,lambda:requested(camera),1,'bug report at the hold deadline')
        # The detector's clock starts at the debounced scan, slightly before
        # the remote reports the press; the kernel tick has 10 ms steps.
        elapsed=(camera.board.virtual_ticks-pressed)/TICKS_PER_SECOND
        assert HOLD_SECONDS-.02<=elapsed<HOLD_SECONDS+.1,elapsed
    if seconds is not None:
        hold_for(camera,max(0,pressed/TICKS_PER_SECOND+seconds-camera.board.virtual_ticks/TICKS_PER_SECOND))
    edge(camera,shortcut_of(camera),False)
    if enabled:
        wait(camera,lambda:camera.word('report_visible')==1,30,'report after the long press')


def back_acts_on_press(camera,guide,item):
    """DISP/BACK closes an open option list on its press, before release."""
    camera.select_menu_item(item)
    parent=camera.menu()['pointer']
    camera.open_menu_item(item)
    opened=camera.menu()['pointer']
    assert opened!=parent
    with guide.step('Press DISP/BACK to close the options'):
        with guide.action():
            edge(camera,back_of(camera),True)
            # Still held: stock has handled the press.
            wait(camera,lambda:camera.menu()['pointer']==parent,3,'DISP/BACK handled on press')
            assert camera.control_position(back_of(camera))!='released'
            edge(camera,back_of(camera),False)
        assert camera.menu()['pointer']==parent


def cfgdata_base_address(camera):
    """Where stock keeps CFGDATA's RAM base pointer, read from its own accessor.

    read_cfgdata_byte loads that pointer from a fixed address that moves with
    the body: a movw/movt pair or a literal-pool load in its first words."""
    import struct
    code=camera.symbols['read_cfgdata_byte']
    words=struct.unpack('<8I',bytes(camera.board.read_memory(code,32,0)))
    for index,word in enumerate(words):
        register=(word>>12)&15
        if word&0xfff00000==0xe3000000:  # movw
            low=((word>>4)&0xf000)|(word&0xfff)
            for following in words[index+1:]:
                if following&0xfff00000==0xe3400000 and (following>>12)&15==register:  # movt
                    return (((following>>4)&0xf000|(following&0xfff))<<16)|low
        elif word&0xfff0f000==0xe59f0000:  # ldr rd,[pc,#imm]
            literal=code+index*4+8+(word&0xfff)
            return struct.unpack('<I',bytes(camera.board.read_memory(literal,4,0)))[0]
    raise ValueError('read_cfgdata_byte does not load its RAM base pointer as expected')


def usb_debug_value(camera):
    if not hasattr(camera,'_cfgdata_base'):
        camera._cfgdata_base=cfgdata_base_address(camera)
    pointer=int.from_bytes(camera.board.read_memory(camera._cfgdata_base,4,0),'little')
    return camera.board.read_memory(pointer+0xf7,1,0)[0]


def saved_shortcut(camera,enabled):
    card=CardFiles.for_board(camera.board)
    try:settings=json.loads(card.read('/FUJIMOD/SETTINGS.JSN'))
    except (CardBusy,InvalidFile,UnicodeDecodeError,json.JSONDecodeError):return False
    return settings.get('bug_report',{}).get('shortcut',True)==enabled


@contextmanager
def complete_report_captures(camera):
    # Guide requires settled PNGs. Add this feature's observable readiness
    # condition to every capture, including the framework's action/step stills.
    # Images always come from the normal camera adapter and real scanout.
    native_capture=camera.capture
    pending_loading_frame=None
    def capture():
        nonlocal pending_loading_frame
        if pending_loading_frame is not None:
            (tick,frame),pending_loading_frame=pending_loading_frame,None
            # Only the capture that immediately follows, at the same camera
            # time, may reuse it; a later capture shows the current screen.
            if tick==camera.board.virtual_ticks:return frame
        if camera.word('report_loading'):
            wait(camera, lambda: (camera.word('report_loading_presented') == 1
                                  or camera.word('report_loading') == 0), 3,
                 'loading or finished report panel')
        if camera.word('report_loading'):
            frame=wait_for_loading_or_panel(camera,lambda:camera._capture(allow_selection_change=True))
            from tools.walkthroughs.screens import record_screen
            record_screen(camera,frame)
            # Guide.action takes its illustration immediately after the action
            # body. Reuse the validated frame if that capture crosses the end
            # of the short loading phase.
            pending_loading_frame=(camera.board.virtual_ticks,frame)
            return frame
        return (wait_for_panel(camera,native_capture) if camera.word('report_visible') else
                wait_for_dismissal(camera,native_capture))
    camera.capture=capture
    try:yield
    finally:camera.capture=native_capture


def inspect_link(camera,path,raw,manifest):
    """The report page address: what the QR code on the LCD holds, and the archive it names."""
    url=camera.board.read_memory(camera.word('report_url')&0x3fffffff,4096,0).split(b'\0',1)[0].decode()
    barcode=zxingcpp.read_barcode(Image.open(BytesIO(camera.capture().png())))
    assert barcode is not None and barcode.text==url
    parsed=urlparse(url)
    assert parsed.scheme=='https' and parsed.netloc=='fujimod.com' and parsed.path=='/bug'
    import base64
    encoded=parse_qs(parsed.fragment.lstrip('?'))['report'][0]
    link=json.loads(base64.urlsafe_b64decode(encoded+'='*(-len(encoded)%4)))
    jsonschema.validate(link,json.loads((Path(__file__).parents[4]/'fujimod/apps/web/src/bug/link.schema.json').read_text()))
    assert link['r']==path[-11:-4] and link['n']==len(raw)
    assert link['b']==manifest['commit'][:8]
    assert 'c' not in link
    assert len(url)<190
    if link.get('a'):
        archive=link['a'];assert base64.urlsafe_b64decode(archive+'='*(-len(archive)%4))==raw
    return url,link


def inspect_archive(camera,guide):
    address=camera.symbols['report_path']
    path=camera.board.read_memory(address,64,0).split(b'\0',1)[0].decode()
    card=CardFiles.for_board(camera.board)
    raw=card.read(path.split(':',1)[1].replace('\\','/'))
    (guide.output/'report.tar').write_bytes(raw)
    with tarfile.open(fileobj=BytesIO(raw)) as archive:
        assert archive.getnames()[-1]=='manifest.json'
        manifest=json.load(archive.extractfile('manifest.json'))
        jsonschema.validate(manifest,json.loads((Path(__file__).parents[1]/'schemas/manifest.schema.json').read_text()))
        assert manifest['format_version']==1 and manifest['firmware']==camera.catalog.firmware_id
        assert len(manifest['commit'])==40
        for item in manifest['files']:
            if item.get('status',0):
                assert item['path'] not in archive.getnames();continue
            data=archive.extractfile(item['path']).read()
            assert item.get('bytes',0)==len(data)
        assert archive.getnames()[0]=='screen.bmp'
        assert_archive_capture(archive,manifest,camera._bug_report_request,guide.output)
        records=archive.extractfile('fujimod-log.bin').read()
        assert records and len(records)%40==0
        jsonschema.validate(json.load(archive.extractfile('state.json')),json.loads((Path(__file__).parents[1]/'schemas/state.schema.json').read_text()))
    url,link=inspect_link(camera,path,raw,manifest)
    guide.report['bug_report']={'path':path,'bytes':len(raw),'manifest':manifest,'issue_url':url,'link':link}



@walkthrough('Report a camera bug')
def capture(camera,guide):
    with guide.fixture('Start with USB debugging off, applied through the native menu'):
        if usb_debug_value(camera):
            debug=ref(menu='usb_debug_item')
            camera.select_menu_item(debug)
            camera.open_menu_item(debug)
            camera.until('up',lambda menu:menu['selected_item']['value']==0,3)
            camera.press('menu')
            camera.return_to_shooting()
        assert usb_debug_value(camera)==0
    previous_usb=usb_debug_value(camera)
    guide.report['fixtures'].append({'description':'Delete/Fn8 GPIO3.3 and DISP/BACK ADC8 external levels',
        'limits':'Real stock scanning and debounce; no event, report or filesystem RAM injection'})
    with guide.step(t'Choose {shortcut.path()}',hold=2):
        assert camera.word('report_enabled')==1
        camera.select_menu_item(shortcut)
    camera.open_menu_item(shortcut)
    with guide.step('Turn the shortcut off',hold=2):
        camera.press('up',navigation=True)
        assert camera.menu()['selected_item']['value']==0
    camera.press('menu')
    assert camera.word('report_enabled')==0
    back_acts_on_press(camera,guide,shortcut)
    camera.verify_option('bug_report_shortcut_item',0,verify_disabled)
    with guide.step(t'Choose {shortcut.path()}',hold=2):
        camera.select_menu_item(shortcut)
    camera.open_menu_item(shortcut)
    with guide.step('Turn the shortcut back on',hold=2):
        camera.press('down',navigation=True)
        assert camera.menu()['selected_item']['value']==1
    camera.press('menu')
    assert camera.word('report_enabled')==1
    back_acts_on_press(camera,guide,shortcut)
    camera.verify_option('bug_report_shortcut_item',1,lambda camera,guide:verify_enabled(camera,guide,previous_usb))


def verify_disabled(camera,guide):
    with guide.step('Return to shooting to save OFF',hold=1):
        camera.return_to_shooting()
        wait(camera,lambda:saved_shortcut(camera,False),10)
    before=camera.word('report_serial')
    with guide.step(f'Holding the {shortcut_name(camera)} opens its stock Fn options instead',hold=1):
        with guide.action():long_press(camera,2)
        assert camera.word('report_serial')==before
        assert camera.word('report_phase')==0
        # Stock hold-to-assign (the button's Fn role options) is back while OFF.
        wait(camera,lambda:fn_roles_shown(camera),3,'Fn role options after the hold')
    camera.return_to_shooting()


def verify_enabled(camera,guide,previous_usb):
    with guide.step('Return to shooting to save ON',hold=1):
        camera.return_to_shooting()
        wait(camera,lambda:saved_shortcut(camera,True),10)
    with complete_report_captures(camera):
        with guide.step(f'Hold the {shortcut_name(camera)}',hold=2):
            with guide.action():
                with observe_request(camera):long_press(camera)
                wait(camera,lambda:camera.word('report_loading')==1,3,'loading report panel')
                assert camera.word('report_loading')==1
                wait_for_loading_or_panel(camera,camera.capture)
        with guide.step('Scan the QR code to report the bug',
                        'Connect your camera on the bug-report page to retrieve the report. Describe the problem, then choose Upload this information.',hold=6):
            wait(camera,lambda:camera.word('report_phase') in (4,5),30)
            assert camera.word('report_phase')==4,hex(camera.word('report_error'))
            # report_visible already holds during loading; USB is leased with the QR.
            wait(camera,lambda:camera.word('report_visible')==1 and camera.word('report_loading')==0
                 and camera.word('qr_pixels')!=0,30,'report QR panel')
            assert usb_debug_value(camera)!=0
            inspect_archive(camera,guide)
        with guide.step('Press DISP/BACK to return to the camera',hold=2):
            with guide.action():
                edge(camera,'disp_back_button',True)
                edge(camera,'disp_back_button',False)
                wait(camera,lambda:camera.word('report_visible')==0,10)
                wait(camera,lambda:usb_debug_value(camera)==previous_usb,3)
                pixels=camera.capture()
                barcode=zxingcpp.read_barcode(Image.open(BytesIO(pixels.png())))
                assert barcode is None or barcode.text!=guide.report['bug_report']['issue_url']


def dismiss(camera):
    edge(camera,back_of(camera),True)
    wait(camera,lambda:camera.word('report_visible')==0,10)
    edge(camera,back_of(camera),False)


# Stock deletes in playback on the delete button's press; a body whose shortcut is
# an Fn button has no such delete to leave to stock.
@needs_capability('control:delete_button')
@walkthrough('Hold the delete button for a bug report, or tap it as usual')
def hold_and_tap(camera,guide):
    camera.set_focus_mode('mf')
    with guide.step('Press the shutter to take a photo'):
        photo=camera.take_photo()
    serial=camera.word('report_serial')
    with guide.step(f'Tap the {shortcut_name(camera)}'):
        with guide.action():
            edge(camera,shortcut_of(camera),True)
            hold_for(camera,.3)
            edge(camera,shortcut_of(camera),False)
        # Fn8 has no role by default; the tap reached stock at its release.
        assert camera.word('report_serial')==serial and not requested(camera)
        assert not camera.menu_is_open()
    with guide.step('Press playback to view the photo'):
        camera.enter_playback(photo)
    with guide.step(f'Press the {shortcut_name(camera)} to delete the photo'):
        with guide.action():
            shown=camera.menu()['pointer']
            edge(camera,shortcut_of(camera),True)
            # Playback deletes on press; the shortcut leaves it to stock.
            wait(camera,lambda:camera.menu()['pointer']!=shown,3,'stock delete options on press')
            deleting=camera.menu()['pointer']
            hold_for(camera,HOLD_SECONDS+.5)
            assert not requested(camera)
            edge(camera,shortcut_of(camera),False)
        assert camera.menu()['pointer']==deleting
        assert camera.word('report_serial')==serial
    with guide.step('Press DISP/BACK to keep the photo'):
        with guide.action():
            edge(camera,back_of(camera),True)
            # The pointer can keep its last value once the delete options close.
            wait(camera,lambda:camera.menu()['pointer']!=deleting or not camera.menu_is_open(),3,
                 'DISP/BACK handled on press')
            edge(camera,back_of(camera),False)
    with guide.step('Half-press the shutter to return to shooting'):
        camera.half_press_shutter()
        camera.return_to_shooting()
    display=camera.word(camera.symbols['ui_input_settings']+0xf0)
    with complete_report_captures(camera):
        for seconds in (HOLD_SECONDS,3):
            with guide.step(f'Hold the delete button for {seconds:g} seconds'):
                with guide.action():long_press(camera,seconds)
                wait(camera,lambda:camera.word('report_phase') in (4,5),30)
                assert camera.word('report_phase')==4
                assert camera.word('report_visible')==1
                # The held press never reached stock: no Fn options, no display change.
                assert camera.word(camera.symbols['ui_input_settings']+0xf0)==display
                assert not camera.menu_is_open()
                if seconds==HOLD_SECONDS:
                    delete_on_report_screen(camera,display)
            with guide.step('Press DISP/BACK to exit'):
                with guide.action():dismiss(camera)
                assert camera.word(camera.symbols['ui_input_settings']+0xf0)==display


# The delete button in playback opens stock's ERASE choices on its press on
# every body; held past the shortcut deadline it takes no report.
@needs_capability('key:DELETE')
@walkthrough('Hold the delete button in playback to erase, not report')
def playback_hold(camera,guide):
    from tools.walkthroughs.target import stock_menus
    erase=stock_menus(camera.catalog.firmware_id).roots[0x3d]  # UI_SETP_PLAY_ERASE_MENU
    camera.set_focus_mode('mf')
    with guide.step('Press the shutter to take a photo'):
        photo=camera.take_photo()
    serial=camera.word('report_serial')
    with guide.step('Press playback to view the photo'):
        camera.enter_playback(photo)
    with guide.step(f'Hold the {shortcut_name(camera)} for {HOLD_SECONDS+.5:g} seconds'):
        with guide.action():
            edge(camera,shortcut_of(camera),True)
            wait(camera,lambda:camera.menu_is_open() and camera.menu()['pointer']==erase,3,
                 'stock ERASE choices on press')
            hold_for(camera,HOLD_SECONDS+.5)
            assert not requested(camera)
            edge(camera,shortcut_of(camera),False)
        assert camera.menu()['pointer']==erase
        assert camera.word('report_serial')==serial and camera.word('report_visible')==0
    with guide.step('Press DISP/BACK to keep the photo'):
        with guide.action():
            edge(camera,back_of(camera),True)
            wait(camera,lambda:not camera.menu_is_open() or camera.menu()['pointer']!=erase,3,
                 'DISP/BACK handled on press')
            edge(camera,back_of(camera),False)
        assert camera.word('report_serial')==serial


def delete_on_report_screen(camera,display):
    """On the report screen the delete button is dropped: a tap reaches no
    stock role and a hold takes no second report."""
    serial=camera.word('report_serial')
    for seconds in (.3,HOLD_SECONDS+.5):
        edge(camera,shortcut_of(camera),True)
        hold_for(camera,seconds)
        edge(camera,shortcut_of(camera),False)
        hold_for(camera,.3)
        assert camera.word('report_serial')==serial and camera.word('report_phase')==4,\
            ('delete on the report screen requested a report',seconds)
        assert camera.word('report_visible')==1 and camera.word('report_loading')==0
        assert camera.word(camera.symbols['ui_input_settings']+0xf0)==display
        assert not camera.menu_is_open()


# GPIO_KEY_RECORDS (emulator/viewer/x70_110/inputs.py): the playback key is 0x0b.
KEY_PLAYBACK=0x0b


@contextmanager
def observe_stock_keys(camera,events):
    """Record each key event stock receives at key_release_notification, in order.

    The camera reinstalls its instruction points from its own probe table
    (entering playback, observers arming and closing), so the address joins
    that table instead of being installed beside it."""
    from fujimod.emulator import registers
    address=camera.symbols['key_release_notification']
    added=address not in camera._probes
    if added:camera._probes[address]=[]
    callback=lambda cpu:events.append(cpu.reg_read(registers.R0))
    camera._observation_probes.setdefault(address,[]).append(callback)
    def refresh():
        paused=getattr(camera,'_paused_probe_points',None)
        points=sorted(set(camera._probes)|set(paused or ()))
        for core in (0,1):camera.board.native.instruction_points(core,points)
    refresh()
    try:yield
    finally:
        callbacks=camera._observation_probes[address]
        callbacks.remove(callback)
        if not callbacks:del camera._observation_probes[address]
        if added and not camera._probes.get(address) and address not in camera._observation_probes:
            del camera._probes[address]
        refresh()


def ui_mode(camera):
    # frame_policy.field_ce08: the stock UI mode the detector compares.
    return camera.word(camera.symbols['frame_policy']+0xce08)


@needs_capability('control:delete_button')
@walkthrough('Press playback while holding the delete button')
def playback_while_held(camera,guide):
    camera.set_focus_mode('mf')
    with guide.step('Press the shutter to take a photo'):
        camera.take_photo()
    shooting=ui_mode(camera)
    serial=camera.word('report_serial')
    for seconds in (.8,HOLD_SECONDS+.5):
        with guide.step(f'Hold the delete button, press playback, release delete after {seconds:g} seconds'):
            with guide.action():
                edge(camera,shortcut_of(camera),True)
                pressed=camera.board.virtual_ticks
                hold_for(camera,.2)
                camera.set_input('playback_button','pressed',edge=True)
                wait(camera,lambda:ui_mode(camera)==UI_MODE_PLAYBACK,3,'playback while delete is held')
                camera.set_input('playback_button','released',edge=False)
                hold_for(camera,.3)
                shown=camera.menu()['pointer']
                hold_for(camera,max(0,seconds-(camera.board.virtual_ticks-pressed)/TICKS_PER_SECOND))
                assert not requested(camera)
                edge(camera,shortcut_of(camera),False)
                hold_for(camera,.5)
            # The gesture changed mode, so it was dropped: no replayed tap
            # opened stock's delete prompt, and no report was taken.
            assert camera.menu()['pointer']==shown,'stock delete prompt after the dropped gesture'
            assert ui_mode(camera)==UI_MODE_PLAYBACK
            assert camera.word('report_serial')==serial and not requested(camera)
            assert camera.word('report_visible')==0
        with guide.step('Half-press the shutter to return to shooting'):
            camera.half_press_shutter()
            camera.return_to_shooting()
        assert ui_mode(camera)==shooting
    stock_events=[]
    with guide.step(f'Tap the {shortcut_name(camera)} and press playback as it is released'):
        with guide.action(),observe_stock_keys(camera,stock_events):
            edge(camera,shortcut_of(camera),True)
            hold_for(camera,.5)
            # Playback goes down 1 ms before delete comes up. In a sweep from
            # 40 ms before to 10 ms after, stock received playback first at
            # every lead and delete first at every lag; this is the closest
            # pair the emulator scanner produces to a shared scan.
            camera.set_input('playback_button','pressed',edge=False)
            hold_for(camera,.001)
            camera.set_input(shortcut_of(camera),'released',edge=False)
            wait(camera,lambda:camera.word('report_scan_contacts')==0,3,'bug-report detector scanner pass')
            wait(camera,lambda:ui_mode(camera)==UI_MODE_PLAYBACK,3,'playback after the release')
            camera.set_input('playback_button','released',edge=False)
            hold_for(camera,.3)
            shown=camera.menu()['pointer']
            hold_for(camera,.5)
        # The interrupted tap is not replayed after the playback press.
        guide.report['same_scan_stock_events']=stock_events
        assert KEY_PLAYBACK in stock_events,stock_events
        # No delete event at all: neither before playback (the tap was
        # interrupted) nor replayed after it.
        assert not any(event in (557,557+64,557+128) for event in stock_events),stock_events
        assert camera.menu()['pointer']==shown,'stock delete prompt from a replayed tap'
        assert camera.word('report_serial')==serial and not requested(camera)
    with guide.step('Half-press the shutter to return to shooting'):
        camera.half_press_shutter()
        camera.return_to_shooting()
