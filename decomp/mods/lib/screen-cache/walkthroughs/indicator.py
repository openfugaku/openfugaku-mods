"""Native bound-button changes retain their rendered value until expiry."""
from tools.walkthroughs.card_json import card_json
from io import BytesIO
import json
import struct
import numpy as np
from PIL import Image
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files, settings_loaded
from tools.walkthroughs.display import capture_display
from tools.walkthroughs.binding_indicator import wait_for_indicator_presentation
from tools.walkthroughs.target import firmware_id
from tools.bringup.control_mod import documents
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs


def _dial():
    """Settings name and physical control of the body's first enrolled non-ring turning control:
    each detent applies its bound choice at once.
    A bound button opens the action's picker instead (lib/bindings core/bindings.c button_press)."""
    profile=StockInputs(firmware_id())
    body,_=documents(firmware_id())
    table={row['id']:row for row in profile.controls()['controls']}
    return next((identifier,table[identifier].get('control_id',identifier)) for identifier in profile.profile['binding_controls']
                if table[identifier].get('kind')=='turning'
                and (body['controls'].get(identifier,{}).get('behavior') or {}).get('kind')!='ring')


DIAL,PHYSICAL_DIAL=_dial()


def indicator(camera,guide):
    with guide.step('Turn '+DIAL.replace('_',' ').upper()+' to change ISO'):
        camera.turn_control(PHYSICAL_DIAL,-1)
        camera.wait_until(lambda:camera.word('bindings_indicator_shown')>0,'bound ISO change indicator')
    with guide.step('View the new ISO value'):
        wait_for_indicator_presentation(camera)
        frame=camera.capture()
        fields=struct.unpack('<15I',camera.board.read_memory(camera.symbols['indicator_cache'],60,0))
        width,height,front=fields[2],fields[3],fields[8]
        assert fields[12]==1 and fields[13]>0 and fields[14]==0,fields
        source=fields[6+front]&0x3fffffff
        bitmap=np.frombuffer(camera.board.read_memory(source,width*height*4,0),np.uint8).reshape(height,width,4)
        ink=(bitmap==255).all(axis=2)
        assert int(ink.sum())>20,'Native ISO renderer produced no opaque white glyphs'
        actual=np.array(Image.open(BytesIO(frame.png())).convert('RGB'))
        patch=actual[fields[10]:fields[10]+height,fields[9]:fields[9]+width]
        assert float((patch[ink]>250).all(axis=1).mean())>.98,'Cached ISO glyphs are absent from scanout'
        guide.report['indicator_cache']=dict(width=width,height=height,renders=fields[13],opaque_ink=int(ink.sum()))
        from importlib import import_module
        windows=import_module('decomp.mods.lib.screen-cache.walkthroughs.windows')
        with windows.publications(camera,guide,'binding indicator',cache='indicator_cache'):
            camera.advance(24_000_000)
        assert camera.word(camera.symbols['indicator_cache']+52)==fields[13]
    with guide.step('Wait for the indicator to disappear'):
        camera.wait_until(lambda:camera.word('bindings_indicator_shown')==0,'indicator expiry',seconds=3)
        def withdrawn():
            # The timer's state change and shadow writes precede display
            # publication. Require the actual native window withdrawal.
            camera.render_wait_probe()
            state=card_json(capture_display(camera).state)
            return all(int(plane['source'],0)!=source for plane in state.get('graphics',[]))
        try:
            camera.wait_until(withdrawn,'expired indicator window withdrawal',seconds=3)
        finally:
            guide.report['indicator_expiry']=dict(indicator_shown=camera.word('bindings_indicator_shown'),
                published=card_json(capture_display(camera).state).get('graphics',[]),
                sequence=camera.word('publication_sequence'),shown=camera.word('shown_count'))
        camera.capture()
        scanout=card_json(capture_display(camera).state)
        assert all(int(plane['source'],0)!=source for plane in scanout.get('graphics',[]))


@card_files({'FUJIMOD/SETTINGS.JSN':json.dumps({
    'controls':{'dial':{'version':3,DIAL:{'action':'iso'}}}}).encode()})
@walkthrough('View a retained ISO change in hardware windows')
def compositor(camera,guide):
    settings_loaded(camera,'fujimod_bindings_settings')
    indicator(camera,guide)
