"""Compose a checked region-and-word mod build into a preloaded RAM image."""
import json
from pathlib import Path
import struct
import zlib

from fujimod.recovery import RamImage
from .image import sha


def number(value):
    return int(value,0) if isinstance(value,str) else value


def fits_window(address, end, windows):
    return any(number(row['address']) <= address
               and end <= number(row['address']) + number(row['size']) for row in windows)


def outside_windows(image, address, end, windows):
    """The image bytes in address..end with every free window's bytes left out: a region may replace a
    free window's stock bytes (a section the firmware never uses) but no other nonzero byte."""
    kept=bytearray(image[address:end])
    for row in windows:
        low=max(address,number(row['address']));high=min(end,number(row['address'])+number(row['size']))
        if low<high:kept[low-address:high-address]=bytes(high-low)
    return kept


def loader_words(manifest):
    """The addresses the loader writes or protects in a base image (its edits and protected words)."""
    return {number(e['address']) for e in manifest.get('edits',[])} | {
        number(address) for address in manifest.get('protected_words',[])}


def read_file(directory,entry):
    path=(directory/entry['file']).resolve()
    if not path.is_relative_to(directory.resolve()):raise ValueError('Mod artifact escapes its build directory')
    data=path.read_bytes()
    if sha(data)!=entry['sha256']:raise ValueError('Mod artifact hash differs: '+entry['file'])
    return data


