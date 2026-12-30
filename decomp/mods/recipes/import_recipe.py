#!/usr/bin/env python3
"""Make RECIPES files from published Fujifilm film simulation recipes.

    import_recipe.py URL [URL ...] [--card SD_CARD | -o DIR]
    import_recipe.py --text recipe.txt --name "My Look" --author "Me" [--card SD_CARD]
    import_recipe.py --list-file urls.txt -o out/RECIPES

import_recipe_gui.py is the same converter in a window.

Reads a recipe page (Fuji X Weekly, filmsimrecipes.com, film.recipes and
pages that use the same "Setting: value" lists or two-cell label/value rows)
or plain pasted text. It writes one `.JSN` file per recipe for
`FUJIMOD/RECIPES/` on an EXR II camera (X-E2, X-E2S, X70) with the standard
FujiMod selection, whose recipes parser accepts:

- HIGHLIGHT and SHADOW -2..+2 in half steps, COLOR -4..+4 (tone-steps);
- SHARPNESS and NOISE REDUCTION -4..+2 (below -2 the camera applies -2; NR -4
  is written as -2 with the noise-reduction mod's LUMA NR OFF);
- white balance up to KELVIN (no AUTO WHITE/AMBIENCE PRIORITY), on the
  camera's 31 Kelvin steps;
- ISO values on its 1/3-stop list and AUTO ISO maximums 400..6400;
- CLARITY, GRAIN EFFECT, COLOR CHROME (EFFECT/FX BLUE), D RANGE PRIORITY and
  MONOCHROMATIC COLOR from their FujiMod mods.

With --camera naming an X-Processor Pro body (X-E3, X-T20, X-T2, X-Pro2,
X100F, X-H1) the files go to `FUJIMOD/CSETTING/` instead and follow that
recipes port (recipes/xpp/catalog.c decode()):

- HIGHLIGHT and SHADOW -2..+4 in whole steps, COLOR, SHARPNESS and NOISE
  REDUCTION -4..+4 (no LUMA NR OFF stand-in: -4 is a stock value);
- AUTO ISO as the port applies it: base 200, maximum rounded up to
  800/1600/3200/6400; a fixed ISO is kept as a hint only (the ISO dial owns it);
- at most 72 files on the card;
- --mods lists the mods built into the card (clarity, color-chrome,
  d-range-priority, monochromatic-color, ...): the description then names only
  the fields that build cannot apply, instead of a generic note per mod; with
  tone-steps listed, HIGHLIGHT and SHADOW keep half steps.

A published value outside these ranges is moved to the nearest one, never
silently: every change is listed on stderr and in the file's `description`,
like the preloaded set. Use --strict to refuse such recipes instead.
"""
from __future__ import annotations

import argparse
import html
import json
import math
import re
import sys
import urllib.parse
import urllib.request
from dataclasses import dataclass, field
from html.parser import HTMLParser
from pathlib import Path

# EXR II vocabulary (recipes/format.c, recipes/settings.c, lib/films/names.c).
KELVINS = (2500, 2550, 2650, 2700, 2800, 2850, 2950, 3000, 3100, 3200, 3300, 3400, 3600, 3700, 3800,
           4000, 4200, 4300, 4500, 4800, 5000, 5300, 5600, 5900, 6300, 6700, 7100, 7700, 8300, 9100, 10000)
# Recipe files have no value below ISO 100 (lib/settings/schemas/recipe.schema.json shooting.iso).
ISOS = (100, 160, 200, 250, 320, 400, 500, 640, 800, 1000, 1250, 1600, 2000, 2500, 3200,
        4000, 5000, 6400, 10000, 12800, 25600, 51200)
AUTO_ISO_BASES = tuple(i for i in ISOS if 100 <= i <= 6400)
AUTO_ISO_MAXIMUMS = (400, 800, 1600, 3200, 6400)
SHUTTERS = (4, 8, 15, 30, 40, 60, 80, 100, 125, 160, 200, 250, 320, 400, 500)
DEFAULT_AUTO_ISO = {'base': 200, 'maximum': 6400, 'min_shutter_denominator': 60}


@dataclass(frozen=True)
class Profile:
    """What one processor's recipes parser accepts."""
    name: str
    folder: str              # under FUJIMOD on the card
    catalog_limit: int
    tone_range: tuple        # HIGHLIGHT and SHADOW
    tone_step: float         # 0.5: half steps (tone-steps); 1: whole steps only
    sharpness_range: tuple
    nr_range: tuple
    isos: tuple
    auto_iso_bases: tuple
    auto_iso_maximums: tuple
    auto_iso_round_up: bool  # the parser rounds a maximum up to its list (XPP iso_maximum())
    luma_nr_off: bool        # NR -4 written as -2 with the noise-reduction mod's LUMA NR OFF


EXR2 = Profile('exr2', 'RECIPES', 255, (-2, 2), 0.5, (-4, 2), (-4, 2), ISOS, AUTO_ISO_BASES, AUTO_ISO_MAXIMUMS,
               False, True)
# X-Processor Pro: recipes/xpp/catalog.c decode() (tone_tenths -2..4, colour/sharpness/NR -4..4; iso_view(): base
# 200, maximum rounded up to 800/1600/3200/6400) and recipes_xpp.h RX_MAX. ISO is the X-E3/X-T20 1/3-stop list
# with its extended values; the port treats a fixed ISO as a hint. Kelvin keeps the EXR II list: not measured on
# these bodies, and the port applies a value only when the stock WB menu offers it.
XPP = Profile('xpp', 'CSETTING', 72, (-2, 4), 1, (-4, 4), (-4, 4),
              (100, 200, 250, 320, 400, 500, 640, 800, 1000, 1250, 1600, 2000, 2500, 3200, 4000, 5000, 6400, 8000,
               10000, 12800, 25600, 51200),
              (200,), (800, 1600, 3200, 6400), True, False)
XPP_CAMERAS = {'X-E3', 'X-T20', 'X-T2', 'X-PRO2', 'X100F', 'X-H1'}


# Recipe fields an X-Processor Pro body has no stock control for, and the mod that applies each. The file keeps
# the value either way; without the mod the camera ignores it.
XPP_MOD_FIELDS = (('clarity', 'clarity', 'Clarity'),
                  ('color_chrome_effect', 'color-chrome', 'Color Chrome Effect'),
                  ('color_chrome_fx_blue', 'color-chrome', 'Color Chrome FX Blue'),
                  ('d_range_priority', 'd-range-priority', 'D Range Priority'),
                  ('monochromatic_color', 'monochromatic-color', 'Monochromatic Color'))


def parse_mods(text) -> frozenset | None:
    """--mods 'clarity, color-chrome' -> {'clarity', 'color-chrome'}; None (unknown build) for no value."""
    if text is None:
        return None
    return frozenset(m.strip().lower() for m in re.split(r'[,\s]+', text) if m.strip())


def tone_step(profile: Profile, mods: frozenset | None) -> float:
    """HIGHLIGHT/SHADOW step: X-Processor Pro takes halves only with tone-steps on the card
    (recipes/xpp/catalog.c tone_tenths(), RX_TONE_STEPS)."""
    return 0.5 if profile is XPP and mods and 'tone-steps' in mods else profile.tone_step


