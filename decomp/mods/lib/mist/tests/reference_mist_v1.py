#!/usr/bin/env python3
"""Linear-light, separable-box mist prototype; numpy + Pillow only."""
import argparse
import json
from pathlib import Path
import numpy as np
from PIL import Image, ImageDraw, ImageOps
ROOT = Path(__file__).resolve().parent
LUMA = np.array([.2126, .7152, .0722], dtype=np.float32)

def load(path, width=None):
    with Image.open(path) as im:
        im = ImageOps.exif_transpose(im).convert('RGB')
        if width and im.width > width:
            im = im.resize((width, round(im.height * width / im.width)), Image.Resampling.LANCZOS)
        return np.asarray(im, dtype=np.float32) / 255

def linear(a):
    return np.where(a <= .04045, a / 12.92, ((a + .055) / 1.055) ** 2.4)

def srgb(a):
    a = np.clip(a, 0, 1)
    return np.where(a <= .0031308, 12.92 * a, 1.055 * a ** (1 / 2.4) - .055)

def picture(a):
    return Image.fromarray(np.uint8(np.clip(a, 0, 1) * 255 + .5))

def resize(a, size):
    # Preserve float linear data, independently by channel.
    return np.stack([np.asarray(Image.fromarray(a[..., c]).resize(size, Image.Resampling.BILINEAR)) for c in range(3)], -1)

def box(a, radius, axis):
    if radius == 0:
        return a
    pads = [(0, 0)] * 3
    pads[axis] = (radius, radius)
    p = np.pad(a, pads, mode='edge')
    cs = np.cumsum(p, axis=axis, dtype=np.float64)
    shape = list(cs.shape); shape[axis] = 1
    cs = np.concatenate([np.zeros(shape), cs], axis=axis)
    hi = [slice(None)] * 3; lo = hi.copy()
    hi[axis] = slice(2 * radius + 1, None); lo[axis] = slice(None, -2 * radius - 1)
    return ((cs[tuple(hi)] - cs[tuple(lo)]) / (2 * radius + 1)).astype(np.float32)

def blur(a, sigma, passes):
    # Fractional box radius interpolation avoids stepwise radii during fitting.
    rad = (np.sqrt(1 + 12 * sigma * sigma / passes) - 1) / 2
    low = int(rad); frac = rad - low
    for _ in range(passes):
        for axis in (0, 1):
            a = box(a, low, axis) * (1 - frac) + box(a, low + 1, axis) * frac
    return a

def row_for(cfg, typ, grade):
    row = cfg['types'][typ.upper()].copy(); g = cfg['grades'][grade]
    row['s'] *= g['s']; row['r1'] *= g['radii']; row['r2'] *= g['radii']
    row['black_lift'] *= g['black_lift']
    row['s_veil'] = row.get('s_veil', 0) * g['s']
    return row

