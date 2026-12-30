"""Frame/receipt oracles only; importing this module never loads an emulator."""
import json
from collections import Counter
from io import BytesIO
from pathlib import Path
from PIL import ImageChops
from decomp.mods.lib.menu.tests.conformance.checks import image,masked,row_compare,band_rows

CASES=('confirm',)


def write(path,value):
    path.parent.mkdir(parents=True,exist_ok=True)
    path.write_text(json.dumps(value,indent=2,default=str)+'\n')


def pixel_compare(stock,mod,out,*,crop=None,mod_crop=None,masks=()):
    """Exact RGB difference, counted by Pillow instead of a Python pixel loop."""
    a,b=image(stock),image(mod)
    if a.size!=b.size:return {'passed':False,'error':'LCD size differs'}
    a,b=masked(a,masks),masked(b,masks)
    if crop:a,b=a.crop(crop),b.crop(mod_crop or crop)
    diff=ImageChops.difference(a,b)
    red,green,blue=diff.split()
    nonzero=ImageChops.lighter(ImageChops.lighter(red,green),blue)
    changed=a.width*a.height-nonzero.histogram()[0]
    a.save(out/'stock-compared.png',compress_level=1)
    b.save(out/'mod-compared.png',compress_level=1)
    diff.point(lambda x:min(255,x*4)).save(out/'diff.png',compress_level=1)
    return dict(passed=changed==0,changed_pixels=changed,total_pixels=a.width*a.height,
                crop=crop,mod_crop=mod_crop or crop,masks=list(masks),
                text_policy='Only declared different strings masked; matching text retained')