def profile_for(camera: str) -> Profile:
    return XPP if camera.upper().replace(' ', '') in XPP_CAMERAS else EXR2

# Canonical names from lib/films/names.c.
FILMS = ('Provia', 'Velvia', 'Astia', 'Classic Chrome', 'Pro Neg. Hi', 'Pro Neg. Std', 'Monochrome STD',
         'Monochrome Yellow', 'Monochrome Red', 'Monochrome Green', 'Sepia', 'Eterna', 'Classic Negative',
         'Eterna Bleach', 'Nostalgic Negative', 'Reala Ace', 'Acros', 'Acros Yellow', 'Acros Red',
         'Acros Green')
MONOCHROME_FILMS = {f for f in FILMS if f.startswith(('Monochrome', 'Acros'))}


class RecipeError(ValueError):
    pass


# ---------------------------------------------------------------------------
# Page reading

BLOCK = {'address', 'article', 'aside', 'blockquote', 'dd', 'div', 'dl', 'dt', 'figcaption', 'figure',
         'footer', 'h1', 'h2', 'h3', 'h4', 'h5', 'h6', 'header', 'li', 'main', 'ol', 'p', 'pre', 'section',
         'table', 'tbody', 'td', 'th', 'thead', 'tr', 'ul'}
VOID = {'area', 'base', 'br', 'col', 'embed', 'hr', 'img', 'input', 'link', 'meta', 'source', 'track', 'wbr'}
SKIP = {'script', 'style', 'noscript', 'svg', 'template', 'nav', 'form', 'button'}


@dataclass
class Node:
    tag: str
    attrs: dict
    children: list = field(default_factory=list)   # Node or str

    def text(self) -> str:
        return ''.join(c if isinstance(c, str) else ('\n' if c.tag == 'br' else c.text()) for c in self.children)


class TreeBuilder(HTMLParser):
    def __init__(self):
        super().__init__(convert_charrefs=True)
        self.root = Node('#root', {})
        self.stack = [self.root]
        self.meta: dict[str, str] = {}
        self.ld_json: list[str] = []
        self.title = ''
        self._capture: tuple[str, list] | None = None   # ('ld' | 'title', text parts)

    def handle_starttag(self, tag, attrs):
        attrs = {k: v or '' for k, v in attrs}
        if tag == 'meta':
            key = attrs.get('property') or attrs.get('name')
            if key and 'content' in attrs:
                self.meta.setdefault(key.lower(), attrs['content'])
        if tag == 'script' and attrs.get('type') == 'application/ld+json':
            self._capture = ('ld', [])
        elif tag == 'title' and not self.title:
            self._capture = ('title', [])
        node = Node(tag, attrs)
        self.stack[-1].children.append(node)
        if tag not in VOID:
            self.stack.append(node)

    def handle_startendtag(self, tag, attrs):
        self.handle_starttag(tag, attrs)
        if tag not in VOID and self.stack[-1].tag == tag:
            self.stack.pop()

    def handle_endtag(self, tag):
        if self._capture and (tag, self._capture[0]) in (('script', 'ld'), ('title', 'title')):
            text = ''.join(self._capture[1])
            if tag == 'script':
                self.ld_json.append(text)
            else:
                self.title = text.strip()
            self._capture = None
        for i in range(len(self.stack) - 1, 0, -1):
            if self.stack[i].tag == tag:
                del self.stack[i:]
                break

    def handle_data(self, data):
        if self._capture:
            self._capture[1].append(data)
        self.stack[-1].children.append(data)


def _clean(text: str) -> str:
    # Pages write minus as U+2011, U+2012, U+2013, U+2212; spaces as NBSP.
    text = re.sub('[‐‑‒–—−]', '-', text)
    return re.sub(r'[ \t   ]+', ' ', text).strip()


def _lines_and_pairs(root: Node):
    """Block text lines, and (first, second) texts of elements with exactly
    two non-empty element children and no loose text: table rows, dt/dd rows,
    and label/value cards in either order."""
    lines: list[str] = []
    pairs: list[tuple[str, str]] = []
    buffer: list[str] = []

    def flush():
        for part in ''.join(buffer).split('\n'):
            part = _clean(part)
            if part:
                lines.append(part)
        buffer.clear()

    def has_block(node: Node) -> bool:
        return any(isinstance(c, Node) and (c.tag in BLOCK or c.tag == 'br' or has_block(c)) for c in node.children)

    def walk(node: Node):
        if node.tag in SKIP:
            return
        kids = [c for c in node.children if isinstance(c, Node) and c.tag not in SKIP and _clean(c.text())]
        loose = any(isinstance(c, str) and c.strip() for c in node.children)
        if node.tag in BLOCK and len(kids) == 2 and not loose and not any(has_block(k) for k in kids):
            a, b = (_clean(k.text()) for k in kids)
            if len(a) < 80 and len(b) < 80:
                # One event in place of the pair's two lines.
                flush()
                pairs.append((a, b))
                lines.append(f'\x00{len(pairs) - 1}')
                return
        block = node.tag in BLOCK
        if block:
            flush()
        for c in node.children:
            if isinstance(c, str):
                buffer.append(c)
            elif c.tag == 'br':
                buffer.append('\n')
            else:
                walk(c)
        if block:
            flush()

    walk(root)
    flush()
    return lines, pairs


@dataclass
class Page:
    url: str
    title: str
    meta: dict
    ld_json: list
    events: list          # ordered (label, value) in page order


def _split_line(line: str):
    """("Label", "value") for "Label: value", else (None, line)."""
    m = re.match(r'^([^:]{2,40}):\s*(.+)$', line)
    return (m.group(1), m.group(2)) if m else (None, line)


def read_page(text: str, url: str = '') -> Page:
    if '<' not in text or not re.search(r'<(html|body|p|div|table|br)\b', text, re.I):
        events = [_split_line(_clean(line)) for line in text.splitlines() if _clean(line)]
        return Page(url, '', {}, [], events)
    builder = TreeBuilder()
    builder.feed(text)
    lines, pairs = _lines_and_pairs(builder.root)
    events = [('\x00pair', pairs[int(line[1:])]) if line.startswith('\x00') else _split_line(line)
              for line in lines]
    ld = []
    for raw in builder.ld_json:
        try:
            ld.append(json.loads(raw))
        except ValueError:
            pass
    return Page(url, builder.meta.get('og:title') or builder.title, builder.meta, ld, events)


# ---------------------------------------------------------------------------
# Settings vocabulary

def _key(label: str) -> str:
    return re.sub(r'[^a-z0-9]+', ' ', label.lower()).strip()


