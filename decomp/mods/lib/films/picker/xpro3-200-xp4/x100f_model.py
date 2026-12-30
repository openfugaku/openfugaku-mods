"""card-films on the X100F 2.12: a float model of xpp/x100f.c's conversion, written from the method, not the C.

    python3 x100f_model.py FILM.JSN [...]     # prints the X100F recipe each file becomes

The method (the Classic Negative quick win, calibrated_films.json):
- K (X70 -> X100F) is the matrix that maps the X70's 212 calibration onto the committed quick win, solved exactly
  here in fractions (the six-film mapping, rows summing to 1); matrix = K . M, rows rounded keeping their sum;
- chroma: X70 order (CrCr, CrCb, CbCr, CbCb) -> store order [c0, c3, c1, c2], Cr row x 0.7611, Cb row x 0.9280;
- tone: y -> T(y) with T read off the 212 pair (the X70 curve against its X100F port) as a continuous function, then
  generate.py's float least-squares fit onto 2,2,3,4,5,5,5,6,6 (512 samples per segment);
- a stock base keeps what the file leaves out (keep bits), an added base starts from its recipe.
The camera's fixed-point result should match: matrix and chroma within 1, curve points within a few u14 units.
"""
import bisect
import json
import sys
from fractions import Fraction as F

STD = [2, 2, 3, 4, 5, 5, 5, 6, 6]
M212 = [1477, -628, 175, -88, 1081, 31, 162, -429, 1291]
QW_MATRIX = [1123, -299, 200, -134, 1037, 121, 131, -321, 1214]
P212 = [0, 30, 62, 98, 133, 173, 218, 323, 427, 605, 1019, 1167, 1518, 2141, 2533, 3004, 3951, 4895, 5837, 7672, 9348,
        10562, 12965, 13704, 14406, 15622, 16072, 16377]
W212 = [0, 0, 1, 2, 3, 4, 5, 6, 7]
QW_POINTS = [0, 149, 844, 1138, 1514, 1621, 1913, 2458, 2809, 3228, 4092, 4988, 5860, 7608, 9258, 10466, 11669, 12461,
             13039, 13626, 13993, 14351, 14971, 15401, 15712, 16025, 16219, 16377]
CR, CB = 0.7611, 0.9280
STOCK = {'provia': 0, 'velvia': 3, 'astia': 1, 'classic-chrome': 13, 'pro-neg-hi': 12, 'pro-neg-std': 11,
         'monochrome': 7, 'mono-ye': 9, 'mono-r': 8, 'mono-g': 10, 'sepia': 5, 'acros': 14, 'acros-ye': 16,
         'acros-r': 15, 'acros-g': 17,
         'neutral': 0}   # film-sims' NEUTRAL (stored 23) was removed: the name still loads, as PROVIA (cards.c film_card_slugs)
ADDED = {'eterna': 18, 'classic-neg': 19, 'bleach-bypass': 20, 'nostalgic-neg': 21, 'reala-ace': 22,
         'leica-x': 24}
KEEP_MATRIX, KEEP_CHROMA, KEEP_CURVE, KEEP_LUMA, KEEP_SLOT = 1, 2, 4, 8, 16


def evaluate(exponents, points, x):
    widths = [2 ** e for e in exponents]
    x *= sum(widths)
    start = 0
    for i, width in enumerate(widths):
        if x < start + width or i == len(widths) - 1:
            s = (x - start) / width
            u = 1 - s
            p = points[3 * i:3 * i + 4]
            return u ** 3 * p[0] + 3 * u * u * s * p[1] + 3 * u * s * s * p[2] + s ** 3 * p[3]
        start += width