def compose(base,directory,firmware_id,firmware_sha256,*,free_windows=()):
    """Compose mods, allowing verified zero padding inside declared free windows."""
    directory=Path(directory);payload=(directory/'manifest.json').read_bytes();manifest=json.loads(payload)
    if manifest.get('target')!=firmware_id or manifest.get('firmware_sha256')!=firmware_sha256:
        raise ValueError('Mod manifest identifies a different firmware')
    if manifest.get('mode')!='image' or any(o['placement']!='region' for o in manifest.get('overrides',[])):
        raise ValueError('SD composition requires an image build with region overrides (--no-in-place)')
    regions=[];runtime_zero=[];uninitialized=[]
    for entry in manifest.get('regions',[]):
        address=number(entry['address']);size=number(entry['size'])
        if address<0 or address&3 or size<0 or address+size>0x40000000:
            raise ValueError('Invalid mod region size/address')
        if entry.get('initialization')=='uninitialized':
            if 'file' in entry or size==0:
                raise ValueError('Uninitialized mod regions need a nonempty extent and no payload file')
            # The mods clear it themselves; inside the card's RAM image only a gap that image
            # leaves zero will do (the layout and reservation checks below apply to it too).
            if any(base.data[address:address+size]):
                raise ValueError('Uninitialized mod region overlaps the card image')
            uninitialized.append((address,address+size,entry))
            continue
        data=read_file(directory,entry)
        if size!=len(data):
            raise ValueError('Invalid mod region size/address')
        if entry.get('initialization')=='runtime-zero':
            # Cache spill BSS: the mods' early runtime initializer zeroes it before
            # any use (x70mod_clear_spill_bss), so the card need not carry it.
            if any(data):raise ValueError('Runtime-zero mod region holds nonzero bytes: '+entry['file'])
            runtime_zero.append((address,address+len(data),entry))
        regions.append((address,data,entry))
    # Runtime-zero regions never extend the image (each would add only zero sectors).
    end=max([len(base.data),*(address+len(data) for address,data,entry in regions
                              if entry.get('initialization')!='runtime-zero')])
    image=bytearray(end);image[:len(base.data)]=base.data
    placed=[];layout=list(base.manifest['layout'])
    for address,data,entry in regions:
        limit=address+len(data)
        if any(address<b and a<limit for a,b in placed):raise ValueError('Mod regions overlap')
        if not fits_window(address, limit, free_windows):
            for row in layout:
                low,high=number(row['ram']),number(row['end'])
                # A region may reach into a free window (a stock section the firmware never uses, with its
                # evidence in the target); every overlap with initialized RAM must lie inside one.
                if (address<high and low<limit and not row['name'].endswith('BSS (zero)')
                        and not fits_window(max(address,low), min(limit,high), free_windows)):
                    raise ValueError('Mod region overlaps initialized RAM: '+row['name'])
        redirect=base.manifest.get('storage_redirect')
        if redirect:
            config=redirect['config']
            for key,size in [('code_address','code_size'),('firmware_address','firmware_capacity'),('managed_address','managed_size')]:
                low=config[key];high=low+config[size]
                if address<high and low<limit:raise ValueError('FujiMod region overlaps RAM storage transport/backing')
        for reservation in base.manifest.get('reserved_ram',[]):
            if address<reservation['end'] and reservation['address']<limit:
                raise ValueError('FujiMod region overlaps '+reservation['name'])
        if any(outside_windows(image, address, limit, free_windows)):
            raise ValueError('Mod region replaces nonzero RAM bytes')
        if any(address<=edit+3 and edit<limit and fits_window(edit, edit+4, free_windows)
               for edit in loader_words(base.manifest)):
            raise ValueError('Mod region replaces a loader edit or protected word in a free window')
        image[address:limit]=data[:max(0,min(limit,len(image))-address)];placed.append((address,limit))
    for address,limit,entry in uninitialized:
        if any(address<b and a<limit for a,b in placed):raise ValueError('Mod regions overlap')
        for row in layout:
            low,high=number(row['ram']),number(row['end'])
            if address<high and low<limit:
                raise ValueError('Uninitialized mod region overlaps initialized RAM: '+row['name'])
        redirect=base.manifest.get('storage_redirect')
        if redirect:
            config=redirect['config']
            for key,size in [('code_address','code_size'),('firmware_address','firmware_capacity'),('managed_address','managed_size')]:
                low=config[key];high=low+config[size]
                if address<high and low<limit:raise ValueError('Uninitialized mod region overlaps RAM storage transport/backing')
        if any(address<reservation['end'] and reservation['address']<limit
               for reservation in base.manifest.get('reserved_ram',[])):
            raise ValueError('Uninitialized mod region overlaps reserved preloaded data or code')
        placed.append((address,limit))
    written=loader_words(base.manifest)
    applied=[]
    for word in manifest.get('words',[]):
        address,old,new=(number(word[key]) for key in ('address','old','new'))
        if address&3 or not 0<=address<=len(image)-4 or address in written:
            raise ValueError('Invalid, duplicate or loader-conflicting mod word')
        if any(address<high and low<address+4 for low,high in placed):
            raise ValueError('Mod stock word overlaps an emitted region')
        if any(address<r['end'] and r['address']<address+4 for r in base.manifest.get('reserved_ram',[])):
            raise ValueError('Mod stock word overlaps reserved preloaded data or code')
        if struct.unpack_from('<I',image,address)[0]!=old:raise ValueError(f'Mod old word differs at {address:#x}')
        struct.pack_into('<I',image,address,new);written.add(address);applied.append(word)
    # Region-mode manifests account for every changed stock byte through
    # their word list. Do not silently ignore a changed section or an in-place body.
    for name,entry in manifest.get('sections',{}).items():
        if entry.get('changed'):
            data=read_file(directory,entry);address=number(entry['address'])
            if len(data)!=entry['size'] or bytes(image[address:address+len(data)])!=data:
                raise ValueError('Mod section changes are not reproduced by its word writes: '+name)
    layout += [dict(name='FujiMod region',ram=hex(a),end=hex(a+len(data)),source=entry['file']) for a,data,entry in regions
               if not (entry.get('initialization')=='runtime-zero' and a>=len(image))]
    layout += [dict(name='FujiMod runtime-zero region (not on card)',ram=hex(max(a,len(image))),end=hex(b),
                    source=entry['file']) for a,b,entry in runtime_zero if b>len(image)]
    layout += [dict(name='FujiMod uninitialized region (not on card)',ram=hex(a),end=hex(b),
                    source=entry.get('section', entry.get('name', 'mod')))
               for a,b,entry in uninitialized]
    record=dict(base.manifest,bytes=len(image),sha256=sha(image),layout=layout,
        runtime_zero=[dict(address=max(a,len(image)),end=b,source=entry['file']) for a,b,entry in runtime_zero if b>len(image)],
        uninitialized=[dict(address=a,end=b,source=entry.get('section', entry.get('name', 'mod')))
                       for a,b,entry in uninitialized],
        mods=dict(manifest_sha256=sha(payload),target=firmware_id,selection=manifest['mods'],
                  availability=manifest['availability'],regions=manifest.get('regions',[]),words=applied))
    return RamImage(bytes(image),record)