LABELS = {
    'film_simulation': ('film simulation', 'film sim', 'film', 'simulation', 'film simulation mode'),
    'dynamic_range': ('dynamic range', 'dr'),
    'd_range_priority': ('d range priority', 'drange priority', 'dynamic range priority', 'd range p', 'drp'),
    'grain': ('grain effect', 'grain', 'grain roughness'),
    'grain_size': ('grain size', 'grain effect size'),
    'color_chrome_effect': ('color chrome effect', 'colour chrome effect', 'color chrome', 'colour chrome',
                            'col chr effect', 'cc effect', 'cce'),
    'color_chrome_fx_blue': ('color chrome effect blue', 'colour chrome effect blue', 'color chrome fx blue',
                             'colour chrome fx blue', 'color chrome blue', 'colour chrome blue', 'col chr blue',
                             'cc fx blue', 'ccfxb', 'color chrome fx'),
    'white_balance': ('white balance', 'wb'),
    'white_balance_shift': ('white balance shift', 'wb shift'),
    'highlight': ('highlight', 'highlights', 'highlight tone'),
    'shadow': ('shadow', 'shadows', 'shadow tone'),
    'tone_curve': ('tone curve',),
    'color': ('color', 'colour', 'saturation'),
    'sharpness': ('sharpness', 'sharpening'),
    'high_iso_nr': ('noise reduction', 'high iso nr', 'high iso noise reduction', 'iso n r', 'iso nr',
                    'noise red', 'nr'),
    'clarity': ('clarity',),
    'iso': ('iso', 'iso sensitivity', 'sensitivity'),
    'exposure': ('exposure compensation', 'exposure comp', 'ev comp', 'ev', 'exposure'),
    'monochromatic_color': ('monochromatic color', 'monochromatic colour', 'toning', 'mono color', 'wc mg'),
    'smooth_skin': ('smooth skin effect', 'smooth skin'),
}
LABEL_INDEX = {alias: name for name, aliases in LABELS.items() for alias in aliases}


def field_for(label: str | None) -> str | None:
    return LABEL_INDEX.get(_key(label)) if label else None


def film_name(text: str) -> str | None:
    k = ' ' + _key(text) + ' '
    k = re.sub(r'\b(film simulation|simulation|film)\b', ' ', k)
    k = re.sub(r'\s+', ' ', k)
    filt = None
    # "Acros (+Y, +R, +G)" leaves the filter open: Red, as the preloaded Tri-X.
    if re.search(r' (\+ ?)?(r|red)( filter)? ', k):
        filt = 'Red'
    elif re.search(r' (\+ ?)?(ye|y|yellow)( filter)? ', k):
        filt = 'Yellow'
    elif re.search(r' (\+ ?)?(g|green)( filter)? ', k):
        filt = 'Green'
    if ' acros ' in k:
        return f'Acros {filt}' if filt else 'Acros'
    if re.search(r' (monochrome|mono|b ?w|black and white) ', k):
        return f'Monochrome {filt}' if filt else 'Monochrome STD'
    for words, name in ((' sepia ', 'Sepia'), (' classic chrome ', 'Classic Chrome'),
                        (' classic neg', 'Classic Negative'), (' nostalgic neg', 'Nostalgic Negative'),
                        (' reala ', 'Reala Ace'), (' bleach', 'Eterna Bleach'), (' eterna ', 'Eterna'),
                        (' pro neg hi', 'Pro Neg. Hi'), (' pro neg std', 'Pro Neg. Std'),
                        (' pro neg standard', 'Pro Neg. Std'), (' velvia ', 'Velvia'), (' vivid ', 'Velvia'),
                        (' astia ', 'Astia'), (' soft ', 'Astia'), (' provia ', 'Provia'),
                        (' standard ', 'Provia')):
        if words in k:
            return name
    return None


NUMBER = r'[+-]?\s?\d+(?:\.\d+)?'


def number(text: str) -> float | None:
    if re.search(r'\b(off|n/?a|none)\b', text, re.I) and not re.search(r'\d', text):
        return None
    m = re.search(NUMBER, text.replace(',', '.') if re.fullmatch(r'\s*[+-]?\d+,5\s*', text) else text)
    return float(m.group(0).replace(' ', '')) if m else None


def level(text: str, allowed=('off', 'weak', 'strong')) -> str | None:
    t = text.lower()
    for word in ('strong', 'weak', 'medium', 'auto', 'off', 'high', 'low'):
        if re.search(rf'\b{word}\b', t):
            word = {'high': 'strong', 'low': 'weak', 'medium': 'strong'}.get(word, word) if word not in allowed \
                else word
            if word in allowed:
                return word
    return None


# ---------------------------------------------------------------------------
# Recipe extraction

@dataclass
class Raw:
    values: dict = field(default_factory=dict)   # field -> raw text
    order: list = field(default_factory=list)


def extract(page: Page) -> list[Raw]:
    """Split the page's settings into recipes, in page order. A new recipe
    starts when a setting repeats or a bare film simulation line follows a
    complete one."""
    recipes: list[Raw] = []
    current = Raw()
    pending_film: str | None = None

    def commit():
        nonlocal current
        if _looks_complete(current):
            recipes.append(current)
        current = Raw()

    def put(name, value):
        nonlocal pending_film
        if name in current.values:
            commit()
        if name != 'film_simulation' and 'film_simulation' not in current.values and pending_film:
            current.values['film_simulation'] = pending_film
            current.order.append('film_simulation')
        pending_film = None
        current.values[name] = value
        current.order.append(name)

    # A label/value pair in either order sets its field; any other pair is two lines.
    events = []
    for label, value in page.events:
        if label != '\x00pair':
            events.append((label, value))
            continue
        a, b = value
        fa, fb = field_for(a), field_for(b)
        if fa and _valid_for(fa, b):
            events.append(('\x00set', (fa, b)))
        elif fb and _valid_for(fb, a):
            events.append(('\x00set', (fb, a)))
        else:
            events += [_split_line(a), _split_line(b)]
    i = 0
    while i < len(events):
        label, value = events[i]
        if label == '\x00set':
            put(*value)
            i += 1
            continue
        name = field_for(label)
        shared = [field_for(part) for part in re.split(r'\s*(?:&|\band\b|/|\+)\s*', label or '')]
        if name and _valid_for(name, value):
            put(name, value)
        elif not name and len(shared) > 1 and all(f and _valid_for(f, value) for f in shared):
            # "Highlight & Shadow: +3" sets both.
            for f in shared:
                put(f, value)
        elif label is None:
            if _is_film_line(value):
                pending_film = value
                if 'film_simulation' in current.values and _looks_complete(current):
                    commit()
            elif field_for(value) and i + 1 < len(events) and events[i + 1][0] is None \
                    and _valid_for(field_for(value), events[i + 1][1]):
                put(field_for(value), events[i + 1][1])
                i += 1
            elif m := _glued(value):
                put(*m)
        i += 1
    commit()
    return recipes


def _glued(text: str):
    """"Dynamic RangeDR200" or "Highlights0": a label and its value with no separator."""
    k = text
    for alias, name in sorted(LABEL_INDEX.items(), key=lambda x: -len(x[0])):
        if len(alias) < 4:
            continue
        m = re.match(re.escape(alias).replace(r'\ ', r'[\s.]*'), k, re.I)
        if m and m.end() < len(k):
            rest = k[m.end():].lstrip(' .:')
            if rest and _valid_for(name, rest) and not rest[0].islower():
                return name, rest
    return None


