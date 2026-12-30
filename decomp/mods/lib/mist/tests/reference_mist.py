#!/usr/bin/env python3
"""MIST three-plane research model (v2); --model v1 preserves previous look."""
import argparse,json
from pathlib import Path
import numpy as np
from PIL import Image,ImageDraw
import mist_v1 as v1
from mist_v1 import ROOT,LUMA,load,linear,srgb,picture,resize,blur
GRADES=['1/8','1/4','1/2','1']

def row_for(cfg,typ,grade):
    if cfg.get('model')=='v1': return v1.row_for(cfg['v1'],typ,grade)
    return dict(cfg['types'][typ.upper()][grade],eta=.85 if typ.upper()=='BLACK' else 1.)

def max_neighborhood(a, radius):
    if radius < 1: return a
    for axis in (0,1):
        pads=[(0,0)]*3; pads[axis]=(radius,radius)
        padded=np.pad(a,pads,mode='edge')
        views=[]
        for shift in range(2*radius+1):
            slices=[slice(None)]*3;slices[axis]=slice(shift,shift+a.shape[axis]);views.append(padded[tuple(slices)])
        a=views[0].copy()
        for view in views[1:]: np.maximum(a,view,out=a)
    return a

def smoothstep(x):
    x=np.clip(x,0,1);return x*x*(3-2*x)

def scalar_resize(a,size,method=Image.Resampling.BILINEAR):
    return np.asarray(Image.fromarray(a.astype(np.float32)).resize(size,method))

def source_maps(img,row,return_chroma_mask=False):
    # Fractional occupancy is area-reduced from native clipped pixels, not
    # thresholded after reduction (which would lose subpixel lights).
    y=img@LUMA;h,w=y.shape;pw,ph=(w+15)//16,(h+15)//16
    clipped=(img.min(2)>=.995).astype(np.float32)
    frac=scalar_resize(clipped,(pw,ph),Image.Resampling.BOX)
    radius=max(1,round(row.get('clip_window_radius',.03)*pw))
    local=v1.box(v1.box(frac[...,None],radius,0),radius,1)[...,0]
    gate=1-smoothstep((local-.02)/.13)
    # Reject an entire connected large clipped patch, including its boundary.
    # Otherwise the boundary's low local occupancy still creates a fake sun.
    # Near-clipped regions count too: a broad 250/255 cloud must not evade
    # the area guard merely because its pixels are not exactly 255.
    bright=scalar_resize((y>row.get('knee',.84)).astype(np.float32),(pw,ph),Image.Resampling.BOX)
    mask=bright>1e-4;seen=np.zeros(mask.shape,bool);reject=np.zeros_like(frac)
    for iy,ix in zip(*np.nonzero(mask)):
        if seen[iy,ix]:continue
        stack=[(iy,ix)];seen[iy,ix]=True;component=[];peak=0.;area=0.
        while stack:
            ay,ax=stack.pop();component.append((ay,ax));peak=max(peak,float(local[ay,ax]));area+=float(bright[ay,ax])
            for dy in (-1,0,1):
                for dx in (-1,0,1):
                    by,bx=ay+dy,ax+dx
                    if 0<=by<ph and 0<=bx<pw and mask[by,bx] and not seen[by,bx]:seen[by,bx]=True;stack.append((by,bx))
        if peak>=.15 or area>.005*pw*pw:
            for ay,ax in component:reject[ay,ax]=1
    reject=max_neighborhood(reject[...,None],1)[...,0]
    gate*=1-reject
    # Recolour only accepted truly white-clipped cores and their ring.
    # Near-clipped daylight speculars retain the previous source exactly.
    chroma_mask=max_neighborhood(((frac>0)&(gate>0)).astype(np.float32)[...,None],row.get('chroma_ring_radius',2)+1)[...,0]
    chroma_mask=scalar_resize(chroma_mask,(w,h))
    gate=scalar_resize(gate,(w,h))
    # Ring uses bright, genuinely unclipped native samples. Sky is neutral;
    # sky blue / dark hardware are excluded from the warm lamp's ring.
    # Preserve the baseline ring estimate outside white-clipped recovery.
    maxc=img.max(2);chroma=(maxc-img.min(2))/np.maximum(maxc,1e-6)
    base_valid=((y>.4)&(maxc<.95)).astype(np.float32)*y**2
    rout=max(1,row.get('chroma_ring_radius',2))
    def ring(a):
        return v1.box(v1.box(a,rout,0),rout,1)*(2*rout+1)**2-a
    def estimate(valid):
        weighted=np.stack([scalar_resize(img[...,k]*valid,(pw,ph),Image.Resampling.BOX) for k in range(3)],-1)
        count=scalar_resize(valid,(pw,ph),Image.Resampling.BOX)
        sums=ring(weighted);counts=ring(count[...,None])[...,0]
        color=sums/np.maximum(counts[...,None],1e-6)
        color/=np.maximum((color@LUMA)[...,None],1e-6)
        color[counts<1e-5]=1
        color=resize(color,(w,h));color/=np.maximum((color@LUMA)[...,None],1e-6)
        return color
    color=estimate(base_valid)
    power=row.get('ring_chroma_power',0.)
    if power and np.any(chroma_mask):
        enhanced=estimate(base_valid*chroma**power)
        color+=chroma_mask[...,None]*(enhanced-color)
    if return_chroma_mask:return gate,color,chroma_mask
    return gate,color

