/** The page's font rasterizer behind FocalUI's shared glyph provider. */

/** X70_GLYPHS_SCRATCH_BYTES: the fixed alpha buffer in glyph_raster.c. */
const GLYPH_SCRATCH_BYTES = 100 * 100;
const FONT_FAMILY = '"Source Sans 3", "Helvetica Neue", "Arial", sans-serif';

/** A registered real-font face. C selects an entry with X70_FONT_RASTER_STYLE. */
export interface RasterFontStyle {
  family: string;
  weight: number;
  letterSpacingEm?: number;
}

/** The C `struct Focal_WebGlyph` the shared provider fills and publishes. */
export interface FocalWebGlyphRecord {
  width: number;
  height: number;
  left: number;
  top: number;
  advance: number;
  alpha: number;
}

export interface FocalWebGlyphBitmap {
  density?: number;
  alpha: Uint8Array;
  width: number;
  height: number;
  left: number;
  top: number;
  advance: number;
}

export function glyphRecord(memory: Uint8Array, pointer: number): FocalWebGlyphRecord {
  const view = new DataView(memory.buffer, pointer, 24);
  return {
    width: view.getUint32(0, true),
    height: view.getUint32(4, true),
    left: view.getInt32(8, true),
    top: view.getInt32(12, true),
    advance: view.getFloat32(16, true),
    alpha: view.getUint32(20, true),
  };
}

export function glyphMetrics(memory: Uint8Array, pointer: number,
                             bitmap: FocalWebGlyphBitmap): void {
  const view = new DataView(memory.buffer, pointer, 24);
  view.setUint32(0, bitmap.width, true);
  view.setUint32(4, bitmap.height, true);
  view.setInt32(8, bitmap.left, true);
  view.setInt32(12, bitmap.top, true);
  view.setFloat32(16, bitmap.advance, true);
}

function fontWeight(family: string, size: number, weight: number): string {
  return `${weight} ${Math.max(1, size)}px ${family}`;
}

export function rasterizeGlyph(measure: CanvasRenderingContext2D,
                               glyph: CanvasRenderingContext2D,
                               page: number, family: string,
                               code: number, size: number, style?: RasterFontStyle, density = 1): FocalWebGlyphBitmap {
  const character = String.fromCodePoint(code);
  // X70_GLYPH_SIZE packs the condensed em width in its high byte.
  const fontSize = size & 0xff;
  const scale = (((size >> 8) & 0xff) || fontSize) / fontSize;
  const font = fontWeight(style?.family ?? family, fontSize, style?.weight ?? 400);
  measure.font = font;
  const metrics = measure.measureText(character);
  const advance = style ? metrics.width * scale + (style.letterSpacingEm ?? 0) * fontSize :
    Math.max(1, Math.round(metrics.width * scale));
  const ascent = metrics.fontBoundingBoxAscent || fontSize * 0.8;
  const descent = metrics.fontBoundingBoxDescent || fontSize * 0.2;
  // A display run uses the declared em-height line box, as CSS line-height:1.
  const baseline = style ? (fontSize + ascent - descent) / 2 : Math.round(ascent);
  // The layout uses an em-height cell, but the ink can extend outside it.
  // Preserve its bearings and the line's baseline when packing the bitmap.
  const inkLeft = Math.floor(-metrics.actualBoundingBoxLeft * scale);
  const inkTop = Math.floor(baseline - metrics.actualBoundingBoxAscent);
  const inkRight = Math.ceil(metrics.actualBoundingBoxRight * scale);
  const inkBottom = Math.ceil(baseline + metrics.actualBoundingBoxDescent);
  if (inkLeft >= inkRight || inkTop >= inkBottom)
    return { alpha: new Uint8Array(), width: 0, height: 0, left: 0, top: 0, advance };

  // Canvas antialiasing can extend one pixel beyond the reported ink bounds.
  const left = inkLeft - 1;
  const top = inkTop - 1;
  const logicalWidth = inkRight - inkLeft + 2;
  const logicalHeight = inkBottom - inkTop + 2;
  density = Math.max(1, Math.min(density, Math.floor(page / Math.max(logicalWidth, logicalHeight))));
  const width = logicalWidth * density;
  const height = logicalHeight * density;
  glyph.clearRect(0, 0, page, page);
  glyph.save();
  glyph.scale(scale * density, density);
  glyph.font = font;
  glyph.fillStyle = '#fff';
  glyph.fillText(character, -left / scale, baseline - top);
  glyph.restore();
  const pixels = glyph.getImageData(0, 0, width, height).data;
  const alpha = new Uint8Array(width * height);
  for (let index = 0; index < alpha.length; ++index) alpha[index] = pixels[index * 4 + 3];
  return { alpha, width, height, left, top, advance, density };
}