def _is_film_line(text: str) -> bool:
    if len(text) > 45 or not film_name(text):
        return False
    rest = re.sub(r'(?i)\b(classic|chrome|negative|neg|nostalgic|reala|ace|eterna|bleach|bypass|pro|hi|std|'
                  r'standard|velvia|vivid|astia|soft|provia|acros|monochrome|mono|sepia|film|simulation|'
                  r'filter|filters|yellow|red|green|ye|y|r|g|b|w|or|and)\b', ' ', text)
    return not re.sub(r'[\s+().,/&-]', '', rest)


def _valid_for(name: str, text: str) -> bool:
    if not text or len(text) > 120:
        return False
    if name == 'film_simulation':
        return film_name(text) is not None
    if name in ('highlight', 'shadow', 'color', 'sharpness', 'high_iso_nr', 'clarity'):
        return bool(re.fullmatch(rf'\s*{NUMBER}\s*(\(.*\))?\s*', text)) or bool(
            re.fullmatch(r'\s*(off|n/?a|none)\s*', text, re.I))
    if name == 'dynamic_range':
        return bool(re.search(r'(?i)dr\s?-?(100|200|400|auto)|\b(100|200|400)\s?%|auto', text))
    if name in ('grain', 'color_chrome_effect', 'color_chrome_fx_blue', 'd_range_priority', 'smooth_skin'):
        return bool(re.search(r'(?i)\b(off|weak|strong|auto|on|low|high|medium)\b', text))
    if name == 'grain_size':
        return bool(re.search(r'(?i)\b(small|large)\b', text))
    if name == 'white_balance':
        return bool(re.search(r'(?i)auto|day|shade|fluor|incand|under|kelvin|\d{4}\s?k|custom|red|blue|'
                              r'white priority|ambience', text))
    if name == 'white_balance_shift':
        return bool(re.search(r'(?i)red|blue|\bR\s?[+-]?\d|\bB\s?[+-]?\d', text))
    if name == 'iso':
        return bool(re.search(r'(?i)auto|\d{2,5}', text))
    if name == 'exposure':
        return bool(re.search(r'\d', text))
    if name == 'monochromatic_color':
        return bool(re.search(r'(?i)wc|mg|warm|cool|magenta|green|\d', text))
    return True


def _looks_complete(raw: Raw) -> bool:
    core = {'dynamic_range', 'd_range_priority', 'highlight', 'shadow', 'color', 'white_balance', 'sharpness',
            'high_iso_nr', 'iso'}
    return 'film_simulation' in raw.values and len(core & set(raw.values)) >= 3


# ---------------------------------------------------------------------------
# Mapping to the camera

@dataclass
class Mapping:
    doc: dict
    notes: list   # published value -> file value changes
    extras: list  # informational lines for the description


def nearest(value: float, choices) -> int:
    return min(choices, key=lambda c: (abs(c - value), c))


def _label(name):
    return {'high_iso_nr': 'NR', 'white_balance': 'WB'}.get(name, name.replace('_', ' ').title())


def _fmt(v):
    v = float(v)
    s = f'{v:+g}' if v else '0'
    return s


def map_recipe(raw: Raw, profile: Profile = EXR2, mods: frozenset | None = None) -> Mapping:
    v = raw.values
    doc: dict = {}
    notes: list[str] = []
    extras: list[str] = []

    film = film_name(v['film_simulation'])
    if film is None:
        raise RecipeError(f'unknown film simulation {v["film_simulation"]!r}')
    filters = re.findall(r'(?i)\+\s?(ye|y|r|g)\b', v['film_simulation'])
    if len(filters) > 1:
        notes.append(f'{v["film_simulation"].strip()} -> {film}')
    doc['film_simulation'] = film

    if 'd_range_priority' in v:
        drp = level(v['d_range_priority'], ('off', 'auto', 'weak', 'strong'))
        if drp and drp != 'off':
            doc['d_range_priority'] = drp
    if 'dynamic_range' in v:
        t = v['dynamic_range'].lower().replace(' ', '')
        m = re.search(r'(100|200|400)', t)
        doc['dynamic_range'] = f'dr{m.group(1)}' if m else 'dr_auto' if 'auto' in t else 'dr100'
        if not m and 'auto' not in t:
            notes.append(f'Dynamic Range {v["dynamic_range"]!r} -> DR100')

    _grain(v, doc, notes)
    if profile is XPP and doc.get('grain_size') == 'large':
        extras.append('Grain size Large not applied: GRAIN EFFECT on X-Processor Pro has no size')
    for name in ('color_chrome_effect', 'color_chrome_fx_blue'):
        if name in v:
            lv = level(v[name])
            if lv and lv != 'off':
                doc[name] = lv

    _white_balance(v, doc, notes)

    tone = {}
    if 'tone_curve' in v:
        tone = _tone_curve(v['tone_curve'])
    for name in ('highlight', 'shadow'):
        x = number(v[name]) if name in v else tone.get(name)
        if x is None:
            continue
        lo, hi = profile.tone_range
        if tone_step(profile, mods) == 1:
            y = float(max(lo, min(hi, math.copysign(math.ceil(abs(x)), x))))   # away from zero, like the X-T3's
        else:
            y = max(float(lo), min(float(hi), round(x * 2) / 2))
        if y != x:
            notes.append(f'{_label(name)} {_fmt(x)} -> {_fmt(y)}')
        doc[name] = int(y) if y == int(y) else y

    for name, lo, hi in (('color', -4, 4), ('sharpness', *profile.sharpness_range),
                         ('high_iso_nr', *profile.nr_range), ('clarity', -5, 5)):
        if name not in v:
            continue
        x = number(v[name])
        if x is None:
            continue
        y = int(max(lo, min(hi, round(x))))
        if name == 'high_iso_nr' and y < -2 and profile.luma_nr_off:
            # The body's lowest NR is -2; the noise-reduction mod's LUMA NR OFF
            # stands in for -4, as in the preloaded set.
            luma_off = y == -4
            if luma_off:
                doc['stock_choices'] = {'values': [{'setting': 'noise_reduction', 'value': 'luma_off'}]}
            notes.append(f'NR {_fmt(x)} -> -2{" with LUMA NR OFF" if luma_off else ""}')
            doc[name] = -2
            continue
        if y != x:
            notes.append(f'{_label(name)} {_fmt(x)} -> {_fmt(y)}')
        if name == 'color' and film in MONOCHROME_FILMS:
            continue
        if y:
            doc[name] = y
        elif name in ('sharpness', 'high_iso_nr', 'color'):
            doc[name] = 0
    if doc.get('sharpness', 0) < -2 and profile is EXR2:
        extras.append(f'Sharpness {doc["sharpness"]} applies as -2 on X-Trans II')

    _iso(v, doc, notes, profile)
    if profile is XPP and mods is None and doc.get('clarity'):
        extras.append('Clarity needs the clarity mod on X-Processor Pro')

    if 'exposure' in v:
        ev = re.sub(r'(?i)\s*\(?\btypical(ly)?\b\)?', '', v['exposure']).strip(' ,')
        if re.search(r'[1-9]', ev):
            extras.append(f'Typical exposure compensation {ev}')

    if 'monochromatic_color' in v:
        mono = _monochromatic(v['monochromatic_color'])
        if mono and film not in MONOCHROME_FILMS:
            notes.append(f'Monochromatic Color {mono} dropped: {film} is a color film')
        elif mono:
            doc['monochromatic_color'] = mono
    if 'smooth_skin' in v and level(v['smooth_skin'], ('off', 'weak', 'strong')) not in (None, 'off'):
        notes.append('Smooth Skin Effect unavailable')
    if profile is XPP and mods is not None:
        for field, mod, label in XPP_MOD_FIELDS:
            value = doc.get(field)
            if value and mod not in mods:
                extras.append(f'{label} not applied: this build has no {mod} mod')
    return Mapping(doc, notes, extras)