def scatter(img, row, cfg):
    y = img @ LUMA
    t = np.clip((y - cfg['threshold'] + cfg['knee'] / 2) / max(cfg['knee'], 1e-6), 0, 1)
    src = img * (t * t * (3 - 2 * t))[..., None]
    h, w = img.shape[:2]; d = cfg['downscale']
    size = (max(1, (w + d - 1) // d), max(1, (h + d - 1) // d))
    source = resize(src, size)
    weights = np.array([row['w1'], row['w2']]); weights /= weights.sum()
    halo = sum(weight * blur(source, row[r] * size[0], cfg['passes']) for weight, r in zip(weights, ('r1', 'r2')))
    halo = resize(halo, (w, h)) * np.array(row['glow_tint'], dtype=np.float32)
    # Correct finite-frame edge padding, resampling and tint energy in linear Y.
    energy = float(np.sum(src @ LUMA, dtype=np.float64))
    halo_energy = float(np.sum(halo @ LUMA, dtype=np.float64))
    if halo_energy > 0:
        halo *= energy / halo_energy
    return src, halo

def render(img, row, cfg, additive=False, diagnostics=False):
    src, halo = scatter(img, row, cfg)
    out = img + row['s'] * (halo if additive else halo - src)
    out += row.get('s_veil', 0) * np.mean(img, axis=(0, 1))
    out = (out - .18) * row['contrast'] + .18 + row['black_lift']
    lum = out @ LUMA
    out = (lum[..., None] + row['saturation'] * (out - lum[..., None])) * row['overall_tint']
    out = np.clip(out, 0, 1).astype(np.float32)
    if not diagnostics:
        return out
    # Test the delivered 8-bit signal as well as the internal scatter stage.
    delivered = linear(np.asarray(picture(srgb(out)), dtype=np.float32) / 255)
    y = img @ LUMA; below = y < cfg['threshold'] - cfg['knee'] / 2
    before = float(y[below].mean()) if below.any() else 0
    after = float((delivered @ LUMA)[below].mean()) if below.any() else 0
    change = 100 * (after - before) / before if before else 0
    source_energy = float(np.sum(src @ LUMA, dtype=np.float64))
    error = 100 * abs(float(np.sum(halo @ LUMA, dtype=np.float64)) - source_energy) / source_energy if source_energy else 0
    return out, {'below_knee_change_pct': change, 'scatter_energy_error_pct': error,
                 'passed': change >= -.5 and error <= 1}

def sheet(img, cfg, output):
    # Render at input resolution; previews and crops use the same rendered pixels.
    width = 800; h = max(1, round(img.shape[0] * width / img.shape[1]))
    preview = resize(img, (width, h)); y = preview @ LUMA
    # Strongest sky-to-dark downward transition, away from frame borders.
    delta = y[:-12] - y[12:]
    delta[:max(1,h//8)] = -1; delta[max(1,3*h//4):] = -1
    delta[:, :80] = -1; delta[:, -80:] = -1
    cy, cx = np.unravel_index(np.argmax(delta), delta.shape); cy += 6
    crop_h = min(160, h); crop_w = 400
    left = int(np.clip(cx-crop_w//2, 0, width-crop_w))
    top = int(np.clip(cy-crop_h//2, 0, h-crop_h))
    reports = {}; panels = []
    for typ in cfg['types']:
        canvas = Image.new('RGB', (width*5, h+2*crop_h+70), '#252525'); draw = ImageDraw.Draw(canvas)
        reports[typ] = {}
        for j, grade in enumerate(['OFF'] + list(cfg['grades'])):
            if grade == 'OFF': a = img
            else:
                a, check = render(img, row_for(cfg, typ, grade), cfg, diagnostics=True)
                reports[typ][grade] = check
                print(f"{typ} {grade}: below-knee {check['below_knee_change_pct']:+.4f}%; scatter energy error {check['scatter_energy_error_pct']:.6f}%; {'PASS' if check['passed'] else 'FAIL'}")
            tile = picture(srgb(resize(a, (width,h))))
            canvas.paste(tile, (width*j,30))
            # Extract from full-resolution render before enlarging to 2x preview scale.
            ih, iw = img.shape[:2]
            crop = a[round(top*ih/h):round((top+crop_h)*ih/h),round(left*iw/width):round((left+crop_w)*iw/width)]
            canvas.paste(picture(srgb(resize(crop,(800,2*crop_h)))), (width*j,h+65))
            draw.text((width*j+8,8), f'{typ} {grade}',fill='white')
            draw.text((width*j+8,h+40), 'Backlit edge - 2x preview magnification',fill='white')
        panels.append(canvas)
        path = Path(output); canvas.save(path.with_name(path.stem+'-'+typ.lower()+path.suffix),quality=95)
    combined = Image.new('RGB',(4000,sum(p.height for p in panels)))
    offset=0
    for panel in panels: combined.paste(panel,(0,offset)); offset+=panel.height
    combined.save(output,quality=95)
    Path(output).with_suffix('.checks.json').write_text(json.dumps(reports,indent=2)+'\n')
    if not all(c['passed'] for grades in reports.values() for c in grades.values()):
        raise RuntimeError('Sheet quality checks failed; see checks JSON')


def fit(img, target, row, cfg, iterations=220):
    # Bounded Nelder-Mead in normalized coordinates; r2 always exceeds r1.
    base = row.copy()
    def decode(x):
        x = np.clip(x, 0, 1); r = base.copy()
        r.update(s=float(x[0]*.7), r1=float(.0005+x[1]*.0195), r2=float(.0205+x[2]*.0795), w1=float(.05+x[3]*.9), black_lift=float(x[4]*.03))
        r['w2'] = 1-r['w1']; return r
    x = np.array([row['s']/.7, (row['r1']-.0005)/.0195, (row['r2']-.0205)/.0795, (row['w1']-.05)/.9, row['black_lift']/.03])
    def score(x):
        return float(np.mean((render(img, decode(x), cfg)-target)**2))
    simplex = [x] + [x + np.eye(5)[i]*.08 for i in range(5)]
    vals = [score(x) for x in simplex]
    for _ in range(iterations):
        order = np.argsort(vals); simplex = [simplex[i] for i in order]; vals = [vals[i] for i in order]
        center = np.mean(simplex[:-1], axis=0)
        trial = np.clip(2*center-simplex[-1],0,1); v = score(trial)
        if v < vals[0]:
            ex = np.clip(center+2*(trial-center),0,1); ev = score(ex)
            trial, v = (ex,ev) if ev < v else (trial,v)
        elif v >= vals[-2]:
            trial = np.clip(center+.5*(simplex[-1]-center),0,1); v = score(trial)
            if v >= vals[-1]:
                simplex = [simplex[0]] + [(p+simplex[0])/2 for p in simplex[1:]]
                vals = [score(p) for p in simplex]; continue
        simplex[-1], vals[-1] = trial, v
    k = np.argmin(vals)
    return decode(simplex[k]), float(vals[k])

def main():
    p = argparse.ArgumentParser(description=__doc__); p.add_argument('--params', default=str(ROOT/'params.json'))
    sub = p.add_subparsers(dest='cmd', required=True)
    cost = sub.add_parser('cost'); cost.add_argument('--downscale', type=int, choices=[4,8], default=4)
    for cmd in ('render','sheet','compare'):
        q = sub.add_parser(cmd); q.add_argument('input'); q.add_argument('--type', type=str.upper, choices=['BLACK','WHITE','WARM'], default='BLACK'); q.add_argument('--grade', choices=['1/8','1/4','1/2','1'], default='1/4')
        if cmd == 'compare':
            q.add_argument('reference'); q.add_argument('--fit', action='store_true'); q.add_argument('--fit-width', type=int, default=256)
        else: q.add_argument('-o', required=True)
        if cmd == 'render': q.add_argument('--additive', action='store_true')
    args = p.parse_args(); cfg = json.loads(Path(args.params).read_text())
    if args.cmd == 'cost':
        d = args.downscale
        print(json.dumps({'downscale':d,'approx_ops_per_output_pixel':114+360/d**2,'blur_ops_per_output_pixel':360/d**2,'rounded_radius_firmware_ops_per_output_pixel':114+108/d**2,'notes':'Arithmetic estimate; excludes sRGB pow (use LUT), memory, resize implementation and JPEG. Full-resolution processing ~114 ops/pixel including halo energy correction.'},indent=2)); return
    img = linear(load(args.input, args.fit_width if args.cmd == 'compare' else None)); row = row_for(cfg,args.type,args.grade)
    if args.cmd == 'sheet': sheet(img,cfg,args.o)
    elif args.cmd == 'render': picture(srgb(render(img,row,cfg,args.additive))).save(args.o, quality=95)
    else:
        target = linear(load(args.reference,args.fit_width))
        if target.shape != img.shape: p.error('Reference pair must have identical dimensions and registration')
        if args.fit: row, loss = fit(img,target,row,cfg)
        else: loss = float(np.mean((render(img,row,cfg)-target)**2))
        print(json.dumps({'type':args.type,'grade':args.grade,'effective_row':row,'linear_mse':loss,'linear_rmse':loss**.5},indent=2))
if __name__ == '__main__': main()