type GlyphSource = (code: number, size: number) => FocalWebGlyphBitmap | undefined;

function validSize(size: number): boolean {
  const height = size & 0xff;
  const width = size >> 8;
  return Number.isInteger(size) && size > 0 && size <= 0xffff &&
    height > 0 && height <= 100 && width < height;
}

function isPrivateUse(code: number): boolean {
  return (code >= 0xe000 && code <= 0xf8ff) ||
    (code >= 0xf0000 && code <= 0xffffd) ||
    (code >= 0x100000 && code <= 0x10fffd);
}

function resizePictogram(variants: Map<number, FocalWebGlyphBitmap>, size: number):
    FocalWebGlyphBitmap | undefined {
  const height = size & 0xff;
  const cellWidth = (size >> 8) || height;
  let closest: { distance: number; height: number; cellWidth: number; bitmap: FocalWebGlyphBitmap } | undefined;
  for (const [sourceSize, bitmap] of variants) {
    const sourceHeight = sourceSize & 0xff;
    const sourceWidth = (sourceSize >> 8) || sourceHeight;
    const distance = Math.abs(sourceHeight - height) + Math.abs(sourceWidth - cellWidth);
    if (!closest || distance < closest.distance)
      closest = { distance, height: sourceHeight, cellWidth: sourceWidth, bitmap };
  }
  if (!closest) return undefined;
  const { bitmap } = closest;
  const xScale = cellWidth / closest.cellWidth;
  const yScale = height / closest.height;
  const width = bitmap.width ? Math.max(1, Math.round(bitmap.width * xScale)) : 0;
  const pixelsHigh = bitmap.height ? Math.max(1, Math.round(bitmap.height * yScale)) : 0;
  const left = Math.round(bitmap.left * xScale);
  const top = Math.round(bitmap.top * yScale);
  const advance = Math.round(bitmap.advance * xScale);
  if (width > 255 || pixelsHigh > 255 || width * pixelsHigh > GLYPH_SCRATCH_BYTES ||
      left < -128 || left > 127 || top < -128 || top > 127 || advance > 255) return undefined;
  const alpha = new Uint8Array(width * pixelsHigh);
  for (let y = 0; y < pixelsHigh; ++y) {
    const row = Math.min(bitmap.height - 1, Math.floor((y + 0.5) * bitmap.height / pixelsHigh));
    for (let x = 0; x < width; ++x) {
      const column = Math.min(bitmap.width - 1, Math.floor((x + 0.5) * bitmap.width / width));
      alpha[y * width + x] = bitmap.alpha[row * bitmap.width + column];
    }
  }
  return { alpha, width, height: pixelsHigh, left, top, advance };
}

