"""Semantic menu/Q artwork sources and deterministic firmware resource generation."""
import json
from pathlib import Path
import re
import struct
from functools import lru_cache
from tools import stock_facts

ROOT = Path(__file__).resolve().parents[2]

# Native OSD units. Row artwork is fitted into the stock icon column; Q values
# have a wider, shorter viewport. These budgets are verified before packaging.
BUDGETS = {'menu': (40, 40), 'qtile': (96, 48), 'qbadge': (48, 48)}


class IconError(ValueError):
    pass


@lru_cache(maxsize=None)
def _stock_catalog(firmware_id):
    """The stock resource catalog read through that firmware's checked getter layout.

    The executable maps of newer bodies omit the resource bank, so this reads the
    initialized raw DAT sections the stock loader declares, like the menu layout
    locator. Returns a reader with `.segments`/`.read` and the catalog entries.
    """
    return _stock_catalog_impl(firmware_id)


def _stock_catalog_impl(firmware_id):
    from tools import firmware_registry as registry
    from tools.firmware_bytes import read_inverted
    from tools.gvff import catalog_from_layout
    from tools.sd_boot.image import source_bytes
    from tools.bringup.locators import menu_layout
    from tools.bringup.locators.corpus import Corpus

    entry = registry.load(firmware_id)
    facts = json.loads((stock_facts.firmware_file(entry, 'facts.json')).read_text())['facts']['menu_resources']['value']
    sections = menu_layout.resource_sections(Corpus(firmware_id))
    raw = read_inverted(registry.source_path(entry), sha256=entry['source']['sha256'],
                        size=entry['source']['size'])
    regions = [(region['address'], source_bytes(raw, region['source'])) for region in sections]

    class Reader:
        def __init__(self):
            self.segments = [(base, len(data), data) for base, data in regions]

        def read(self, address, size):
            for base, length, data in self.segments:
                if base <= address and address + size <= base + length:
                    return data[address - base:address - base + size]
            raise IconError(f'unknown stock artwork address {address:#x}')

    reader = Reader()
    layout = dict(table=facts['table'], final_table=facts['final_table'],
                  final_first_index=facts['final_first_index'], last_index=facts['last_index'])
    return reader, catalog_from_layout(reader, layout)


def library_svg(name):
    """Resolve a menu icon in the shared SVG library."""
    if not isinstance(name, str) or not re.fullmatch(r'[a-z0-9]+(?:-[a-z0-9]+)*(?:\.generated)?', name):
        raise IconError(f'invalid camera icon library name: {name!r}')
    return ROOT / 'fujimod/packages/camera-icons/svg' / (name + '.svg')


def source_path(mod_dir, kind, reference):
    if kind == 'library':
        return library_svg(reference)
    path = mod_dir / reference
    if not path.resolve().is_relative_to(mod_dir.resolve()):
        raise IconError(f'{kind.upper()} must be inside the mod directory: {reference}')
    return path


def identity(name):
    parts = name.split('.')
    if len(parts) < 3 or not re.fullmatch(r'[A-Za-z_]\w*', parts[0]) or parts[-1] != 'icon' or parts[-2] not in BUDGETS:
        raise IconError(f'{name}: expected setting[.option].menu.icon or .qtile.icon, or an action.qbadge.icon')
    option = '.'.join(parts[1:-2]) or None
    if any(not p for p in parts): raise IconError(f'{name}: empty identity component')
    return parts[0], option, parts[-2]


def rectangle_vector(width, height, rectangles):
    from tools.gvff import GVFF, Paint, PathRecord
    import math
    from numbers import Real
    if not all(isinstance(v,int) and not isinstance(v,bool) and 0<v<=65535 for v in (width,height)):
        raise IconError("vector dimensions must be positive 16-bit integers")
    if not isinstance(rectangles,list) or not rectangles: raise IconError('vector needs nonempty rectangles')
    word = lambda value: struct.unpack('<I', struct.pack('<f', value))[0]
    paths = []
    for rect in rectangles:
        if not isinstance(rect,(list,tuple)) or len(rect) != 4: raise IconError('rectangle requires x, y, width, height')
        x, y, w, h = rect
        if not all(isinstance(v,Real) and not isinstance(v,bool) and math.isfinite(v) for v in rect):
            raise IconError("rectangle coordinates must be finite numbers")
        if w <= 0 or h <= 0 or x < 0 or y < 0 or x+w > width or y+h > height:
            raise IconError(f'rectangle {rect} exceeds {width}x{height}')
        # Authored top-left coordinates become stock OpenVG y-up coordinates.
        y = height-y-h
        paths.append(PathRecord([2,0,1,0,0,0x29a,0x1900,0x1800,0x1700,word(1),word(10),5,32],
                                bytes((2,4,4,4,0)),bytes(3),
                                struct.pack('<8f',x,y,x+w,y,x+w,y+h,x,y+h),0))
    header = struct.pack('<10I4f',0x46465647,0,0x10002,0,56,len(paths),1,0,0x29a,0,0,height,width,0)
    return GVFF(header,[],[Paint([0,0x1b00,0,0,0,word(1),0,0,0])],paths)


