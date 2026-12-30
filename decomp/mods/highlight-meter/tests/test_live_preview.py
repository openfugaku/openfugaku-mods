#!/usr/bin/env python3
"""Cold RustBoard bright-scene live AE and first-S1 regression.

--build must be an image build; --out is a fresh ignored directory. Native
menus select every stock choice and HIGHLIGHT before the first physical S1.
"""
import argparse
from hashlib import sha256
import json
from pathlib import Path

ROOT=Path(__file__).resolve().parents[4]


def run(build,out,white_luminance=500.,compare_stock=None,settings_file=None,owner_settings=False):
    from emulator.viewer.x70_110.walkthrough import X70Camera
    from tools.walkthroughs.inventory import Inventory
    from tools.walkthroughs.__main__ import walkthroughs
    from fujimod.walkthroughs import Guide
    out.mkdir(parents=True,exist_ok=False)
    inventory=Inventory(build)
    if inventory.manifest['mode']!='image':
        raise ValueError('The cold live-preview regression requires an image build')
    guides=dict(walkthroughs(['highlight-meter'],target='x70-110'))
    preview=guides['highlight-meter/live_preview/preview']
    class BrightSceneCamera(X70Camera):
        def _default_scene(self):
            preview.function.__globals__['bright_scene'](self,white_luminance)
    settings=None if settings_file is None else settings_file.read_bytes()
    files={} if settings is None else {'FUJIMOD/SETTINGS.JSN':settings}
    board_options=(dict(storage_profile='captured',settings='owner',user_journals='restored',
        mcu_profile='captured-backup',camera_settings=None) if owner_settings else None)
    camera=BrightSceneCamera(inventory,out,catalog=inventory.camera_catalog,card_files=files,
        board_options=board_options)
    try:
        assert not camera.board.discovery
        identity=dict(manifest_sha256=sha256((build/'manifest.json').read_bytes()).hexdigest(),
            firmware_sha256=inventory.manifest['firmware_sha256'])
        guide=Guide(camera,out/'guide',identity=identity,title=preview.title,video=False)
        result=guide.run(preview.function,prerequisites=[('photometry/ready',preview.start_from)])
        receipt=dict(
            identity=identity,live=result['live_preview'],s1=result['highlight_s1'],
            s1_jump_ev=result['highlight_s1_jump_ev'],s1_program_jump_ev=result['highlight_s1_program_jump_ev'],
            failure=camera.board.failure,inputs=result['inputs'],profile=camera.options,
            settings_sha256=None if settings is None else sha256(settings).hexdigest(),
            owner_settings=owner_settings)
        if compare_stock is not None:
            before=json.loads(compare_stock.read_text())
            def stock_bytes(state):
                report=next(row for row in reversed(state['program']) if row['kind']=='report_limits')
                return [report['report_sha256'],report['program_sha256'],state['exposure']['publication_sha256']]
            receipt['stock_comparison']={mode:dict(before=stock_bytes(before['live'][mode]),
                after=stock_bytes(receipt['live'][mode])) for mode in ('MULTI','SPOT','AVERAGE')}
        (out/'live-preview.json').write_text(json.dumps(receipt,indent=2)+'\n')
        if compare_stock is not None:
            for mode,comparison in receipt['stock_comparison'].items():
                assert comparison['before']==comparison['after'], f'{mode} report/program/publication bytes changed'
        print(json.dumps(dict(receipt=str(out/'live-preview.json'),s1_jump_ev=result['highlight_s1_jump_ev'],
            preview_light={mode:data['exposure']['preview_light'] for mode,data in result['live_preview'].items()})))
    finally:camera.board.close()


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build',type=Path,required=True)
    parser.add_argument('--out',type=Path,required=True)
    parser.add_argument('--white-luminance',type=float,default=500.)
    parser.add_argument('--compare-stock',type=Path,help='Before receipt whose stock report/program/publication must match')
    parser.add_argument('--settings-file',type=Path,help='Supply FUJIMOD/SETTINGS.JSN on the initial SD media')
    parser.add_argument('--owner-settings',action='store_true',help='Boot the captured owner NAND/MCU settings fixture')
    args=parser.parse_args()
    run(args.build,args.out,args.white_luminance,args.compare_stock,args.settings_file,args.owner_settings)
