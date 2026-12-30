"""Explicit candidate card packaging; default preserves internal storage paths."""
import argparse
import json
from pathlib import Path

from fujimod import recovery
from . import image


def packaging_for(document, mode):
    established=document['facts']['sd_packaging']['value']
    if established is not None:return established
    candidate=document['facts'].get('sd_card_candidate',{}).get('value')
    if candidate is None:raise ValueError('No located SD card packaging for this update')
    header=document['facts'].get('boot_header',{}).get('value')
    if header is not None and header.get('architecture')=='aarch64':
        from .xp5_boot_header import packaging
        return packaging(header)
    packaging=dict(candidate)
    packaging['edits']=([] if mode=='header-rom-probe' else document['facts']['xp4_preloaded']['value']['header_edits'])
    return packaging


def build(firmware_id, mode='sd-boot-v1-dual-boot', *, managed_data=None, facts_path=None,mods=None):
    if mode=='loader-mods':
        if mods is None or managed_data is not None or facts_path is not None:
            raise ValueError('A loader+mods card needs exactly a mod build directory')
        from .exr2_segment_loader import build as loader_mods
        result,document,inverted=loader_mods(firmware_id,mods)
        packaging=packaging_for(document,mode)
        files,_=recovery.package(result,packaging,inverted)
        result.manifest['card']=dict(status='candidate',mode=mode,default_mode='sd-boot-v1-dual-boot',
            header_sha256=image.sha(files['ffsys.bin']),source_header_sha256=packaging['header_sha256'],
            header_edits=packaging.get('edits',[]),rom_contract_verified=False,internal_storage_paths='stock',
            storage_redirect_stage=None,limits=list(packaging.get('limits',[])))
        return result,document,inverted
    if mode not in ('sd-boot-v1-dual-boot','header-rom-probe'):
        raise ValueError('Unknown candidate card mode: '+mode)
    variant={'sd-boot-v1-dual-boot':'full','header-rom-probe':'header-rom-probe'}[mode]
    if managed_data is not None:
        raise ValueError('Card construction preserves per-camera internal storage')
    result,document,inverted=image.build(firmware_id,variant,managed_data=managed_data,facts_path=facts_path)
    header=document['facts'].get('boot_header',{}).get('value')
    if mode!='header-rom-probe' and header is not None and header.get('architecture')=='aarch64':
        raise ValueError('XP5 stock setup overwrites the preloaded reset selector; use setup-card with qualified setup bindings')
    packaging=packaging_for(document,mode)
    if mode == 'sd-boot-v1-dual-boot' and header is None:
        from tools import firmware_registry as registry
        source = registry.source_path(registry.load(firmware_id)).read_bytes()
        result = recovery.startup_indicator(firmware_id, source, result)
    if mods is not None:
        if mode=='header-rom-probe':raise ValueError('A header/ROM probe cannot include FujiMod changes')
        from .mods import compose
        from .xp4_mods import card_free_windows
        result=compose(result,mods,firmware_id,document['firmware_sha256'],free_windows=card_free_windows(firmware_id))
    if mode=='sd-boot-v1-dual-boot' and result.manifest.get('storage_redirect') is not None:
        raise ValueError('Dual boot must preserve stock internal storage drivers')
    redirect=result.manifest.get('storage_redirect')
    limits=list(packaging.get('limits',[]))
    if mode!='header-rom-probe' and document['facts'].get('xp4_preloaded'):
        limits=[line for line in limits if not line.startswith('Preserved continuation copies')]
        limits.append('Header loader copy is skipped; preceding clock/controller setup still uses absolute flash table addresses')
    if redirect is not None:
        limits.append('Recovery redirects only the located '+redirect['config']['stage']+
            ' storage interface; complete application coverage and flash-free boot remain unqualified')
    selected=packaging_for(document,mode)
    files,_=recovery.package(result,selected,inverted)
    result.manifest['card']=dict(status='candidate',mode=mode,default_mode='sd-boot-v1-dual-boot',
        header_sha256=image.sha(files['ffsys.bin']),source_header_sha256=packaging['header_sha256'],
        header_edits=selected.get('edits',[]),rom_contract_verified=False,
        internal_storage_paths='explicit C recovery transport' if redirect else 'stock',
        storage_redirect_stage=redirect['config']['stage'] if redirect else None,
        limits=limits)
    return result,document,inverted


