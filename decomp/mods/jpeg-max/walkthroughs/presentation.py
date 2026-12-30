"""Review actual applied quality artwork beside stock FINE."""
from fujimod.walkthroughs import walkthrough
from .quality import KEYS, applied_quality, assign_quick


@walkthrough('Compare applied stock FINE and ULTRAFINE Q tiles')
def quick_tiles(camera,guide):
    assign_quick(camera,guide)
    for index,label in ((0,'FINE'),(5,'ULTRAFINE')):
        camera.press('q',navigation=True)
        node=camera.word('jpeg_max_quick')
        tile=next(row['index'] for row in camera.menu()['raw_items'] if row['child_pointer']==node)
        camera.select_q_tile(tile//4+1,tile%4+1)
        for _ in range(7):
            current=KEYS.index(camera.word('jpeg_max_value'))
            if current==index:
                break
            camera.dial(1 if current<index else -1)
        else:
            raise AssertionError(f'Q could not select {label}')
        if index==0:
            # Make a native choice before returning to the default FINE value.
            camera.dial(1)
            assert KEYS.index(camera.word('jpeg_max_value'))==1
            camera.dial(-1)
        with guide.step('IMAGE QUALITY Q: '+label):
            assert camera.menu()['selected_item']['child_pointer']==node
            assert camera.word('jpeg_max_value')==KEYS[index]
        camera.half_press_shutter()
        applied_quality(camera,guide,index)
