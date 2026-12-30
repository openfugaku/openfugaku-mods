"""Emscripten imports for the page's font rasterizer, page images, and frame status."""

LIBRARY = r'''
addToLibrary({
  focal_web_before_frame: function(nowMs) {
    const hook = Module['focalBeforeFrame'];
    if (hook) hook(nowMs >>> 0);
  },
  focal_web_image_revision: function(id) {
    const source = Module['focalImage'];
    const image = source ? source(id) : undefined;
    (Module['focalImages'] ??= [])[id] = image;
    return image ? image.revision : -1;
  },
  focal_web_image_size: function(id) {
    const images = Module['focalImages'];
    const image = images ? images[id] : undefined;
    const src = image ? image.source : undefined;
    if (!src) return 0;
    const w = src.naturalWidth || src.width || 0;
    const h = src.naturalHeight || src.height || 0;
    if (w <= 0 || h <= 0) return 0;
    return ((w & 0xffff) << 16) | (h & 0xffff);
  },
  focal_web_upload_image__deps: ['$GL'],
  focal_web_upload_image: function(id) {
    const gl = GL.currentContext.GLctx;
    gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, gl.RGBA, gl.UNSIGNED_BYTE,
                     Module['focalImages'][id].source);
  },
  focal_web_rasterize_glyph: function(code, size, pointer) {
    return Module['focalRasterizeGlyph'](code, size, pointer);
  },
  focal_web_frame_result: function(result, drew, now) {
    Module['focalFrameResult'](result, drew, now);
  },
});
'''


PARITY = r'''
addToLibrary({
  focal_web_parity_result: function(image, bytes, size) {
    Module['focalParityResult'](image, HEAPU8.subarray(bytes, bytes + size));
  },
});
'''


def write(directory, *, capture_parity=False):
    path = directory / "focal_web_js.js"
    path.write_text(LIBRARY + (PARITY if capture_parity else ""), encoding="utf-8")
    return path