def dialog_category_palette(stock,mod,parent):
    """Keep glyph coverage exact while checking each menu category's stock accent.

    Native CANCEL edges blend the selected accent against its neutral plate
    with an 8-bit alpha. Canonicalize only those proven blend colors; retain
    every neutral glyph pixel and the exact blend intensity/position.
    """
    a,b=image(stock),image(mod);control=image(parent);box=(158,288,608,336)
    stock_bg=a.getpixel((180,309));expected_bg=control.getpixel((104,120))
    # Native themed button corners can expose the same charcoal CARD as
    # the blank last stock C1 row. Its (28,28,30) is not an accent blend.
    # Preserve it only at exact shared pixels; one-sided changes still fail.
    surface=control.getpixel((300,380))
    shared_surface=set()
    if max(surface)<=96 and max(surface)-min(surface)<=2:
        shared_surface={(x,y) for y in range(box[1],box[3]) for x in range(box[0],box[2])
                        if a.getpixel((x,y))==b.getpixel((x,y))==surface}
    neutral_counts=Counter(rgb for rgb in a.crop(box).get_flattened_data()
                           if min(rgb)==max(rgb) and 0<rgb[0]<255)
    neutral=neutral_counts.most_common(1)[0][0] if neutral_counts else None
    valid=bool(neutral and b.getpixel((180,309))==expected_bg)
    details=dict(stock_background=stock_bg,expected_mod_background=expected_bg,
                 actual_mod_background=b.getpixel((180,309)),neutral=neutral,rect=box,
                 stock_surface=surface,shared_surface_pixels=len(shared_surface),
                 limits='SETUP versus shooting category; exact neutral glyphs and 8-bit accent blend coverage retained')
    if not neutral:return stock,mod,dict(details,passed=False)
    for im,bg in ((a,stock_bg),(b,expected_bg)):
        palette={tuple((n*(255-alpha)+c*alpha+127)//255 for n,c in zip(neutral,bg)) for alpha in range(256)}
        pixels=im.load()
        for y in range(box[1],box[3]):
            for x in range(box[0],box[2]):
                color=pixels[x,y]
                if (x,y) in shared_surface:continue
                if min(color)!=max(color):
                    valid &= color in palette
                    pixels[x,y]=(max(color),)*3
    streams=[]
    for im in (a,b):
        stream=BytesIO();im.save(stream,format='PNG',compress_level=1);streams.append(stream.getvalue())
    return *streams,dict(details,passed=bool(valid))


def scope_signature(capture):
    return sorted({(int(draw['pc'],16)&~0x40000000,int(draw['resource'],16)&0xffffff,
                    draw['menu_theme_depth'],draw['menu_theme_scope_seen'],draw['menu_theme_tree_depth'])
                   for draw in capture.get('theme_dialog_draws',[])})


def close_slide_comparison(a,b):
    moving=[[(i,s) for i,s in enumerate(samples) if s['animation'] or any(s['origin'])] for samples in (a,b)]
    quiet=bool(a and b and not moving[0] and not moving[1])
    return {'passed':bool(a and b) and
            (quiet or (bool(moving[0] and moving[1]) and abs(moving[0][-1][0]-moving[1][-1][0])<=1)) and
            a[-1]['origin']==b[-1]['origin'] and not a[-1]['animation'] and not b[-1]['animation'],
            'stock_samples':a,'mod_samples':b,'resolution_instructions':50_000,
            'mode':'both close without callback animation' if quiet else 'callback animation observed',
            'limits':'Quiet closes require matching origins and already accepted strict scene/copy/frame receipts; one-sided motion fails'}


def compare(stock,mod,out,*,cases=CASES,theme=None):
    out.mkdir(parents=True,exist_ok=True);results={}
    # Matching CUSTOM 1 / SAVE CURRENT SETTINGS / ISO / AUTO3 text stays
    # visible. Only differing icon glyphs and the four differing row strings
    # are masked, never their backgrounds, bands or separators.
    card_masks=[(112,104,164,138),(112,152,164,186)]+[(110,y,670,y+36) for y in (200,248,296,344)]
    for name,crop,masks,indices in (
        ('card-first',(70,16,690,432),card_masks,(0,0)),
        ('card-iso',(70,16,690,432),card_masks,(1,1)),
        # ISO popup has a different catalog length. Compare the uncovered
        # matching parent text/palette/clip here; row dumps retain both
        # complete catalogs for the popup geometry/cursor invariants.
        # Stock ISO's lower selected triangle has antialiased pixels at
        # x248..252, outside the nominal x253 popup edge. Keep parent ink
        # through x247; the separate ISO-row crop retains x248..252 there.
        ('card-popup',(80,76,248,404),card_masks,(1,1)),
        ('popup-applied',(70,16,690,432),card_masks+[(525,151,670,186)],(1,1)),
        ('sound-setup-entry',(0,0,720,480),(),None),
        ('sound-setup-scroll',(0,0,720,480),(),None),
        ('sound-setup-wrap',(0,0,720,480),(),None),
        ('sound-setup-popup',(0,0,720,480),(),None),
        ('sound-setup-popup-next',(0,0,720,480),(),None),
        ('sound-setup-return',(0,0,720,480),(),None),
        ('button-dial-entry',(0,0,720,480),(),None),
        ('button-dial-scroll',(0,0,720,480),(),None),
        ('button-dial-wrap',(0,0,720,480),(),None),
        ('button-dial-popup',(0,0,720,480),(),None),
        ('button-dial-popup-next',(0,0,720,480),(),None),
        ('button-dial-return',(0,0,720,480),(),None),
        ('movie-setup-entry',(0,0,720,480),(),None),
        ('movie-setup-scroll',(0,0,720,480),(),None),
        ('movie-setup-wrap',(0,0,720,480),(),None),
        ('movie-setup-popup',(0,0,720,480),(),None),
        ('movie-setup-popup-next',(0,0,720,480),(),None),
        ('movie-setup-return',(0,0,720,480),(),None),
        ('theme-row',(0,0,720,480),(),None),
        ('theme-popup',(280,48,707,432),(),None),
        # Recipes names the selected recipe in the native title bar. Only
        # that differing caption and BASE/C1 tile text are substitutions;
        # title borders, tile bands, arrows and all other values stay exact.
        ('q',(0,0,720,480),[(24,8,524,40),(40,73,135,124)],None),
        ('fn',(0,0,720,480),[(224,224,518,258)],None),
        ('confirm',(0,0,720,480),[(88,32,680,62),
             (88,80,680,116),(88,128,680,164)] if 'confirm' in cases else (),None),
        ('reset-confirm',(0,0,720,480),(),None)):
        if name not in stock or name not in mod:
            # Short probes do not turn unrelated, unrequested captures into
            # failed comparisons. A one-sided capture remains a defect.
            if name not in stock and name not in mod:continue
            results[name]={'passed':False,'status':'failed','reason':'capture missing after an earlier per-key failure'};continue
        directory=out/name;directory.mkdir(exist_ok=True)
        a,b=stock[name],mod[name]
        if name=='reset-confirm' and 'confirm' in stock:
            # A fixed native RESET reference reached from REC through SETUP.
            # Prefix-route scope drift is checked separately below, not used
            # as an API/dialog palette oracle.
            a=stock['confirm']
        mod_crop=None
        if name=='theme-row':
            ay=72+(a['rows']['filtered']%7)*48;by=72+(b['rows']['filtered']%7)*48
            # Normalize the menu row, excluding fixed sidebar tabs whose
            # screen y does not follow the row's different logical index.
            crop=(88,ay,720,ay+48);mod_crop=(88,by,720,by+48)
        apng,bpng=Path(a['png']).read_bytes(),Path(b['png']).read_bytes();palette=None
        if theme=='cupertino' and name=='confirm' and a['ui']['ui_mode']==5 and b['ui']['ui_mode']==3 and 'card-first' in stock:
            apng,bpng,palette=dialog_category_palette(apng,bpng,Path(stock['card-first']['png']).read_bytes())
        results[name]=pixel_compare(apng,bpng,directory,
                                   crop=crop,mod_crop=mod_crop,masks=masks)
        if palette:
            results[name]['category_palette']=palette
            results[name]['category_palette']['stock_parent']=stock['card-first']['png']
            results[name]['passed'] &= palette['passed']
        if name=='reset-confirm':results[name]['reference_route']='stock/confirm: three BACKs to REC, then SETUP RESET'
        results[name]['ui']={'stock':a['ui'],'mod':b['ui']}
        if name=='q':results[name]['string_substitutions']=[
            {'stock':'SELECT CUSTOM SETTING','mod':'Kodachrome 64','mask':[24,8,524,40],
             'limits':'Declared recipe caption replaces the stock custom-setting caption and its prefix glyph'},
            {'stock':'BASE','mod':'C1','mask':[40,73,135,124]}]
        if name=='fn':results[name]['string_substitutions']=[{'stock':'CUSTOM 1','mod':'Kodachrome 64','mask':[224,224,518,258]}]
        if name=='theme-popup':results[name]['limits']='Popup through x706; parent band beyond its right edge follows different SETUP row indices'
        results[name]['capture_cases']=[a.get('capture_case'),b.get('capture_case')]
        # Compare stable semantic UI fields, not unrelated queue token values.
        fields=('current_page','page_kind','ui_mode')
        results[name]['ui_differences']={f:[a['ui'][f],b['ui'][f]] for f in fields if a['ui'][f]!=b['ui'][f]}
        if indices:results[name]['records']=row_compare(a['rows'],b['rows'],stock_index=indices[0],mod_index=indices[1])
        same_stock_subtree=name.startswith(('sound-setup-','button-dial-','movie-setup-','theme-'))
        # C1 and API cards/dialogs deliberately use different native
        # templates/modes. Their already-checked semantic screen roles and
        # pixels are comparable; numeric template identifiers are receipts.
        results[name]['ui_policy']='exact stock subtree' if same_stock_subtree else 'declared semantic role; native identifiers retained'
        if same_stock_subtree:results[name]['passed'] &= not results[name]['ui_differences']
        if indices: results[name]['passed'] &= results[name]['records']['passed']
        if name.startswith(('sound-setup-','button-dial-','movie-setup-')):
            # No resource/setting substitutions for this untouched stock
            # subtree. Parent history/counts may include added SETUP rows.
            row_fields=('pointer','node','children','records','cursor','filtered','top','visible','statuses')
            differences={f:[a['rows'][f],b['rows'][f]] for f in row_fields if a['rows'][f]!=b['rows'][f]}
            results[name]['records']={'passed':not differences,'substitutions':[],
                                     'differences':differences}
            results[name]['passed'] &= not differences
    if all(name in stock for name in ('confirm','reset-confirm')):
        a,b=stock['confirm'],stock['reset-confirm'];sa,sb=scope_signature(a),scope_signature(b)
        if sa and sb:
            directory=out/'reset-scope-history';directory.mkdir(exist_ok=True)
            results['reset-scope-history']=pixel_compare(Path(a['png']).read_bytes(),Path(b['png']).read_bytes(),directory)
            results['reset-scope-history'].update(stock_scopes=sa,prefix_scopes=sb,
                limits='Pure-stock identical RESET dialog via two routes; no text or palette masks')
            results['reset-scope-history']['passed'] &= sa==sb
    # Palette behind popup: compare its uncovered ISO glyph and band, not
    # the strings INSIDE a popup. ISO row occupies y144..192 on a C1 card.
    if 'card-popup' in stock and 'card-popup' in mod:
        directory=out/'selected-row-popup-text';directory.mkdir(exist_ok=True)
        results['selected-row-popup-text']=pixel_compare(
            Path(stock['card-popup']['png']).read_bytes(),Path(mod['card-popup']['png']).read_bytes(),directory,
            crop=(165,144,253,192))
        directory=out/'selected-row-behind-popup';directory.mkdir(exist_ok=True)
        a=Path(stock['card-popup']['png']).read_bytes();b=Path(mod['card-popup']['png']).read_bytes()
        background=pixel_compare(a,b,directory,crop=(100,144,112,192))
        clip=directory/'clip';clip.mkdir(exist_ok=True)
        # Beyond x=253 the popup's own arrow follows its different catalog
        # selection; it is not the clipped parent row being controlled here.
        boundary=pixel_compare(a,b,clip,crop=(240,144,253,192))
        foreground=[set(image(png).crop((165,144,240,192)).get_flattened_data()) for png in (a,b)]
        results['selected-row-behind-popup']={'passed':background['passed'] and boundary['passed'] and
            foreground[0]==foreground[1],'background':background,'clip_boundary':boundary,
            'foreground_rgb':[sorted(colors) for colors in foreground],
            'limits':'Exact stock/page color sets, blank band and popup edge; matching ISO glyph pixels are checked separately'}
    if 'card-first' in stock and 'card-first' in mod:
        from PIL import Image,ImageDraw
        a,b=image(Path(stock['card-first']['png']).read_bytes()),image(Path(mod['card-first']['png']).read_bytes())
        # Separate first-entry text gates identify pane translation even
        # when another card row has a different font or catalog string.
        for label,crop in (('first-entry-title',(70,16,690,72)),
                           ('first-entry-value',(525,152,670,186))):
            directory=out/label;directory.mkdir(exist_ok=True)
            results[label]=pixel_compare(Path(stock['card-first']['png']).read_bytes(),
                Path(mod['card-first']['png']).read_bytes(),directory,crop=crop)
            results[label]['limits']='Matching CUSTOM 1 / AUTO3 glyphs retained; position and text pixels compared'
        montage=Image.new('RGB',(1440,510));montage.paste(a,(0,30));montage.paste(b,(720,30))
        draw=ImageDraw.Draw(montage)
        draw.text((8,8),'STOCK C1: first entry',fill='white');draw.text((728,8),'MOD CARD: first entry',fill='white')
        montage.save(out/'stock-vs-page-top-row.png')
        runs=[band_rows(Path(c['card-first']['png']).read_bytes(),164) for c in (stock,mod)]
        top=[[r for r in branch if abs(r[0]+r[1]-240)<=1] for branch in runs]
        results['top-row-position']={'passed':bool(top[0] and top[1]) and top[0]==top[1],
             'stock_bands':runs[0],'mod_bands':runs[1],'expected_top':96,'expected_center':120,
             'image':str(out/'stock-vs-page-top-row.png')}
    if 'popup-close' in stock and 'popup-close' in mod:
        a,b=stock['popup-close'].get('slide_samples',[]),mod['popup-close'].get('slide_samples',[])
        results['popup-close-slide']=close_slide_comparison(a,b)
    if 'long-text' in stock and 'long-text' in mod:
        # Beyond the card's right edge, a long name must leave exactly the
        # stock background. Selected row origins differ and are normalized
        # explicitly; text inside the card is not masked for this check.
        from PIL import ImageChops
        a,b=image(Path(stock['long-text']['png']).read_bytes()),image(Path(mod['long-text']['png']).read_bytes())
        ay=96+(stock['long-text']['rows']['filtered']%6)*48
        by=96+(mod['long-text']['rows']['filtered']%6)*48
        diff=ImageChops.difference(a.crop((700,ay,720,ay+48)),b.crop((700,by,720,by+48)))
        diff.save(out/'long-text-clip-diff.png')
        results['long-text-clip']={'passed':diff.getbbox() is None,'stock_rect':[700,ay,720,ay+48],
               'mod_rect':[700,by,720,by+48],'diff':str(out/'long-text-clip-diff.png')}
    write(out/'comparisons.json',results)
    return results


def merge_case_captures(target,case,captures):
    """Keep the two RESET routes and the fixture dialog distinct, including old receipts."""
    for name,capture in captures.items():
        label='reset-confirm' if case=='reset' and name=='confirm' else name
        if label in ('confirm','reset-confirm') and label in target:
            raise ValueError('Dialog capture collision: '+label)
        target[label]=dict(capture,capture_case=case,capture_label=name)


def dialog_scope_routes(captures):
    return {label:{'capture_case':captures[label].get('capture_case'),
                   'png':captures[label]['png'],'draws':captures[label].get('theme_dialog_draws',[])}
            for label in ('confirm','reset-confirm') if label in captures}