def _grain(v, doc, notes):
    if 'grain' not in v:
        return
    t = v['grain'].lower()
    rough = level(t)
    if rough == 'off' or rough is None:
        return
    doc['grain_roughness'] = rough
    size_text = v.get('grain_size', t)
    if 'large' in size_text.lower():
        doc['grain_size'] = 'large'
    elif 'small' in size_text.lower():
        doc['grain_size'] = 'small'
    else:
        doc['grain_size'] = 'small'
        notes.append('Grain size not given -> Small (X-Trans III grain)')


WB_NAMES = (('white priority', 'auto'), ('ambience', 'auto'), ('auto', 'auto'), ('daylight', 'daylight'),
            ('fine', 'daylight'), ('sunny', 'daylight'), ('shade', 'shade'),
            ('fluorescent 1', 'fluorescent_1'), ('fluorescent 2', 'fluorescent_2'),
            ('fluorescent 3', 'fluorescent_3'), ('fluorescent', 'fluorescent_1'), ('incandescent', 'incandescent'),
            ('tungsten', 'incandescent'), ('underwater', 'underwater'), ('custom 2', 'custom_2'),
            ('custom', 'custom_1'), ('kelvin', 'kelvin'))


def _white_balance(v, doc, notes):
    text = v.get('white_balance', '')
    if not text:
        return
    t = text.lower()
    m = re.search(r'(\d{4,5})\s?k\b', t) or re.search(r'\bk\s?(\d{4,5})\b', t) or \
        re.search(r'kelvin\D{0,3}(\d{4,5})', t)
    if m:
        kelvin = int(m.group(1))
        snapped = nearest(kelvin, KELVINS)
        doc['white_balance'] = 'kelvin'
        doc['wb_kelvin'] = snapped
        if snapped != kelvin:
            notes.append(f'Kelvin {kelvin} -> {snapped}')
    else:
        for word, name in WB_NAMES:
            if word in t:
                doc['white_balance'] = name
                if word in ('white priority', 'ambience'):
                    notes.append(f'WB {"Auto White Priority" if word == "white priority" else "Ambience Priority"}'
                                 ' -> Auto')
                if name in ('custom_1', 'custom_2'):
                    notes.append('Custom white balance must be measured on the camera')
                break
        else:
            raise RecipeError(f'unknown white balance {text!r}')
    shift = text + ' ' + v.get('white_balance_shift', '')
    for name, word, letter in (('white_balance_red', 'red', 'r'), ('white_balance_blue', 'blue', 'b')):
        # "+2 Red & -4 Blue", then "R +1, B -5" / "R0 B-12" / "Red: +2", then "+2R -4B".
        m = re.search(rf'({NUMBER})\s*{word}\b', shift, re.I) or \
            re.search(rf'\b(?:{word}|{letter})\s*:?\s*({NUMBER})', shift, re.I) or \
            re.search(rf'({NUMBER})\s*{letter}\b', shift, re.I)
        if m:
            x = float(m.group(1).replace(' ', ''))
            y = int(max(-9, min(9, round(x))))
            if y != x:
                notes.append(f'{name.split("_")[-1].title()} shift {_fmt(x)} -> {_fmt(y)}')
            doc[name] = y


def _tone_curve(text):
    out = {}
    for key, name in (('h', 'highlight'), ('s', 'shadow')):
        m = re.search(rf'\b{key}\w*\s*({NUMBER})', text, re.I)
        if m:
            out[name] = float(m.group(1).replace(' ', ''))
    return out


def _iso(v, doc, notes, profile: Profile = EXR2):
    text = v.get('iso', '')
    t = text.lower().replace(',', '')
    # "Auto, up to ISO 6400", "Start at 200 up to ISO 1600", "ISO 1600 - 12800" are AUTO ISO.
    ranged = len(re.findall(r'\b\d{2,5}\b', t)) > 1 or re.search(r'\bup to\b|\bmax', t)
    if not text or 'auto' in t or ranged:
        nums = [int(n) for n in re.findall(r'\b(\d{2,5})\b', t)]
        maximum = DEFAULT_AUTO_ISO['maximum']
        base = DEFAULT_AUTO_ISO['base']
        m = re.search(r'(?:\bup to|\bmax(?:imum)?|\bto|-)\s*(?:iso\s*)?(\d{3,5})', t)
        if m:
            maximum = int(m.group(1))
        elif nums:
            maximum = max(nums)
        lower = [n for n in nums if n < maximum]
        if lower:
            base = lower[0]
        auto = dict(DEFAULT_AUTO_ISO)
        top = profile.auto_iso_maximums
        if profile.auto_iso_round_up:
            snapped_max = next((m for m in top if m >= maximum), top[-1])
        else:
            snapped_max = nearest(min(maximum, top[-1]), top) if maximum >= top[0] else top[0]
        if snapped_max != maximum:
            notes.append(f'Auto ISO maximum {maximum} -> {snapped_max}')
        auto['maximum'] = snapped_max
        snapped_base = nearest(base, profile.auto_iso_bases)
        if snapped_base != base:
            notes.append(f'Auto ISO base {base} -> {snapped_base}')
        auto['base'] = min(snapped_base, snapped_max)
        s = re.search(r'1\s*/\s*(\d+)', t)
        if s:
            den = int(s.group(1))
            auto['min_shutter_denominator'] = nearest(den, SHUTTERS)
            if auto['min_shutter_denominator'] != den:
                notes.append(f'Auto ISO minimum shutter 1/{den} -> 1/{auto["min_shutter_denominator"]}')
        doc['iso'] = -1
        doc['auto_iso1'] = auto
        if not text:
            notes.append('ISO not given -> AUTO 1 (200-6400, 1/60)')
        return
    nums = [int(n) for n in re.findall(r'\b(\d{2,5})\b', t)]
    if not nums:
        raise RecipeError(f'unknown ISO {text!r}')
    iso = nearest(nums[0], profile.isos)
    if iso != nums[0]:
        notes.append(f'ISO {nums[0]} -> {iso}')
    doc['iso'] = iso