def generate(spec, mod_dir, out_dir, inputs):
    prefix = spec.get('prefix', mod_dir.name.replace('-', '_'))
    lines = ['/* Generated semantic artwork; edit assets.json. */']
    if spec.get('icons'):
        lines.append('#include "x70_menu.h"')
    if spec.get('actions'):
        lines.extend(('#include "x70_resources.h"', '#include "x70_bitmaps.h"'))
    namespaces = {namespace: spec.get(namespace, {}) for namespace in ('icons', 'actions')}
    for namespace, entries in namespaces.items():
        if not isinstance(entries, dict):
            raise IconError(namespace + ' must map semantic names to artwork sources')
    if namespaces['actions']:
        lines.append('#include "fm_action_artwork.h"')
    names = [name for entries in namespaces.values() for name in entries]
    if names:
        lines.extend(_generate_entries(namespaces, prefix, mod_dir, inputs))
        (out_dir/(prefix+'_menu_artwork.c')).write_text('\n'.join(lines)+'\n')
    return names


def _generate_entries(namespaces, prefix, mod_dir, inputs):
    from tools.gvff import GVFF
    lines = []
    resources, active = {}, set()
    def source(identity_key):
        namespace, name = identity_key
        icons = namespaces[namespace]
        if identity_key in resources: return resources[identity_key]
        if identity_key in active: raise IconError('cyclic artwork reuse: '+name)
        active.add(identity_key)
        if name not in icons: raise IconError('missing reused artwork: '+name)
        setting, option, role = identity(name)
        entry = icons[name]
        if entry is None:
            if role == 'qtile' and option is not None: raise IconError(name+': Q values cannot be empty')
            value = '0'
        else:
            if not isinstance(entry, dict): raise IconError(name+': expected an artwork source object')
            kinds = set(entry) & {'stock','resource','gvff','svg','library','rectangles','text','reuse'}
            if len(kinds) != 1: raise IconError(name+': declare exactly one artwork source')
            kind = kinds.pop()
            allowed={kind}|({'width','height'} if kind=='rectangles' else set())
            if set(entry)-allowed:raise IconError(name+': unknown source fields '+str(sorted(set(entry)-allowed)))
            if kind in ('reuse','gvff','svg','library','resource') and not isinstance(entry[kind],str):
                raise IconError(name+': source reference must be a string')
            symbol = prefix+('_action' if namespace == 'actions' else '')+'_semantic_icon_'+str(list(icons).index(name))
            if kind == 'reuse':
                target = entry[kind]
                owner = namespace if target in icons else ('actions' if namespace == 'icons' else 'icons')
                value = source((owner, target))
            elif kind == 'stock':
                rid = int(entry[kind],0) if isinstance(entry[kind],str) else entry[kind]
                if not isinstance(rid,int) or isinstance(rid,bool) or not 0<=rid<=0xffffffff:raise IconError(name+': invalid stock bitmap ID')
                if rid & 0xff000000 != 0xff000000: raise IconError(name+': stock artwork must be a bitmap resource')
                value = hex(rid)+'u'
            elif kind == 'resource':
                if not re.fullmatch(r'[A-Za-z_]\w*',entry[kind]): raise IconError(name+': invalid resource symbol')
                lines.append('extern const struct x70_bitmap_resource '+entry[kind]+';')
                value = 'X70_RESOURCE_ID('+entry[kind]+')'
            elif kind == 'text':
                if role != 'qtile' or option is None: raise IconError(name+': text artwork is for Q option values')
                if not isinstance(entry[kind],str) or not entry[kind].strip(): raise IconError(name+': empty text artwork')
                lines.append('X70_TEXT_RESOURCE('+symbol+')={.magic=X70_TEXT_RESOURCE_MAGIC,.text='+json.dumps(entry[kind],ensure_ascii=False)+',.fit_width=96};')
                value = 'X70_RESOURCE_ID('+symbol+')'
            else:
                if kind in ('gvff', 'svg', 'library'):
                    path = source_path(mod_dir, kind, entry[kind])
                    if not path.is_file(): raise IconError(name+': missing '+kind.upper()+' '+entry[kind])
                    source_bytes = path.read_bytes()
                    from hashlib import sha256
                    input_name = path.relative_to(ROOT).as_posix() if kind == 'library' else entry[kind]
                    inputs[input_name] = sha256(source_bytes).hexdigest()
                    if kind == 'gvff':
                        blob = source_bytes
                        vector = GVFF.parse(blob)
                    else:
                        from tools.gvff_from_svg import SvgError, compile_svg
                        try: vector = compile_svg(source_bytes.decode())
                        except SvgError as error: raise IconError(f'{name}: {entry[kind]}: {error}') from error
                        blob = vector.serialize()
                else:
                    vector = rectangle_vector(entry.get('width',36),entry.get('height',36),entry[kind])
                    blob = vector.serialize()
                width,height = vector.size
                if min(width,height) <= 0 or width > BUDGETS[role][0] or height > BUDGETS[role][1]:
                    raise IconError(f'{name}: {width}x{height} exceeds {role} budget {BUDGETS[role]}')
                lines.append('static const unsigned char '+symbol+'_data[] __attribute__((aligned(4)))={'+','.join(str(b) for b in blob)+'};')
                lines.append('X70_BITMAP_RESOURCE('+symbol+')={X70_BITMAP_RESOURCE_MAGIC,'+str(round(width))+','+str(round(height))+','+symbol+'_data,sizeof '+symbol+'_data};')
                value = 'X70_RESOURCE_ID('+symbol+')'
        resources[identity_key] = value
        active.remove(identity_key)
        return value
    entries = [(namespace, i, name) for namespace, icons in namespaces.items()
               for i, name in enumerate(icons)]
    for namespace, i, name in entries:
        owner_prefix = prefix+('_action' if namespace == 'actions' else '')
        setting,option,role = identity(name)
        if role == 'qbadge' and (namespace != 'actions' or option is not None):
            raise IconError(name+': a Q badge belongs to an action')
        value = source((namespace, name))
        if namespace == 'actions':
            lines.append('extern const struct FM_ActionDecl FM_actionDecl_'+setting+' __attribute__((weak));')
            lines.append('FM_ACTION_ARTWORK('+owner_prefix+'_semantic_binding_'+str(i)+')={&FM_actionDecl_'+setting+','+
                         (json.dumps(option,ensure_ascii=False) if option is not None else '0')+','+
                         {'menu': 'FM_ARTWORK_MENU', 'qtile': 'FM_ARTWORK_Q', 'qbadge': 'FM_ARTWORK_Q_BADGE'}[role]+','+value+'};')
            continue
        # Weak: a selection's options can compile a mod's row out; its artwork
        # then names item 0, which matches no row (mod_menu_artwork skips it).
        lines.append('extern const struct x70_menu_item '+setting+' __attribute__((weak));')
        caption='0'
        if option is None and value!='0':
            label=prefix+'_semantic_caption_'+str(i)
            style='.row_label=X70_TEXT_ROW_LIST' if role=='menu' else '.indent=49,.fit_width=600'
            lines.append('static const struct x70_menu_artwork_caption '+label+'={'+
                         '{.magic=X70_TEXT_RESOURCE_MAGIC,.text_fn=x70_menu_artwork_caption_text,.icon='+value+','+style+'},&'+setting+'};')
            caption='X70_RESOURCE_ID('+label+'.resource)'
        lines.append('X70_MENU_ARTWORK('+prefix+'_semantic_binding_'+str(i)+')={&'+setting+','+
                     (json.dumps(option,ensure_ascii=False) if option is not None else '0')+','+
                     ('X70_MENU_ICON' if role=='menu' else 'X70_QTILE_ICON')+','+value+','+caption+'};')
    return lines


