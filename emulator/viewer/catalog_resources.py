"""Catalog-selected stock menu resources, separate from observed coverage.

Stock entry identity is (firmware, descriptor, row key), not setting ID.
Names come from the selected native language catalog; artwork comes from its
FDL/GVFF resources or compiler-produced mod artwork. Reads are observational.
"""
from functools import cached_property, lru_cache
from io import BytesIO
import struct
from types import SimpleNamespace

END = 0x7ffffffe

# Checked overlay47 FONT_ICON row for the exact X30 1.03 update. Other
# bodies retain FDL's original X70 contract unless explicitly pinned here.
_FONT_CONTRACTS = {
    'x30-103': {
        'firmware_sha256': '76c9fcbdd6d02ca0b376146fd326927e1ea7a5b0055daac755eb8c152e983084',
        'registry_address': 0x01CB3EAC,
        'expected_address': 0x00640000,
        'expected_length': 0x80E51,
        'expected_sha256': '5845d6fcff2aaad828a1c280bb27c82e82367734740a9d499ca1116eb4561e39',
    },
    # The same FDL Font bytes as X30, registered at its own catalog address.
    'x100t-111': {
        'firmware_sha256': '8c84b29e3b9b4b7385653e66c7027707995826ddf29a7e80232302de60f3dd3d',
        'registry_address': 0x01C87974,
        'expected_address': 0x00640000,
        'expected_length': 0x80E51,
        'expected_sha256': '5845d6fcff2aaad828a1c280bb27c82e82367734740a9d499ca1116eb4561e39',
    },
}


@lru_cache(maxsize=1)
def stock(catalog):
    from tools import firmware_registry as registry
    entry = catalog.entry
    # Menus also use the non-executable resource sections. regions() is an
    # execution-only mapping and deliberately omits their bitmap catalog.
    mapped = registry.mapped_manifest(entry)
    spans = [(section['address'], (registry.ROOT/section['file']).read_bytes())
             for section in mapped['sections']]
    sections=catalog.data['resources']['raw_sections']
    if sections:
        from tools.firmware_bytes import read_inverted
        from tools.sd_boot.image import source_bytes
        raw=read_inverted(registry.source_path(entry),sha256=entry['source']['sha256'],size=entry['source']['size'])
        for section in sections:
            if section['source']['compression']!='raw':
                raise ValueError('Stock resource section is not a raw loader mapping')
            address=section['address'];data=source_bytes(raw,section['source'])
            if len(data)!=section['size']:raise ValueError('Stock resource section size differs from its loader mapping')
            if any(base<=address and address+len(data)<=base+len(existing) and
                   data==existing[address-base:address-base+len(data)] for base,existing in spans):
                continue
            if any(base<address+len(data) and address<base+len(existing) for base,existing in spans):
                raise ValueError('Stock resource sections overlap incompatible mapped bytes')
            spans.append((address,data))
    def read(address, size):
        for base, data in spans:
            if base <= address and address + size <= base + len(data):
                return data[address-base:address-base+size]
        raise ValueError(f'Unmapped stock menu constant: {address:#x}/{size}')
    image = SimpleNamespace(read=read, u16=lambda a: struct.unpack('<H', read(a, 2))[0],
                            segments=[(base, len(data), data) for base, data in spans])
    return image, catalog.stock_symbols(), entry['source']['sha256']