def _monochromatic(text):
    t = text.upper()
    wc = re.search(rf'(?:WC|WARM\W*COOL|W)\s*({NUMBER})', t)
    mg = re.search(rf'(?:MG|MAGENTA\W*GREEN|M)\s*({NUMBER})', t)
    if not wc and not mg:
        return None
    a = int(round(float(wc.group(1).replace(' ', '')))) if wc else 0
    b = int(round(float(mg.group(1).replace(' ', '')))) if mg else 0
    a, b = max(-9, min(9, a)), max(-9, min(9, b))
    if not a and not b:
        return None
    return f'WC {_fmt(a)} MG {_fmt(b)}'


# ---------------------------------------------------------------------------
# Credits and names

SITES = {'fujixweekly.com': 'Fuji X Weekly', 'filmsimrecipes.com': 'Filmsim Recipes',
         'film.recipes': 'Film Recipes', 'fujifilm-x.com': 'FUJIFILM X'}


def credits(page: Page) -> tuple[str, str, str, str]:
    """(name, author, author_url, site) from the page's metadata."""
    title = html.unescape(page.title or '')
    host = re.sub(r'^www\.', '', urllib.parse.urlparse(page.url).hostname or '') if page.url else ''
    site = SITES.get(host) or page.meta.get('og:site_name', '')
    author, author_url = '', ''
    for block in page.ld_json:
        for item in (block.get('@graph', [block]) if isinstance(block, dict) else block):
            if not isinstance(item, dict):
                continue
            a = item.get('author')
            if isinstance(a, list):
                a = a[0] if a else None
            if isinstance(a, dict) and a.get('name') and not author:
                author = a['name']
                same = a.get('sameAs')
                same = same[0] if isinstance(same, list) and same else same
                if isinstance(same, str):
                    handle = re.search(r'instagram\.com/([^/?#]+)', same)
                    if handle and handle.group(1).lower() not in author.lower():
                        author = f'{author} (@{handle.group(1)})'
                    author_url = same
    name = title
    for sep in (' | ', ' — ', ' – ', ' - '):
        if sep in name and ('recipe' in name.split(sep, 1)[1].lower() or site and site in name):
            name = name.split(sep, 1)[0]
    by = re.search(r'(?i)\brecipe,?\s+by\s+(.+)$', name)
    if by:
        author = author or by.group(1).strip()
    if 'fujixweekly' in host:
        if not author or author.lower() in ('ritchie roesch', 'fuji x weekly'):
            author = 'Ritchie Roesch (Fuji X Weekly)'
        if ':' in name:
            name = name.split(':', 1)[1]
    name = re.sub(r'(?i)\[not\]|\b(my|not my)\b\s*|[“”„"]', '', name)
    name = name.replace('’', "'")
    name = re.sub(r'(?i)\s*\bfilm recipe,?\s+by\s+.+$', '', name)
    name = re.sub(r'(?i)\bfujifilm\s+x[- ]?\w+(\s*/\s*x[- ]?\w+)*\b', '', name)
    name = re.sub(r'(?i)\bfujifilm\b|\(x-trans [ivx]+\)|\bx-trans [ivx]+\b|\bfor x-trans.*$', '', name)
    name = re.sub(r'(?i)\b(film simulation|film sim|fuji(film)?) recipe\b|\brecipe\b', '', name)
    name = re.sub(r'(?i)\s*[—–-]\s*(a\s*)?(fujifilm\s*)?(film simulation\s*)?$', '', name)
    name = re.sub(r'\s+', ' ', name).strip(' :-—–,')
    return name, author, author_url, site or host


def short_name(name: str, taken: set[str]) -> str:
    words = re.findall(r'[A-Za-z0-9]+', name.upper())
    stem = ''.join(words)[:8] or 'RECIPE'
    if len(''.join(words)) > 8 and len(words) > 1:
        # Keep the trailing number: "Kodak Portra 400" -> KODAK400.
        digits = words[-1] if words[-1].isdigit() else ''
        stem = (''.join(words[:-1] if digits else words)[:8 - len(digits)] + digits)[:8]
    candidate, n = stem, 1
    while candidate in taken:
        suffix = str(n)
        candidate = stem[:8 - len(suffix)] + suffix
        n += 1
    return candidate


# The importer works on flat settings; a recipe file (schema version 2,
# lib/settings/schemas/recipe.schema.json) keeps these in nested objects.
FILE_PATHS = {'white_balance': ('white_balance', 'mode'), 'wb_kelvin': ('white_balance', 'kelvin'),
              'white_balance_red': ('white_balance', 'shift_red'),
              'white_balance_blue': ('white_balance', 'shift_blue'),
              'high_iso_nr': ('noise_reduction',),
              'grain_roughness': ('grain', 'roughness'), 'grain_size': ('grain', 'size'),
              'iso': ('shooting', 'iso'), 'auto_iso1': ('shooting', 'auto_iso', 'preset_1'),
              'auto_iso2': ('shooting', 'auto_iso', 'preset_2'), 'auto_iso3': ('shooting', 'auto_iso', 'preset_3')}


def file_document(flat: dict) -> dict:
    """The schema version 2 recipe file for flat settings (also what a version 1 file holds)."""
    doc: dict = {}
    for key, value in flat.items():
        if key == 'v':
            key, value = 'schema_version', 2
        elif key == 'iso':
            value = f'auto_{-value}' if value < 0 else str(value)
        elif key == 'monochromatic_color':
            m = re.fullmatch(r'WC ([+-]?\d+) MG ([+-]?\d+)', value)
            if not m:
                raise RecipeError(f'unknown monochromatic color {value!r}')
            value = {'warm_cool': int(m.group(1)), 'magenta_green': int(m.group(2))}
        elif key == 'overrides':
            value = {name: file_document(layer) for name, layer in value.items()}
        *parents, leaf = FILE_PATHS.get(key, (key,))
        target = doc
        for parent in parents:
            target = target.setdefault(parent, {})
        target[leaf] = value
    return doc


def file_value(doc: dict, key: str):
    """The value a schema version 2 file holds for a flat setting, or None."""
    for part in FILE_PATHS.get(key, (key,)):
        doc = doc.get(part) if isinstance(doc, dict) else None
    return doc


def build(raw: Raw, page: Page, *, name=None, author=None, author_url=None, camera='X-E2',
          mods: frozenset | None = None) -> tuple[dict, Mapping]:
    profile = profile_for(camera)
    mapped = map_recipe(raw, profile, mods)
    page_name, page_author, page_author_url, site = credits(page)
    name = (name or page_name or 'Imported Recipe')[:63]
    author = (author or page_author)[:127]
    doc = {'v': 1, 'name': name}
    if author:
        doc['author'] = author
    if author_url or page_author_url:
        doc['author_url'] = (author_url or page_author_url)[:255]
    if page.url:
        doc['source_url'] = page.url[:255]
        doc['source_attribution'] = (f'{site}; {camera} mapping' if site else f'{camera} mapping')[:127]
    doc.update(mapped.doc)
    if 'auto_iso1' not in doc and doc.get('iso') == -1:
        doc['auto_iso1'] = dict(DEFAULT_AUTO_ISO)
    parts = []
    if mapped.notes:
        parts.append('Approximation: ' + '; '.join(mapped.notes))
    parts += mapped.extras
    if parts:
        doc['description'] = '. '.join(parts)[:511]
    # The X-T3 (X-Processor 4) refuses a whole file with half-step HIGHLIGHT
    # or SHADOW (xp4/README.md); give it whole steps, rounded away from zero
    # like the preloaded set, so one file serves every body.
    whole = {k: int(math.copysign(math.ceil(abs(doc[k])), doc[k]))
             for k in ('highlight', 'shadow') if doc.get(k, 0) != int(doc.get(k, 0))}
    if whole:
        doc['overrides'] = {'xprocessor4': whole}
    check(doc, profile, mods)
    return file_document(doc), mapped