def fit_standard(target):
    points, start = [round(target(0))], 0
    for e in STD:
        width = 2 ** e / 256
        p0, p3 = points[-1], round(target(start + width))
        aa = ab = bb = ay = by = 0.0
        for j in range(1, 513):
            s = j / 513
            a, b = 3 * (1 - s) ** 2 * s, 3 * (1 - s) * s * s
            y = target(start + width * s) - (1 - s) ** 3 * p0 - s ** 3 * p3
            aa += a * a; ab += a * b; bb += b * b; ay += a * y; by += b * y
        det = aa * bb - ab * ab
        controls = [round((ay * bb - by * ab) / det), round((by * aa - ay * ab) / det)]
        points.extend([max(0, min(16383, v)) for v in controls] + [max(0, min(16383, p3))])
        start += width
    return points


def _inverse(a):
    n = 3
    m = [row[:] + [F(int(i == j)) for j in range(n)] for i, row in enumerate(a)]
    for c in range(n):
        p = next(r for r in range(c, n) if m[r][c] != 0)
        m[c], m[p] = m[p], m[c]
        pv = m[c][c]
        m[c] = [v / pv for v in m[c]]
        for r in range(n):
            if r != c:
                f = m[r][c]
                m[r] = [m[r][j] - f * m[c][j] for j in range(2 * n)]
    return [row[n:] for row in m]


def _rows(q):
    return [[F(q[3 * r + c]) for c in range(3)] for r in range(3)]


_K = [[sum(a * b for a, b in zip(row, col)) for col in zip(*_inverse(_rows(M212)))] for row in _rows(QW_MATRIX)]


def matrix(m):
    out = []
    for r in range(3):
        row = [float(sum(_K[r][k] * m[3 * k + c] for k in range(3))) for c in range(3)]
        q = [round(v) for v in row]
        big = max(range(3), key=lambda j: abs(row[j]))
        q[big] += round(sum(row)) - sum(q)
        out += q
    return out


def chroma(c):
    return [round(c[0] * CR), round(c[3] * CB), round(c[1] * CR), round(c[2] * CB)]


_N = 20000
_xs = [i / _N for i in range(_N + 1)]
_y70, _top = [], 0.0
for _x in _xs:
    _top = max(_top, evaluate(W212, P212, _x))
    _y70.append(_top)
_yf = [evaluate(STD, QW_POINTS, x) for x in _xs]


def transfer(y):
    i = bisect.bisect_left(_y70, y)
    if i <= 0:
        return _yf[0]
    if i >= len(_xs):
        return _yf[-1]
    a, b = _y70[i - 1], _y70[i]
    t = (y - a) / (b - a) if b > a else 0
    return _yf[i - 1] + t * (_yf[i] - _yf[i - 1])


def curve(widths, points):
    return fit_standard(lambda x: transfer(evaluate(widths, points, x)))


def convert(film, added=None):
    """The X100F recipe dict a card film becomes (added: {stored: recipe dict} for added bases, optional)."""
    base = film['base']
    if base in ADDED:
        r = dict((added or {}).get(ADDED[base], {}), base_value=ADDED[base])
        r.setdefault('keep', 0)
    else:
        r = dict(keep=KEEP_SLOT | KEEP_MATRIX | KEEP_CHROMA | KEEP_CURVE | KEEP_LUMA, base=STOCK[base])
    if 'matrix' in film:
        r['matrix'] = matrix(film['matrix']); r['keep'] &= ~KEEP_MATRIX
    if 'chroma' in film:
        r['chroma'] = chroma(film['chroma']); r['keep'] &= ~KEEP_CHROMA
    if 'luma' in film:
        lu = film['luma']
        r.update(bounds=lu['bounds'], corrections=lu['shift'], gains=lu['gain'],
                 luma=int(not (all(v == 0 for v in lu['shift']) and all(v == 256 for v in lu['gain']))))
        r['keep'] &= ~KEEP_LUMA
    tc = film.get('tone_curve', {}).get('combined')
    if tc and 'points' in tc:
        r['points'] = curve(tc['widths'], tc['points']); r['keep'] &= ~KEEP_CURVE
    r['name'] = film['name'].upper()
    return r


if __name__ == '__main__':
    for path in sys.argv[1:]:
        print(path, json.dumps(convert(json.load(open(path)))))