class CatalogResources:
    def __init__(self, read, image, symbols, catalog):
        self.read, self.image, self.symbols = read, image, symbols
        self.catalog = catalog
        self.layout = catalog.data['resources']
        self.catalog_firmware = catalog.firmware_id
        self.catalog_address = symbols[self.layout['language_symbol']]
        if self.layout['language_kind'] not in ('direct', 'pointer'):
            raise ValueError('Resource language catalog requires an explicit address kind')
        # Per-instance caches: a class-level lru_cache would keep every
        # instance, and the board its read closes over, alive for the process.
        self._text = lru_cache(maxsize=None)(self._text)
        self.glyph = lru_cache(maxsize=None)(self.glyph)
        self.bitmap = lru_cache(maxsize=None)(self.bitmap)

    def text(self, resource):
        catalog = (self.catalog_address if self.layout['language_kind'] == 'direct' else
                   struct.unpack('<I', self.read(self.catalog_address, 4))[0])
        if not catalog:
            raise ValueError('Native language catalog has not been selected')
        return self._text(resource, catalog)

    def _text(self, resource, catalog):
        if self.layout['last_caption'] < resource < 0x2000000:
            # Some stock value/debug lists store literal C captions instead
            # of catalog IDs. Read only bounded, printable UTF-8 constants.
            raw = bytearray()
            try:
                for index in range(256):
                    byte = self.image.read(resource+index, 1)[0]
                    if not byte:
                        text = raw.decode('utf-8')
                        return (text, ()) if text and text.isprintable() else ('', ())
                    raw.append(byte)
            except (ValueError, UnicodeError):
                pass
            return '', ()
        if not 0 < resource <= self.layout['last_caption']:
            return '', ()
        if resource >= self.layout['supplementary_first']:
            pointer = self.symbols[self.layout['supplementary_symbol']]+(resource-self.layout['supplementary_first'])*66
            read, limit = self.image.read, 28
        else:
            record = self.read(catalog+resource*8, 8)
            _, variants, _, metrics = struct.unpack('<hbBI', record)
            if variants < 1 or not metrics:
                raise ValueError(f'Native menu catalog has not been loaded: resource={resource:#x}, '
                                 f'catalog={catalog:#x}, record={record.hex()}')
            pointer = struct.unpack('<I', self.read(metrics, 4))[0]
            if not pointer:
                raise ValueError('Native menu caption has not been loaded')
            read, limit = self.read, 512
        units = []
        for index in range(limit):
            code = struct.unpack('<H', read(pointer+index*2, 2))[0]
            if not code:
                break
            units.append(code)
        else:
            raise ValueError('Unterminated native menu caption')
        glyphs = tuple(code for code in units if 0xf000 <= code <= 0xf8ff)
        letters = [code-0xe100 if 0xe100 <= code <= 0xe1ff else code
                   for code in units if not 0xf000 <= code <= 0xf8ff]
        name = struct.pack('<'+'H'*len(letters), *letters).decode('utf-16-le').strip()
        return name, glyphs

    @cached_property
    def font(self):
        from tools.fdl import FDL
        from tools.bringup.locators.font_catalog import locate
        registry_address = locate(self.catalog_firmware)['address']
        symbol_address = self.symbols.get('ov48b_font_catalogs')
        if symbol_address is not None and symbol_address != registry_address:
            raise ValueError('Stock font catalog symbol differs from the selected firmware')
        contract = _FONT_CONTRACTS.get(self.catalog_firmware)
        if contract is not None:
            if (self.catalog.entry['source']['sha256'] != contract['firmware_sha256']
                    or self.catalog.data['firmware_sha256'] != contract['firmware_sha256']):
                raise ValueError('Stock font contract differs from the selected firmware identity')
            if registry_address != contract['registry_address']:
                raise ValueError('Stock font registry differs from the selected firmware contract')
            return FDL.from_firmware(
                self.image, registry_address=registry_address,
                expected_address=contract['expected_address'],
                expected_length=contract['expected_length'],
                expected_sha256=contract['expected_sha256'])
        return FDL.from_firmware(self.image, registry_address=registry_address)

    @cached_property
    def vectors(self):
        from tools.gvff import catalog_from_layout
        return catalog_from_layout(self.image, self.catalog.bitmap_catalog)

    def glyph(self, code):
        from PIL import Image
        from tools.fdl import render
        declaration = self.font.glyph(code)
        if declaration is not None and not declaration.program:
            return None  # A real advance-only spacer in the stock font.
        try:
            mask = render(self.font, code)
        except ValueError:
            selected = self.layout['native_glyph']
            if selected is None:
                raise ValueError(f'Native glyph rasterization is unavailable for {self.catalog_firmware}: {code:#x}')
            from importlib import import_module
            module, name = selected.split(':')
            raw, configured, result, calls = getattr(import_module(module), name)(code)
            if configured or result:
                raise ValueError(f'Native menu glyph failed: {code:#x}; {calls[-1]}')
            canvas = calls[-1]['fdl_canvas']
            mask = Image.frombytes('1', (canvas['width'], canvas['height']), raw).convert('L')
        box = mask.getbbox()
        if box is None:
            raise ValueError(f'Empty menu glyph: {code:#x}')
        mask = mask.crop(box)
        image = Image.new('RGBA', mask.size, 'white'); image.putalpha(mask)
        return image

    def vector(self, data):
        from PIL import ImageOps
        from tools.gvff import render
        image = render(data)
        # GVFF primary/secondary source colors are black/white; use the
        # light-on-dark menu palette in documentation, preserving alpha.
        colored = ImageOps.invert(image.convert('RGB')).convert('RGBA')
        colored.putalpha(image.getchannel('A'))
        return colored

    def bitmap(self, resource):
        return self.vector(self.vectors[resource].read(self.image))

    def caption(self, records):
        first, second = records[:2]
        name, glyphs = self.text(first)
        if not name:
            other_name, other_glyphs = self.text(second)
            name = other_name
            if not glyphs:
                glyphs = other_glyphs
        icons = [image for code in glyphs if (image := self.glyph(code)) is not None]
        if not icons:
            bitmap = next((resource for resource in (first, second) if 0xff000000 <= resource <= 0xffffffff), None)
            if bitmap is not None and bitmap <= 0xff000000 + self.catalog.bitmap_catalog['last_index']:
                icons.append(self.bitmap(bitmap))
        return name, self.png(icons)

    @staticmethod
    def png(images):
        images = [image for image in images if image is not None]
        if not images:
            return None
        from PIL import Image
        height = max(image.height for image in images)
        image = Image.new('RGBA', (sum(part.width for part in images), height))
        x = 0
        for part in images:
            image.alpha_composite(part, (x, (height-part.height)//2)); x += part.width
        box = image.getbbox()
        if box is None:
            raise ValueError('Menu artwork has no visible pixels')
        stream = BytesIO(); image.crop(box).save(stream, format='PNG')
        return stream.getvalue()



    def mod_icon(self, item, inventory, artwork):
        resource = artwork.get(item['name'], 0)
        if not resource:
            return None
        if 0xf000 <= resource <= 0xfaff:
            image = self.glyph(resource)
        elif resource >= 0xff000000:
            image = self.bitmap(resource)
        elif 0 < resource < self.layout['supplementary_first']:
            _, glyphs = self.text(resource)
            return self.png([self.glyph(code) for code in glyphs])
        else:
            magic, _, data, size = struct.unpack('<4I', inventory.read(resource, 16))
            if magic != 0x58424d52:
                raise ValueError('Invalid mod bitmap declaration')
            image = self.vector(inventory.read(data, size))
        return self.png([image])