def check(doc: dict, profile: Profile = EXR2, mods: frozenset | None = None) -> None:
    """The recipes parser's own refusals (recipes/format.c; recipes/xpp/catalog.c decode()), on flat settings."""
    def fail(msg):
        raise RecipeError(msg)
    if doc.get('white_balance', 'auto') in ('auto_white_priority', 'auto_ambience_priority', 'custom_3'):
        fail('white balance not available on EXR II')
    for name in ('highlight', 'shadow'):
        x = doc.get(name, 0)
        lo, hi = profile.tone_range
        step = tone_step(profile, mods)
        if not lo <= x <= hi or x / step != int(x / step):
            fail(f'{name} {x} out of range')
    if not -4 <= doc.get('color', 0) <= 4:
        fail('color out of range')
    for name, (lo, hi) in (('sharpness', profile.sharpness_range), ('high_iso_nr', profile.nr_range)):
        if not lo <= doc.get(name, 0) <= hi:
            fail(f'{name} out of range')
    if doc.get('white_balance') == 'kelvin' and doc.get('wb_kelvin', 5600) not in KELVINS:
        fail('kelvin not on the camera list')
    iso = doc.get('iso', 200)
    if not (-3 <= iso <= -1 or iso in profile.isos):
        fail(f'ISO {iso} not on the camera list')
    for n in (1, 2, 3):
        a = doc.get(f'auto_iso{n}')
        if a and (a['base'] not in profile.auto_iso_bases or a['maximum'] not in profile.auto_iso_maximums
                  or a['min_shutter_denominator'] not in SHUTTERS):
            fail(f'auto_iso{n} not on the camera lists')
    if doc['film_simulation'] not in FILMS:
        fail(f'unknown film {doc["film_simulation"]}')
    if len(json.dumps(doc)) > 4000:
        fail('file too long')


# ---------------------------------------------------------------------------
# Conversion and card files (shared by the command line and the window)

# card.c lists at most this many files across FUJIMOD/CSETTING and RECIPES on
# EXR II bodies (README "Summary").
CATALOG_LIMIT = 255


@dataclass
class Options:
    name: str | None = None
    author: str | None = None
    author_url: str | None = None
    filename: str | None = None
    pick: int | None = None
    protected: bool = False
    strict: bool = False
    camera: str = 'X-E2'
    mods: frozenset | None = None   # the card build's mods; None: unknown


@dataclass
class Result:
    label: str                  # the source: URL or file
    stem: str = ''
    doc: dict | None = None
    notes: list = field(default_factory=list)
    error: str = ''

    @property
    def text(self) -> str:
        return write_file(self.doc) if self.doc else ''


def fetch(url: str) -> str:
    request = urllib.request.Request(url, headers={
        'User-Agent': 'Mozilla/5.0 (compatible; fujimod-recipe-import/1)',
        'Accept': 'text/html,application/xhtml+xml'})
    with urllib.request.urlopen(request, timeout=30) as response:
        charset = response.headers.get_content_charset() or 'utf-8'
        return response.read().decode(charset, errors='replace')


def write_file(doc: dict) -> str:
    order = ['protected', 'schema_version', 'name', 'author', 'author_url', 'source_url', 'source_attribution']
    ordered = {k: doc[k] for k in order if k in doc}
    ordered.update((k, v) for k, v in doc.items() if k not in ordered and k != 'description')
    if 'description' in doc:
        ordered['description'] = doc['description']
    return json.dumps(ordered, indent=2, ensure_ascii=True) + '\n'


def convert(label: str, data: str, url: str = '', options: Options | None = None,
            taken: set[str] | None = None) -> list[Result]:
    """Every recipe on one page or text, as card files. `taken` holds the
    stems already used in this run and gains the new ones."""
    options = options or Options()
    taken = set() if taken is None else taken
    page = read_page(data, url)
    recipes = extract(page)
    if not recipes:
        return [Result(label, error='no recipe settings found')]
    if options.pick:
        if not 1 <= options.pick <= len(recipes):
            return [Result(label, error=f'pick {options.pick}, but the page has {len(recipes)} recipe(s)')]
        recipes = [recipes[options.pick - 1]]
    results, names = [], set()
    for index, raw in enumerate(recipes, 1):
        name = options.name
        if not name and len(recipes) > 1:
            # Several recipes on one page: tell them apart by film, then by position.
            base = credits(page)[0] or 'Recipe'
            film = film_name(raw.values['film_simulation']) or ''
            name = f'{base[:63 - len(film) - 3]} ({film})'
            if name in names:
                name = f'{base[:63 - len(film) - 6]} ({film}) {index}'
            names.add(name)
        try:
            doc, mapped = build(raw, page, name=name, author=options.author, author_url=options.author_url,
                                camera=options.camera, mods=options.mods)
        except RecipeError as e:
            results.append(Result(label, error=str(e)))
            continue
        if options.strict and mapped.notes:
            results.append(Result(label, doc=doc, notes=mapped.notes,
                                  error='needs approximation: ' + '; '.join(mapped.notes)))
            continue
        if options.protected:
            doc = {'protected': True, **doc}
        stem = (options.filename or short_name(doc['name'], taken)).upper()
        if not re.fullmatch(r'[A-Z0-9_]{1,8}', stem):
            results.append(Result(label, doc=doc, error=f'file stem {stem!r} must be 1-8 of A-Z, 0-9, _'))
            continue
        taken.add(stem)
        results.append(Result(label, stem, doc, mapped.notes))
    return results


CORE = ('film_simulation', 'dynamic_range', 'white_balance', 'highlight', 'shadow', 'color', 'sharpness',
        'high_iso_nr', 'grain_roughness', 'color_chrome_effect', 'iso')


def refresh(path: Path, data: str | None = None) -> Result:
    """Re-import an existing file from its own source_url, keeping its file
    name, recipe name, credits and protection. On a page with several
    recipes, the one closest to the file (film first) replaces it."""
    old = json.loads(path.read_text(encoding='utf-8'))
    if 'schema_version' not in old:   # a version 1 file: compare it in today's layout
        try:
            old = file_document({'v': 1, **old})
        except RecipeError as e:
            return Result(str(path), error=str(e))
    url = old.get('source_url', '')
    if not url.startswith(('http://', 'https://')):
        return Result(str(path), error='no source_url to re-import from')
    try:
        data = fetch(url) if data is None else data
    except OSError as e:
        return Result(str(path), error=f'could not read {url}: {e}')
    options = Options(name=old.get('name'), author=old.get('author') or None, author_url=old.get('author_url') or None,
                      filename=path.stem.upper(), protected=bool(old.get('protected')))
    results = [r for r in convert(str(path), data, url, options, set()) if not r.error]
    if not results:
        return Result(str(path), error=f'no recipe found at {url}')

    def distance(r):
        return (5 * (r.doc['film_simulation'] != old.get('film_simulation')) +
                sum(file_value(r.doc, k) != file_value(old, k) for k in CORE))
    best = min(results, key=distance)
    if old.get('source_attribution'):
        best.doc['source_attribution'] = old['source_attribution']
    # An exposure note added by hand (a reader reply, a later post) outlives
    # a page that does not state one.
    kept = re.search(r'Typical exposure compensation[^.]*', old.get('description', ''))
    if kept and 'exposure compensation' not in best.doc.get('description', ''):
        best.doc['description'] = '. '.join(filter(None, (best.doc.get('description'), kept.group(0))))[:511]
    return best