def linked_artwork(elf_data, artwork, firmware_id):
    """Validate resources and produce alpha masks for a host layout preview.

    Stock vector lookup is selected explicitly by firmware, not guessed for
    other camera generations. This executes no ARM and writes no evidence.
    """
    import io
    from functools import lru_cache
    from elftools.elf.elffile import ELFFile
    from PIL import Image, ImageDraw, ImageFont
    from tools.gvff import GVFF, render
    elf = ELFFile(io.BytesIO(elf_data))
    sections = [(s['sh_addr'],s.data()) for s in elf.iter_sections()
                if s['sh_flags'] & 2 and s['sh_type'] != 'SHT_NOBITS']
    def read(address, size):
        for base,data in sections:
            if base <= address and address+size <= base+len(data): return data[address-base:address-base+size]
        raise IconError(f'artwork resource outside immutable linked data: {address:#x}')
    def text(address):
        data = bytearray()
        for i in range(1024):
            byte = read(address+i,1)[0]
            if not byte:return data.decode('utf-8')
            data.append(byte)
        raise IconError('unterminated artwork text')
    def stock_vector(rid):
        reference_reader, reference_entries = _stock_catalog('x70-110')
        if rid not in reference_entries or reference_entries[rid].kind != 1:
            raise IconError(f'not a stock vector artwork resource: {rid:#x}')
        reference = reference_entries[rid]
        if firmware_id == 'x70-110':
            entry, reader = reference, reference_reader
        else:
            reader, entries = _stock_catalog(firmware_id)
            entry = entries.get(rid)
            if entry is None or entry.kind != 1 or entry.diagnostic:
                raise IconError(f'no stock artwork catalog implementation for {firmware_id}')
            vector = GVFF.parse(entry.read(reader))
            if ((entry.width, entry.height) != (reference.width, reference.height)
                    or vector.serialize() != GVFF.parse(reference.read(reference_reader)).serialize()):
                raise IconError(f'stock artwork {rid:#x} differs on {firmware_id}')
        return entry.width, entry.height, GVFF.parse(entry.read(reader))
    @lru_cache(None)
    def decode(rid):
        if rid & 0xff000000 == 0xff000000:
            width,height,vector=stock_vector(rid)
        else:
            magic=struct.unpack('<I',read(rid,4))[0]
            if magic==0x58545852:
                pointer=struct.unpack('<I',read(rid+4,4))[0]
                if not pointer:raise IconError('semantic text artwork must be immutable; use qtile_value for dynamic text')
                caption=text(pointer)
                font=ImageFont.load_default(size=28)
                canvas=Image.new('RGBA',(max(1,round(font.getlength(caption)))+2,40))
                ImageDraw.Draw(canvas).text((0,0),caption,font=font,fill='white')
                # Firmware's text resource applies its own native font fit.
                canvas.thumbnail(BUDGETS['qtile'])
                return canvas,None
            if magic!=0x58424d52:raise IconError(f'unknown artwork resource magic {magic:#x}')
            width,height,pointer,size=struct.unpack('<HHII',read(rid+4,12))
            vector=GVFF.parse(read(pointer,size))
        if not width or not height:raise IconError('empty vector artwork viewport')
        # A padded render catches paths clipped by the declared vector bounds.
        padded=GVFF.parse(vector.serialize());header=bytearray(padded.header)
        x0,y0,x1,y1=vector.bounds
        margin=4
        struct.pack_into('<4f',header,40,min(x0,x1)-margin,max(y0,y1)+margin,
                         max(x0,x1)+margin,min(y0,y1)-margin)
        padded.header=bytes(header)
        mask=render(padded).getchannel('A');box=mask.getbbox()
        if box is None:raise IconError('artwork has no visible ink')
        vw,vh=vector.size
        if box[0]<margin or box[1]<margin or box[2]>margin+vw or box[3]>margin+vh:
            raise IconError('artwork ink extends outside its vector bounds')
        return render(vector,size=(width,height)),(width,height)
    metrics, masks = [], []
    for asset in artwork['assets']:
        if not asset['resource']:continue
        name=asset['item']+('.'+asset['option'] if asset['option'] is not None else '')+'.'+asset['role']+'.icon'
        try:
            image,dimensions=decode(asset['resource'])
            budget=BUDGETS[asset['role']]
            if dimensions is None and not (asset['role']=='qtile' and asset['option'] is not None):
                raise IconError('text artwork is only valid for Q option values')
            if dimensions and (dimensions[0]>budget[0] or dimensions[1]>budget[1]) and asset['role']!='menu':
                raise IconError(f'{dimensions} exceeds {asset["role"]} budget {budget}')
            if asset['role']=='menu':
                image=image.copy();image.thumbnail(budget) # The native row path also fits stock bitmaps.
            if image.getchannel('A').getbbox() is None:raise IconError('empty artwork')
        except (ValueError,RuntimeError) as error:raise IconError(name+': '+str(error)) from error
        metrics.append(dict(name=name,width=image.width,height=image.height,ink_bounds=image.getchannel('A').getbbox(),budget=budget))
        masks.append((name,image))
    return metrics,masks


def preview(masks, output):
    """Illustrative normal/selected/disabled sheet; never an LCD screenshot."""
    from PIL import Image, ImageDraw, ImageFont
    width=1000;row_height=76
    canvas=Image.new('RGB',(width,62+row_height*len(masks)),(35,35,35))
    draw=ImageDraw.Draw(canvas);font=ImageFont.load_default(size=13)
    draw.text((12,8),'HOST ARTWORK PREVIEW | native layout/font and camera qualification are separate',font=font,fill='white')
    for column,label in enumerate(('NORMAL','SELECTED','DISABLED')):draw.text((440+column*180,34),label,font=font,fill='white')
    for row,(name,source) in enumerate(masks):
        y=62+row*row_height;draw.text((8,y+24),name,font=font,fill='white')
        alpha=source.getchannel('A')
        for column,(background,foreground) in enumerate(((32,225),(240,0),(32,95))):
            x=440+column*180;draw.rectangle((x,y+4,x+164,y+68),fill=(background,)*3,outline=(90,)*3)
            colored=Image.new('RGB',source.size,(foreground,)*3)
            canvas.paste(colored,(x+(164-source.width)//2,y+4+(64-source.height)//2),alpha)
    canvas.save(output)