def build_ffinit_card(firmware_id, output, mod_directory):
    """Compose an existing image mod into a Rust-built cold startup card."""
    from fujimod import recovery
    from tools import firmware_registry as registry
    source = registry.source_path(registry.load(firmware_id)).read_bytes()
    recipe = recovery.recipe(firmware_id)
    plan = recovery.cold_plan(firmware_id, source)
    base = recovery.transform(registry.invert(source), plan)
    files = recovery.build(firmware_id, source, startup=True)
    manifest = dict(base.manifest,bytes=len(files['ffboot.bin']),sha256=sha(files['ffboot.bin']))
    preload = recipe['cold_start']['preload']
    asset = json.loads((registry.ROOT/'fujimod/crates/recovery/assets/sd-boot-v1-xp4-loader.generated.json').read_text())['preloaded']
    config = asset['address'] + asset['symbols']['preloaded_config']
    ranges = [struct.unpack_from('<4I', files['ffboot.bin'], config + 84 + index * 16)
              for index in range(len(preload['ranges']))]
    manifest['reserved_ram'] = [dict(name='preloaded program',address=asset['address'],end=asset['address']+asset['size'])]
    manifest['reserved_ram'] += [dict(name=row['name'],address=address,end=address+size)
        for row, (_,address,size,_) in zip(preload['ranges'],ranges) if address]
    manifest['reserved_ram'] += [dict(name=row['name'],address=row['address'],
        end=row['address']+row['source']['decoded_size']) for row in preload['placements']]
    manifest['reserved_ram'] += [dict(name=row['name'],address=row['address'],
        end=row['address']+row['size']) for row in preload['exclusions']]
    defaults = preload['defaults']
    manifest['reserved_ram'].append(dict(name='startup defaults staging', address=defaults['address'],
        end=defaults['address']+defaults['size']))
    base = RamImage(files['ffboot.bin'],manifest)
    base.manifest['protected_words'] = [recipe['cold_start']['mode_flag'], *[e['address'] for e in plan['edits']]]
    base.manifest['protected_words'] += [preload[key]['address'] for key in ('byte_reader','indexed_reader')]
    base.manifest['protected_words'] += [p['address'] for p in preload['discards']+preload['resources']]
    base.manifest['protected_words'] += [e['address'] for e in preload['edits']]
    base.manifest['protected_words'] += [p['address'] for p in defaults['calls']]
    result = compose(base, mod_directory, firmware_id, recipe['source_sha256'])
    api = recipe['file_api']
    workspace = (len(result.data)+0xffff)&~0xffff
    init, manifest = recovery.compile_ffinit(firmware_id, source, result.data, api['load_address'], api, workspace)
    files.update({'ffinit.bin': init, 'ffboot.bin': result.data, recipe['update_filename']: source})
    output = Path(output)
    output.mkdir(parents=True, exist_ok=False)
    for name, data in files.items(): (output/name).write_bytes(data)
    manifest.update(schema="sd-boot-v1-startup-sd-card",generation=recipe["generation"],firmware_id=firmware_id,firmware_sha256=recipe["source_sha256"],accepted=False,
                    ffboot=dict(bytes=len(result.data),sha256=sha(result.data),crc32=zlib.crc32(result.data)),files={name:dict(bytes=len(data),sha256=sha(data)) for name,data in files.items()},
                    cold_start=dict(preloaded_worker=recovery.cold_worker(firmware_id,source),preserved_mode_flag=dict(address=recipe['cold_start']['mode_flag'],value=1),
                        words=[e for e in plan['edits'] if e['new']==0xe3530000]),ram_mods=result.manifest['mods'])
    (output/'manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
    return manifest
