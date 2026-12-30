"""X100VI -> X70 color mapping for the transferred film profiles.

The X100VI factory film inputs precede that camera's own sensor calibration,
so copying them onto the X70 leaves its color short of the X70's own films.
Both cameras ship PROVIA, ASTIA, Velvia, PRO Neg. Std, PRO Neg. Hi and
Classic Chrome. The mapping that carries the X100VI's versions of those films
onto the X70's versions is applied to every transferred profile:

- matrix: K @ M_X100VI, K = mean over the films of M_X70 @ M_X100VI^-1,
  each row rescaled to sum to 1; rounded to Q10 keeping each row's sum;
- chroma: the Cr row times the mean CrCr ratio and the Cb row times the mean
  CbCb ratio of the films.

Tone curves are carried by generate.transfer().
"""


def _matmul(a, b):
    return [[sum(a[i][k] * b[k][j] for k in range(3)) for j in range(3)] for i in range(3)]


def _inverse3(m):
    (a, b, c), (d, e, f), (g, h, i) = m
    det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g)
    return [[(e * i - f * h) / det, (c * h - b * i) / det, (b * f - c * e) / det],
            [(f * g - d * i) / det, (a * i - c * g) / det, (c * d - a * f) / det],
            [(d * h - e * g) / det, (b * g - a * h) / det, (a * e - b * d) / det]]


def _rows(q10):
    return [list(map(float, q10[3 * r:3 * r + 3])) for r in range(3)]


class Mapping:
    """pairs: [(x70_recipe, x100vi_recipe)] for films both cameras ship; each
    recipe has matrix (9 Q10) and chroma (4 Q10, recipe order).
    chroma_correction: measured factors on the (Cr, Cb) chroma scales (generate.MEASURED_CHROMA)."""

    def __init__(self, pairs, chroma_correction=(1.0, 1.0)):
        ks = [_matmul(_rows(x70['matrix']), _inverse3(_rows(x100['matrix']))) for x70, x100 in pairs]
        k = [[sum(m[i][j] for m in ks) / len(ks) for j in range(3)] for i in range(3)]
        self.k = [[v / sum(row) for v in row] for row in k]
        self.chroma_scale = tuple(c * sum(x70['chroma'][i] / x100['chroma'][i] for x70, x100 in pairs) / len(pairs)
                                  for i, c in zip((0, 3), chroma_correction))

    def matrix(self, q10, row_gains=(1, 1, 1)):
        m = [[v * gain for v in row] for row, gain in zip(_matmul(self.k, _rows(q10)), row_gains)]
        out = []
        for row in m:
            q = [round(v) for v in row]
            q[max(range(3), key=lambda j: abs(row[j]))] += round(sum(row)) - sum(q)
            out.extend(q)
        return out

    def chroma(self, q10):
        s = self.chroma_scale
        return [round(v * f) for v, f in zip(q10, (s[0], s[0], s[1], s[1]))]

    def describe(self):
        return dict(k=[[round(v, 6) for v in row] for row in self.k],
                    chroma_scale=[round(v, 6) for v in self.chroma_scale])