/** Decode XPG1 glyph cells extracted from a paused XPP atlas. */
export function readXppGlyphs(bytes: ArrayBuffer, fallback?: GlyphSource): GlyphSource {
  const view = new DataView(bytes);
  if (bytes.byteLength < 8 || view.getUint32(0, false) !== 0x58504731)
    throw Error('Invalid XPP glyph fixture header');
  const count = view.getUint32(4, true);
  // xpp_glyph_fixture.FIXTURE_CAPACITY: merged captures exceed one atlas.
  if (!count || count > 4096) throw Error('Invalid XPP glyph count');
  const glyphs = new Map<number, Map<number, FocalWebGlyphBitmap>>();
  let offset = 8;
  for (let index = 0; index < count; ++index) {
    if (offset + 11 > bytes.byteLength) throw Error('Truncated XPP glyph metrics');
    const code = view.getUint32(offset, true);
    const size = view.getUint16(offset + 4, true);
    const width = view.getUint8(offset + 6);
    const height = view.getUint8(offset + 7);
    const left = view.getInt8(offset + 8);
    const top = view.getInt8(offset + 9);
    const advance = view.getUint8(offset + 10);
    let variants = glyphs.get(code);
    const length = width * height;
    offset += 11;
    if (code > 0x10ffff || !validSize(size) || variants?.has(size) ||
        Boolean(width) !== Boolean(height) || length > GLYPH_SCRATCH_BYTES ||
        offset + length > bytes.byteLength) throw Error(`Invalid XPP glyph at index ${index}`);
    const alpha = new Uint8Array(bytes, offset, length);
    if (!variants) {
      variants = new Map();
      glyphs.set(code, variants);
    }
    variants.set(size, { width, height, left, top, advance, alpha });
    offset += length;
  }
  if (offset !== bytes.byteLength) throw Error('Trailing bytes in XPP glyph fixture');
  return (code, size) => {
    if (!validSize(size)) return undefined;
    const variants = glyphs.get(code);
    const exact = variants?.get(size);
    if (exact || !fallback) return exact;
    if (isPrivateUse(code)) return variants && resizePictogram(variants, size);
    return fallback(code, size);
  };
}

export async function loadXppGlyphs(canvas: HTMLCanvasElement): Promise<GlyphSource | undefined> {
  const fixture = canvas.dataset.xppGlyphs;
  if (!fixture) return undefined;
  const response = await fetch(fixture);
  if (!response.ok) throw Error(`Could not load XPP glyphs (${response.status})`);
  const fallback = canvas.dataset.xppGlyphFallback === 'canvas' ? canvasGlyphSource() : undefined;
  return readXppGlyphs(await response.arrayBuffer(), fallback);
}

export function canvasGlyphSource(styles: readonly RasterFontStyle[] = [],
                                  density = window.devicePixelRatio): GlyphSource {
  const canvas = document.createElement('canvas');
  canvas.width = canvas.height = GLYPH_SCRATCH_BYTES ** 0.5;
  const glyph = canvas.getContext('2d', { willReadFrequently: true });
  const measure = document.createElement('canvas').getContext('2d');
  if (!glyph || !measure) throw Error('Canvas 2D is unavailable');

  return (code, size) => {
    const styleId = size >>> 16;
    const style = styleId ? styles[styleId - 1] : undefined;
    if (styleId && !style) return undefined;
    const bitmap = rasterizeGlyph(measure, glyph, canvas.width, FONT_FAMILY, code, size, style,
                                  Math.ceil(density));
    return bitmap.width <= canvas.width && bitmap.height <= canvas.height ? bitmap : undefined;
  };
}

/** The C atlas owns its pages. A review build can supply the target's glyphs. */
export function createRasterizer(memory: () => Uint8Array, source = canvasGlyphSource(),
                                 onMissing?: (description: string) => void):
    (code: number, size: number, pointer: number) => number {
  return (code, size, pointer) => {
    const bitmap = source(code, size);
    if (!bitmap) {
      const description = `Missing preview glyph U+${code.toString(16).toUpperCase()} at size ${size}`;
      onMissing?.(description);
      console.error(description);
      return 1;
    }
    const { width, height, alpha } = bitmap;
    if (!Number.isInteger(width) || !Number.isInteger(height) || width < 0 || height < 0 ||
        width > 255 || height > 255 || alpha.length !== width * height ||
        alpha.length > GLYPH_SCRATCH_BYTES) return 1;
    const heap = memory();
    const record = glyphRecord(heap, pointer);
    if (alpha.length) heap.set(alpha, record.alpha);
    glyphMetrics(heap, pointer, bitmap);
    new DataView(heap.buffer, pointer + 24, 4).setUint32(0, bitmap.density ?? 1, true);
    return 0;
  };
}