def scatter_source(img,row):
    y=img@LUMA;knee=row.get('knee',.84);gain=row.get('shoulder_gain',row.get('core_gain',16.))
    q=smoothstep((y-knee)/max(1-knee,1e-6))
    multiplier=1/np.maximum(1-(1-1/gain)*q,1/gain)
    gate,color,chroma_mask=source_maps(img,row,return_chroma_mask=True)
    # Dilation acts on scalar radiance, then recovered ring chroma colors it.
    # Never channelwise-dilate RGB, which bleaches warm rings back to white.
    cap=max(row.get('core_gain',16.)-1,1e-6)
    energy=(cap*np.tanh((multiplier-1)*gate/cap)*y)[...,None]
    radius=max(1,round(row.get('core_radius_1280',3)*img.shape[1]/1280))
    energy=max_neighborhood(energy,radius)
    if row.get('full_ring_source',False):
        # When extended, color the source core itself with ring chroma too.
        # I stays unchanged in the direct-image path. Fade only at zero energy.
        active=np.clip(energy/np.maximum(y[...,None],1e-6),0,1)*chroma_mask[...,None]
        return img+active*(y[...,None]*color-img)+energy*color
    return img+energy*color

def fields(img,row,cfg):
    source=scatter_source(img,row);h,w=img.shape[:2]
    return [resize(blur(resize(source,(max(1,(w+d-1)//d),max(1,(h+d-1)//d))),sig*w/d,3),(w,h)) for d,sig in zip([8,16,32],row['sigmas'])]

def combine(img,row,gs,additive=False):
    weights=np.array(row['weights']); d=1-weights.sum()/row['eta']
    out=(1 if additive else d)*img+sum(w*g for w,g in zip(weights,gs))
    # Retain the unscattered base below the extension knee. This explicit
    # correction replaces the old absorption darkening of midtones/sky.
    y=img@LUMA; oy=out@LUMA
    u=np.clip((y-row.get('knee',.8))/.08,0,1); retention=1-u*u*(3-2*u)
    out += img*(np.maximum(y-oy,0)/np.maximum(y,1e-6)*retention)[...,None]
    shadow=1-smoothstep((y-.08)/.22)
    out += shadow[...,None]*(row.get('veil',0)*np.mean(img,axis=(0,1)) + row.get('lift',0))
    out=np.clip(out*np.array(row['gain']),0,1)
    gamma=srgb(out); y=gamma@LUMA
    gamma=np.clip(y[...,None]+row['saturation']*(gamma-y[...,None]),0,1)
    return linear(gamma).astype(np.float32)

def render(img,row,cfg,additive=False):
    if cfg.get('model')=='v1': return v1.render(img,row,cfg['v1'],additive)
    return combine(img,row,fields(img,row,cfg),additive)

def checks(img,out,row):
    y=img@LUMA; delivered=linear(np.asarray(picture(srgb(out)),dtype=np.float32)/255);oy=delivered@LUMA
    below=y<row.get('knee',.8)
    change=float((oy[below].mean()/max(float(y[below].mean()),1e-9)-1)*100)
    return {'below_knee_change_pct':change,'passed':change>=-.5}

def steps(img,cfg,typ):
    prev=img; values=[]
    for grade in GRADES:
        out=render(img,row_for(cfg,typ,grade),cfg)
        values.append(float(np.mean(np.abs(out@LUMA-prev@LUMA))))
        prev=out
    return values

def sheet(img,cfg,output):
    width=800; h=round(img.shape[0]*width/img.shape[1]); preview=resize(img,(width,h)); y=preview@LUMA
    delta=y[:-12]-y[12:]; delta[:max(1,h//8)]=-1; delta[3*h//4:]=-1;delta[:,:80]=-1;delta[:,-80:]=-1
    cy,cx=np.unravel_index(np.argmax(delta),delta.shape);cy+=6
    ch=min(160,h);left=int(np.clip(cx-200,0,400));top=int(np.clip(cy-ch//2,0,h-ch))
    panels=[];reports={}
    for typ in cfg['types']:
        can=Image.new('RGB',(4000,h+2*ch+70),'#252525');draw=ImageDraw.Draw(can);prev=img;vals=[];grade_checks={}
        for j,grade in enumerate(['OFF']+GRADES):
            a=img if grade=='OFF' else render(img,row_for(cfg,typ,grade),cfg)
            if grade!='OFF':
                vals.append(float(np.mean(np.abs(a@LUMA-prev@LUMA))))
                if cfg.get('model')!='v1':
                    check=checks(img,a,row_for(cfg,typ,grade));grade_checks[grade]=check; print(typ,grade,json.dumps(check))
                    if not check['passed']: raise RuntimeError('Below-knee check failed')
            prev=a
            can.paste(picture(srgb(resize(a,(800,h)))),(800*j,30))
            ih,iw=img.shape[:2];crop=a[round(top*ih/h):round((top+ch)*ih/h),round(left*iw/800):round((left+400)*iw/800)]
            can.paste(picture(srgb(resize(crop,(800,2*ch)))),(800*j,h+65))
            draw.text((800*j+8,8),f'{typ} {grade} ({cfg.get("model","v2")})',fill='white')
            draw.text((800*j+8,h+40),'Backlit edge - 2x preview magnification',fill='white')
        reports[typ]={'mean_abs_delta_linear_Y':vals,'step_ratio':max(vals)/min(vals),'below_knee':grade_checks}
        print(typ,json.dumps(reports[typ]))
        p=Path(output);can.save(p.with_name(p.stem+'-'+typ.lower()+p.suffix),quality=95);panels.append(can)
    can=Image.new('RGB',(4000,sum(p.height for p in panels)));offset=0
    for panel in panels:can.paste(panel,(0,offset));offset+=panel.height
    can.save(output,quality=95);Path(output).with_suffix('.checks.json').write_text(json.dumps(reports,indent=2)+'\n')

def minimize(fun,x,step=.12,iterations=150):
    pts=[np.array(x)]+[np.array(x)+np.eye(len(x))[i]*step for i in range(len(x))];vals=[fun(p) for p in pts]
    for _ in range(iterations):
        order=np.argsort(vals);pts=[pts[i] for i in order];vals=[vals[i] for i in order];c=np.mean(pts[:-1],0)
        r=2*c-pts[-1];v=fun(r)
        if v<vals[0]:
            e=c+2*(r-c);ev=fun(e)
            if ev<v:r,v=e,ev
        elif v>=vals[-2]:
            r=c+.5*(pts[-1]-c);v=fun(r)
            if v>=vals[-1]:
                pts=[pts[0]]+[(p+pts[0])/2 for p in pts[1:]];vals=[fun(p) for p in pts];continue
        pts[-1]=r;vals[-1]=v
    i=np.argmin(vals);return pts[i],vals[i]

def fit(img,target,row,cfg,feature=None,iterations=150):
    if cfg.get('model')=='v1':return v1.fit(img,target,row,cfg['v1'],iterations)
    # Shape only: bounded weights/sigmas, fixed source extension and saturation.
    if feature is None: feature=lambda a:a
    ref=feature(target)
    def decode(x):
        x=np.clip(x,-1,1);r=row.copy();r['weights']=(np.array(row['weights'])*(1+.5*x[:3])).tolist();r['sigmas']=(np.array(row['sigmas'])*(1+.4*x[3:])).tolist();return r
    scale=max(float(np.mean(ref**2)),1e-5)
    def loss(x):
        diff=feature(render(img,decode(x),cfg))-ref
        return float(np.mean(diff**2)/scale)+.002*float(np.mean(np.clip(x,-1,1)**2))+float(np.sum(np.maximum(np.abs(x)-1,0)**2))
    x,l=minimize(loss,np.zeros(6),iterations=iterations);return decode(x),l

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--params',default=str(ROOT/'params.json'));p.add_argument('--model',choices=['v1','v2'],default='v2')
    sub=p.add_subparsers(dest='cmd',required=True)
    sub.add_parser('cost')
    for cmd in ['render','sheet','compare']:
        q=sub.add_parser(cmd);q.add_argument('input');q.add_argument('--model',choices=['v1','v2'],default=argparse.SUPPRESS);q.add_argument('--type',type=str.upper,choices=['BLACK','WHITE','WARM'],default='BLACK');q.add_argument('--grade',choices=GRADES,default='1/4')
        if cmd=='compare':q.add_argument('reference');q.add_argument('--fit',action='store_true');q.add_argument('--fit-width',type=int,default=256)
        else:q.add_argument('-o',required=True)
        if cmd=='render':q.add_argument('--additive',action='store_true')
    args=p.parse_args();cfg=json.loads(Path(args.params).read_text());cfg['model']=args.model
    if args.cmd=='cost':print(json.dumps({'planes':[8,16,32],'blur_ops_per_output_pixel':360*(1/64+1/256+1/1024)/2,'approx_total_ops_per_pixel':280,'notes':'3-pass fractional box approximation, RGB; ~246 full-res ops incl ring chroma/gate upsampling, max-neighborhood, base retention, source extension and colour; source ring/occupancy/labels at 1/16; nonlinearities use LUTs; excludes LUTs/JPEG/memory.'},indent=2));return
    img=linear(load(args.input,args.fit_width if args.cmd=='compare' else None));row=row_for(cfg,args.type,args.grade)
    if args.cmd=='sheet':sheet(img,cfg,args.o)
    elif args.cmd=='render':picture(srgb(render(img,row,cfg,args.additive))).save(args.o,quality=95)
    else:
        target=linear(load(args.reference,args.fit_width))
        if img.shape!=target.shape:p.error('Pair dimensions must match; crop and register split frames first')
        target,gain=normalize_pair(img,target)
        if args.fit:row,loss=fit(img,target,row,cfg)
        else:loss=float(np.mean((render(img,row,cfg)-target)**2))
        print(json.dumps({'effective_row':row,'normalized_loss':loss,'reference_RGB_gain':gain.tolist()},indent=2))

def normalize_pair(img,target):
    # Robust channel quantiles absorb global exposure and WB, not spatial PSF.
    a=np.quantile(img,[.3,.5,.7],axis=(0,1));b=np.quantile(target,[.3,.5,.7],axis=(0,1))
    gain=np.clip(np.median((a+.002)/(b+.002),axis=0),.4,2.5)
    return np.clip(target*gain,0,1).astype(np.float32),gain
if __name__=='__main__':main()