def card_recipes_dir(card: Path, folder: str = 'RECIPES') -> Path:
    """FUJIMOD/<folder> (RECIPES, or CSETTING on X-Processor Pro) on a card given its root, its FUJIMOD folder
    or a recipe folder itself."""
    card = Path(card)
    if card.name.upper() in ('RECIPES', 'CSETTING'):
        return card
    if card.name.upper() == 'FUJIMOD':
        return card / folder
    return card / 'FUJIMOD' / folder


def catalog_count(recipes_dir: Path) -> int:
    """Files the camera lists: RECIPES and its CSETTING sibling, one entry per name."""
    names = set()
    sibling = 'RECIPES' if recipes_dir.name.upper() == 'CSETTING' else 'CSETTING'
    for folder in (recipes_dir, recipes_dir.parent / sibling):
        if folder.is_dir():
            names |= {p.name.upper() for p in folder.iterdir() if p.suffix.upper() == '.JSN'}
    return len(names)


def save(result: Result, out: Path, force: bool = False) -> Path:
    """Write one converted file; refuses to overwrite without `force`."""
    out.mkdir(parents=True, exist_ok=True)
    path = out / f'{result.stem}.JSN'
    if path.exists() and not force:
        raise FileExistsError(f'{path}: exists (use --force)')
    path.write_text(result.text, encoding='ascii', newline='\n')
    return path


# ---------------------------------------------------------------------------
# Command line

def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0],
                                 formatter_class=argparse.RawDescriptionHelpFormatter, epilog=__doc__)
    ap.add_argument('urls', nargs='*', help='recipe page URLs')
    ap.add_argument('--list-file', type=Path, help='file of URLs, one per line')
    ap.add_argument('--text', type=Path, help='read a saved page or pasted recipe text (- for stdin)')
    ap.add_argument('--source-url', default='', help='source URL to credit when using --text')
    where = ap.add_mutually_exclusive_group()
    where.add_argument('-o', '--out', type=Path, help='output directory; default: print')
    where.add_argument('--card', type=Path, help='SD card root (or its FUJIMOD folder): writes FUJIMOD/RECIPES '
                       '(FUJIMOD/CSETTING for an X-Processor Pro --camera)')
    ap.add_argument('--name', help='recipe name (default: from the page title)')
    ap.add_argument('--author', help='author credit (default: from the page)')
    ap.add_argument('--author-url', help="author's web address")
    ap.add_argument('--filename', help='8-character file stem (default: from the name)')
    ap.add_argument('--pick', type=int, help='which recipe on a page with several (1-based); default all')
    ap.add_argument('--protected', action='store_true', help='mark the files protected, like the preloaded set')
    ap.add_argument('--strict', action='store_true', help='refuse recipes that need an approximation')
    ap.add_argument('--camera', default='X-E2', help='the camera the files are for, named in source_attribution; '
                    'an X-Processor Pro body (X-E3, X-T20, ...) selects its ranges and folder (default X-E2)')
    ap.add_argument('--mods', help='the mods built into the card, comma-separated (X-Processor Pro): the description '
                    'then names only the fields this build cannot apply')
    ap.add_argument('--force', action='store_true', help='overwrite existing files')
    ap.add_argument('--update', nargs='+', type=Path, metavar='JSN',
                    help='re-import these files in place from their source_url, keeping name, credits and protection')
    args = ap.parse_args(argv)

    if args.update:
        if args.urls or args.text or args.list_file:
            ap.error('--update takes only the files to refresh')
        failures = 0
        for path in args.update:
            result = refresh(path)
            if result.error:
                print(f'{path}: {result.error}', file=sys.stderr)
                failures += 1
                continue
            for note in result.notes:
                print(f'{path.name}: {note}', file=sys.stderr)
            path.write_text(result.text, encoding='ascii', newline='\n')
            print(f'{path}  {result.doc["name"]} ({result.doc["film_simulation"]})')
        return 1 if failures else 0

    sources: list[tuple[str, str, str]] = []     # (label, data, url)
    if args.text:
        data = sys.stdin.read() if str(args.text) == '-' else args.text.read_text(encoding='utf-8', errors='replace')
        sources.append((args.source_url or str(args.text), data, args.source_url))
    urls = list(args.urls)
    if args.list_file:
        urls += [u.strip() for u in args.list_file.read_text().splitlines() if u.strip() and not u.startswith('#')]
    if not sources and not urls:
        ap.error('give recipe URLs, --list-file or --text')
    if (args.name or args.filename) and len(urls) + len(sources) > 1:
        ap.error('--name and --filename need a single source')
    out = args.out
    if args.card:
        if not args.card.is_dir():
            ap.error(f'--card {args.card}: not a folder')
        out = card_recipes_dir(args.card, profile_for(args.camera).folder)

    options = Options(args.name, args.author, args.author_url, args.filename, args.pick, args.protected,
                      args.strict, args.camera, parse_mods(args.mods))
    failures = 0
    for url in urls:
        try:
            sources.append((url, fetch(url), url))
        except OSError as e:
            print(f'{url}: {e}', file=sys.stderr)
            failures += 1
    taken: set[str] = set()   # stems written by this run; existing files need --force
    written = 0
    for label, data, url in sources:
        results = convert(label, data, url, options, taken)
        if len(results) > 1 and not args.pick:
            print(f'{label}: {len(results)} recipes on this page; writing all (use --pick N for one)',
                  file=sys.stderr)
        for result in results:
            if result.error:
                print(f'{label}: {result.error}', file=sys.stderr)
                failures += 1
                continue
            for note in result.notes:
                print(f'{result.stem}.JSN: {note}', file=sys.stderr)
            if not out:
                print(f'// {result.stem}.JSN')
                print(result.text, end='')
                continue
            try:
                path = save(result, out, args.force)
            except FileExistsError as e:
                print(e, file=sys.stderr)
                failures += 1
                continue
            written += 1
            print(f'{path}  {result.doc["name"]} ({result.doc["film_simulation"]})')
    limit = profile_for(args.camera).catalog_limit
    if out and written and catalog_count(out) > limit:
        print(f'{out}: the camera lists at most {limit} recipe files across RECIPES and CSETTING; '
              f'this card now has {catalog_count(out)}', file=sys.stderr)
        failures += 1
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