def reloaded_ranges(firmware_id,data):
    """RAM sections the application reloads from flash, checked against the image's section table."""
    import struct
    from tools import firmware_registry as registry, stock_facts
    path=stock_facts.firmware_file(registry.load(firmware_id),'sd-boot-v1-reloads.json')
    if not path.exists():raise ValueError(firmware_id+': no located flash-reloaded sections for a lean card')
    document=json.loads(path.read_text())
    if document['schema']!=1 or document['firmware_id']!=firmware_id:raise ValueError('Reload facts identify another firmware')
    ranges=[]
    for row in document['sections']:
        entry=int(row['table_entry'],0);expected=[int(w,0) for w in row['entry_words']]
        if list(struct.unpack_from('<%dI'%len(expected),data,entry))!=expected:
            raise ValueError('Section table differs from reload fact: '+row['name'])
        ranges.append((expected[1],expected[1]+expected[6]))
    return ranges


def write(output,result,document,inverted,*,packing='complete'):
    """`packing='packed'` writes a shorter ffboot.bin that expands to the same RAM (tools/sd_boot/sd_boot_v1_packed.py)."""
    packaging=packaging_for(document,result.manifest['card']['mode'])
    files,error=recovery.package(result,packaging,inverted)
    if packing not in ('complete','packed','packed-lean'):raise ValueError('Unknown ffboot.bin packing: '+packing)
    result.manifest['card']['packing']=dict(kind=packing)
    if packing in ('packed','packed-lean'):
        if result.manifest['card']['mode']!='sd-boot-v1-dual-boot' or files.get('ffboot.bin')!=result.data:
            raise ValueError('Packing requires a dual-boot card whose ffboot.bin is the complete RAM image')
        from . import sd_boot_v1_packed
        unloaded=reloaded_ranges(result.manifest['firmware'],result.data) if packing=='packed-lean' else ()
        files['ffboot.bin'],record=sd_boot_v1_packed.pack(result.data,reserved_ram=result.manifest.get('reserved_ram',[]),
                                               unloaded=unloaded)
        result.manifest['card']['packing'].update(record)
    return image.write_files(output,result,files,error)


def main():
    parser=argparse.ArgumentParser(description='Emit candidate SD card files; dual boot preserves stock storage by default')
    parser.add_argument('firmware')
    parser.add_argument('--mode',choices=('sd-boot-v1-dual-boot','header-rom-probe','loader-mods'),default='sd-boot-v1-dual-boot',
        help='loader-mods: stock first stage plus the --mods payload, patched into RAM as the update loads (EXR II)')
    parser.add_argument('--output',type=Path,required=True)
    parser.add_argument('--facts',type=Path)
    parser.add_argument('--mods',type=Path,help='checked mod.py image build; settings/calibration remain stock in dual boot')
    parser.add_argument('--packing',choices=('complete','packed','packed-lean'),default='complete',
        help='packed: shorter ffboot.bin whose first stage expands it to the same RAM; packed-lean also leaves out '
             'sections the application reloads from flash (both camera-unverified)')
    args=parser.parse_args()
    result,document,inverted=build(args.firmware,args.mode,facts_path=args.facts,mods=args.mods)
    manifest=write(args.output,result,document,inverted,packing=args.packing)
    print(json.dumps({key:manifest[key] for key in ('firmware','variant','card','bytes','sha256','files')},indent=2))


if __name__=='__main__':
    main()
