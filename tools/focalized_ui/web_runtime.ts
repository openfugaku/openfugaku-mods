/** Load the Wasm runtime and connect browser input and font services. */
import {
  canvasGlyphSource, createRasterizer, loadXppGlyphs,
  type FocalWebGlyphBitmap, type RasterFontStyle,
} from './web_glyphs.js';

export interface FocalWebModule {
  HEAPU8: Uint8Array;
  _focal_web_search_input(): number;
  _focal_preview_set_material?: (...args: number[]) => void;
  /** Emscripten's reader for a C string the module returned. */
  UTF8ToString?(pointer: number): string;
  ccall(name: string, returnType: string | null, argumentTypes: string[],
        values: unknown[]): number;
}

/** A page image that `Focal_Web_drawImage` draws; a new revision uploads it again. */
export interface FocalImage {
  source: TexImageSource;
  revision: number;
}

export interface FocalWebFactory {
  (options: {
    locateFile: (path: string) => string;
    focalRasterizeGlyph: (code: number, size: number, pointer: number) => number;
    focalFrameResult: (result: number, drew?: number, now?: number) => void;
    focalBeforeFrame: (nowMs: number) => void;
    focalImage: (id: number) => FocalImage | undefined;
  }): Promise<FocalWebModule>;
}

/** Page services for an app with its own per-frame work or images. */
export interface FocalPageServices {
  fontStyles?: readonly RasterFontStyle[];
  beforeFrame?(module: FocalWebModule, nowMs: number): void;
  image?(id: number): FocalImage | undefined;
  /** Target glyph coverage and metrics. A missing glyph fails the preview frame. */
  glyph?(code: number, size: number): FocalWebGlyphBitmap | undefined;
  manualFrames?: boolean;
  setBackdrop?(backdrop: FocalPreviewBackdrop, theme: FocalPreviewTheme): void;
}

export type FocalPreviewInput =
  | { type: 'key'; kind: number; direction?: number; amount?: number }
  | { type: 'touch'; phase: number; x: number; y: number };

/** Work the runtime did: what a screen would cost on a camera. */
export interface FocalFrameWork {
  /** Layout passes since the page started. */
  layouts: number;
  /** Layer contents rendered again since the page started. */
  contentUpdates: number;
  /** Pixels in the eight-row bands the latest frame changed (layouts up to 512 rows). */
  dirtyPixels: number;
  /** Of those, pixels neither opaque nor empty. Counted for an XPP overlay over a picture. */
  translucentPixels: number;
  /** Layers whose content the latest frame rendered again. */
  changedLayers: number[];
}

export interface FocalPage {
  key(kind: number, direction?: number, amount?: number): void;
  /** Start counting frame work and return the counters after the latest frame. */
  frameWork(): FocalFrameWork;
  /** Feed recorded input at its own timestamp, even between draw and scanout. */
  dispatch(nowMs: number, inputs: readonly FocalPreviewInput[]): void;
  /** Run scheduled work and draw at this time, leaving presentation pending. */
  render(nowMs: number, prediction?: readonly [nextMs: number, followingMs: number],
         layoutMs?: number, recordedDraw?: boolean): void;
  /** Prepare one recorded layout while keeping the displayed batch. */
  layout(nowMs: number, layoutMs: number): void;
  /** Paint the prepared batch at its recorded draw. */
  draw(nowMs: number): void;
  /** Acknowledge the preceding render at the recorded display time. */
  presented(nowMs: number, presentationMs?: number): void;
  /** Run a frame at the given guest millisecond with optional target display timing. */
  step(nowMs: number, inputs?: readonly FocalPreviewInput[],
       presentation?: readonly [nextMs: number, followingMs: number, presentedMs?: number]): void;
}

function millisecond(value: unknown): number {
  if (typeof value !== 'number' || !Number.isInteger(value) || value < 0 || value > 0xffffffff)
    throw Error('Invalid replay timestamp');
  return value;
}

export function replayScanout(preview: FocalPage, events: unknown, sequence: number,
                              appEvent: (event: Record<string, unknown>, at: number) => void): void {
  if (!Array.isArray(events) || !Number.isInteger(sequence) || sequence < 0)
    throw Error('Invalid display replay');
  const entries = events.map((entry: unknown): Record<string, unknown> => {
    if (typeof entry !== 'object' || entry === null) throw Error('Invalid replay event');
    return entry as Record<string, unknown>;
  });
  const scanout = entries.find(entry => entry.event === 'scanout' && entry.sequence === sequence);
  if (!scanout) throw Error(`The replay has no scanout ${sequence}`);
  const targetDraw = scanout.draw;
  if (targetDraw === null) throw Error(`Scanout ${sequence} has no recorded source draw`);
  if (targetDraw !== undefined &&
      (typeof targetDraw !== 'number' || !Number.isSafeInteger(targetDraw) || targetDraw < 0))
    throw Error(`Invalid draw recorded for scanout ${sequence}`);
  const linked = entries.some(entry => entry.event === 'scanout' && typeof entry.draw === 'number');
  preview.render(0);
  preview.presented(0);
  for (const event of entries) {
    const at = millisecond(event.at);
    switch (event.event) {
      case 'layout':
        preview.layout(at, millisecond(event.layout));
        break;
      case 'draw':
        preview.draw(at);
        if (targetDraw !== undefined && event.draw === targetDraw) return;
        break;
      case 'render':
        preview.render(at, undefined, millisecond(event.layout), linked);
        if (targetDraw !== undefined && event.draw === targetDraw) return;
        break;
      case 'presented':
        preview.presented(at, event.clock === undefined ? at : millisecond(event.clock));
        break;
      case 'scanout':
        if (event.sequence === sequence) {
          if (targetDraw !== undefined) throw Error(`Scanout ${sequence} has no recorded draw`);
          return;
        }
        break;
      default:
        preview.dispatch(at, []);
        appEvent(event, at);
    }
  }
  throw Error(`The replay has no scanout ${sequence}`);
}

export async function compareScanout(canvas: HTMLCanvasElement, status: HTMLElement, reference: URL): Promise<void> {
  const image = new Image();
  image.src = reference.href;
  await image.decode();
  const { width, height } = canvas;
  if (image.naturalWidth !== width || image.naturalHeight !== height)
    throw Error(`Native scanout dimensions ${image.naturalWidth} × ${image.naturalHeight} differ from ${width} × ${height}`);
  const difference = document.createElement('canvas');
  difference.width = width;
  difference.height = height;
  difference.setAttribute('aria-label', 'RGB pixel differences');
  const context = difference.getContext('2d', { willReadFrequently: true });
  if (!context) throw Error('Could not create the scanout comparison canvas');
  context.drawImage(canvas, 0, 0);
  const browser = context.getImageData(0, 0, width, height).data;
  context.clearRect(0, 0, width, height);
  context.drawImage(image, 0, 0);
  const native = context.getImageData(0, 0, width, height).data;
  const mask = context.createImageData(width, height);
  let different = 0;
  let maximum = 0;
  for (let offset = 0; offset < browser.length; offset += 4) {
    const change = Math.max(Math.abs(browser[offset] - native[offset]),
      Math.abs(browser[offset + 1] - native[offset + 1]),
      Math.abs(browser[offset + 2] - native[offset + 2]));
    if (!change) continue;
    ++different;
    maximum = Math.max(maximum, change);
    mask.data.fill(255, offset, offset + 4);
  }
  const pixels = (value: number): string => value.toLocaleString('en-US');
  status.dataset.comparison = different ? 'different' : 'match';
  const gl = canvas.getContext('webgl');
  if (gl) {
    const debug = gl.getExtension('WEBGL_debug_renderer_info');
    status.title = String(gl.getParameter(debug?.UNMASKED_RENDERER_WEBGL ?? gl.RENDERER));
  }
  status.textContent = different
    ? `${pixels(different)} of ${pixels(width * height)} RGB pixels differ. Maximum channel difference ${maximum}.`
    : `All ${pixels(width * height)} RGB pixels match.`;
  if (different) {
    context.putImageData(mask, 0, 0);
    status.after(difference);
  }
}


const FOCAL_BACK = 2;
export type FocalPreviewSpeed = 1 | 0.25 | 0.1;
export type FocalPreviewBackdrop = 'aurora' | 'stripes' | 'photo' | 'plain';
export type FocalPreviewTheme = 'light' | 'dark';

export interface FocalPreviewMaterial {
  look: 'glass' | 'fujimod';
  quality: number;
  effects: boolean;
  backdrop: boolean;
  merge?: number;
}

export function isPreviewMaterial(value: unknown): value is FocalPreviewMaterial {
  if (typeof value !== 'object' || value === null) return false;
  const material = value as Partial<FocalPreviewMaterial>;
  return (material.look === 'glass' || material.look === 'fujimod') &&
    typeof material.quality === 'number' && Number.isFinite(material.quality) &&
    material.quality >= 0 && material.quality <= 1 &&
    typeof material.effects === 'boolean' && typeof material.backdrop === 'boolean' &&
    (material.merge === undefined || (typeof material.merge === 'number' &&
      Number.isFinite(material.merge) && material.merge >= 0 && material.merge <= 56));
}

export function setPreviewMaterial(module: FocalWebModule, material: FocalPreviewMaterial): void {
  if (!module._focal_preview_set_material) return;
  module.ccall('focal_preview_set_material', null,
    ['number', 'number', 'number', 'number', 'number', 'number'],
    [material.look === 'glass' ? 0 : 1, material.quality,
      Number(material.effects), Number(material.backdrop), material.merge ?? 0,
      Number(material.merge !== undefined)]);
}

function isPreviewSpeed(value: unknown): value is FocalPreviewSpeed {
  return value === 1 || value === 0.25 || value === 0.1;
}

function setPreviewSpeed(module: FocalWebModule, speed: FocalPreviewSpeed): void {
  const result = module.ccall('focal_web_set_speed', 'number', ['number', 'number'],
    [speed, performance.now()]);
  if (result) throw Error(`FocalUI rejected preview speed ${speed}`);
}

function sendKey(module: FocalWebModule, kind: number, direction = 0, amount = 0): void {
  module.ccall('focal_web_key', null, ['number', 'number', 'number', 'number'],
    [kind, direction, amount, performance.now()]);
}

type DensityChoice = 'auto' | '1' | '2' | '3';

function readDensity(url: URL): DensityChoice {
  const value = url.searchParams.get('density');
  return value === '1' || value === '2' || value === '3' ? value : 'auto';
}

function setDensityParam(url: URL, choice: DensityChoice) {
  if (choice === 'auto') url.searchParams.delete('density');
  else url.searchParams.set('density', choice);
}

function installPreviewToolbar(canvas: HTMLCanvasElement) {
  // SDK examples are same-origin frames. Keep the shareable setting on the
  // enclosing docs URL while restarting only the previews and their atlases.
  let host: Window = window;
  try {
    if (parent.location.origin === location.origin) host = parent;
  } catch { /* A cross-origin embed owns only its own URL. */ }
  const hostUrl = new URL(host.location.href);
  const choice = readDensity(hostUrl.searchParams.has('density') ? hostUrl : new URL(location.href));
  const density = choice === 'auto' ? window.devicePixelRatio : Number(choice);
  const docsManageDensity = new URLSearchParams(location.search).get('previewControls') === 'docs';
  const toolbar = document.createElement('div');
  toolbar.style.cssText = 'position:fixed;right:3px;top:3px;z-index:2;display:flex;align-items:center;' +
    'gap:5px;background:#171719df;color:white;padding:2px 5px;border-radius:3px;pointer-events:none;' +
    'font:10px/1.3 system-ui;font-variant-numeric:tabular-nums';
  const select = document.createElement('select');
  select.setAttribute('aria-label', 'Render density');
  select.title = 'Render density';
  select.style.cssText = 'font:inherit;color:inherit;background:#29292d;border:0;border-radius:2px;pointer-events:auto';
  for (const value of ['auto', '1', '2', '3'] as const) {
    select.add(new Option(value === 'auto' ? `Auto (${devicePixelRatio}×)` : `${value}×`, value));
  }
  select.value = choice;
  function restart(next: DensityChoice) {
    const url = new URL(location.href);
    setDensityParam(url, next);
    if (url.href === location.href) location.reload();
    else location.replace(url.href);
  }
  const refresh = () => {
    const next = readDensity(new URL(host.location.href));
    if (next !== choice) restart(next);
  };
  if (host !== window) {
    host.addEventListener('focal-density-change', refresh);
    window.addEventListener('pagehide', () => host.removeEventListener('focal-density-change', refresh), { once: true });
  }
  select.onchange = () => {
    const next = select.value as DensityChoice;
    if (host === window) return restart(next);
    const url = new URL(host.location.href);
    setDensityParam(url, next);
    host.history.replaceState(host.history.state, '', url);
    host.dispatchEvent(new Event('focal-density-change'));
  };
  const dimensions = document.createElement('span');
  const updateDimensions = () => { dimensions.textContent = `${canvas.width} × ${canvas.height}`; };
  updateDimensions();
  const label = document.createElement('span');
  label.className = 'focal-fps';
  label.textContent = 'FPS · min — · avg —';
  if (!docsManageDensity) toolbar.append(select);
  toolbar.append(dimensions, label);
  canvas.after(toolbar);
  let last: number | undefined;
  let elapsed = 0, longest = 0, intervals = 0, published = 0;
  function publish() {
    if (intervals) label.textContent =
      `FPS · min ${Math.round(1000 / longest)} · avg ${Math.round(1000 * intervals / elapsed)}`;
  }
  document.addEventListener('visibilitychange', () => { publish(); last = undefined; });
  function updateFps(drew: boolean, now: number) {
    if (document.hidden) return;
    if (!drew) {
      // A long interval between actual draws can be jank. End a run only
      // when the renderer explicitly skips drawing while the page is visible.
      if (last !== undefined && now - last >= 150) { publish(); last = undefined; }
      return;
    }
    if (last === undefined) {
      elapsed = longest = intervals = 0;
      published = now;
    } else if (now > last) {
      const interval = now - last;
      elapsed += interval;
      longest = Math.max(longest, interval);
      intervals++;
      if (intervals === 1 || now - published >= 250) { publish(); published = now; }
    }
    last = now;
  }
  return { choice, density, updateDimensions, updateFps };
}

export async function startFocalPage(canvas: HTMLCanvasElement, loader: FocalWebFactory,
                                     status: HTMLElement,
                                     services: FocalPageServices = {}): Promise<FocalPage> {
  let module: FocalWebModule;
  let started = false;
  let previewSpeed: FocalPreviewSpeed = 1;
  let previewMaterial: FocalPreviewMaterial | undefined;
  // A replay or a camera-sized page draws at its fixed output size; other
  // previews follow the canvas's CSS size at the chosen density.
  const fixedOutput = services.manualFrames === true || canvas.dataset.layoutWidth !== undefined;
  const width = Number(canvas.dataset.layoutWidth ?? canvas.width);
  const height = Number(canvas.dataset.layoutHeight ?? canvas.height);
  const toolbar = fixedOutput ? undefined : installPreviewToolbar(canvas);
  const density = toolbar?.density ?? Math.max(1, canvas.width / width);
  let missingGlyph = '';
  const glyph = services.glyph ?? await loadXppGlyphs(canvas) ??
    canvasGlyphSource(services.fontStyles, density);
  const rasterize = createRasterizer(() => module.HEAPU8, glyph, description => {
    missingGlyph ||= description;
  });
  const text = (name: string, result: number): string => {
    const pointer = module.ccall(name, 'number', ['number'], [result]);
    return pointer && module.UTF8ToString ? module.UTF8ToString(pointer) : '';
  };
  const errorMessage = (message: string, result: number): string => {
    const name = text('focal_web_error_name', result);
    const detail = name === 'GLYPH_RASTER' ? missingGlyph : text('focal_web_error_detail', result);
    const reason = name ? `${name}, ${result}` : String(result);
    return `${message} (${reason})${detail ? ` — ${detail}` : ''}`;
  };
  let afterFrame = (): void => {};
  let cssWidth = 0, cssHeight = 0;
  const adaptiveDensity = toolbar?.choice === 'auto' &&
    new URLSearchParams(location.search).get('motionDensity') === 'adaptive';
  let densityLimit = Infinity;
  let slowIntervals = 0;
  let previousDraw: number | undefined;
  let lastDraw = 0;
  function trackMotionDensity(drew: boolean, now: number) {
    if (!toolbar) return;
    if (document.hidden || !drew) {
      previousDraw = undefined;
      slowIntervals = 0;
      if (document.hidden || now - lastDraw >= 150) densityLimit = Infinity;
      return;
    }
    if (previousDraw !== undefined) {
      const interval = now - previousDraw;
      slowIntervals = interval >= 32 ? slowIntervals + 1 : 0;
      if (slowIntervals === 4) {
        // Pixel cost scales with area. Keep at least one pixel per CSS pixel.
        const density = Math.min(toolbar.density, densityLimit);
        densityLimit = Math.max(1, Math.floor(density * Math.sqrt(18 / interval) * 4) / 4);
        slowIntervals = 0;
      }
    }
    previousDraw = lastDraw = now;
  }
  if (toolbar) {
    const observer = new ResizeObserver(([entry]) => {
      cssWidth = entry.contentRect.width;
      cssHeight = entry.contentRect.height;
    });
    observer.observe(canvas);
  }

  const updateSearchInput = installSearchInput(canvas, width, height);
  window.addEventListener('message', (event: MessageEvent<unknown>) => {
    if (window.parent === window || event.source !== window.parent ||
        event.origin !== window.location.origin || typeof event.data !== 'object' ||
        event.data === null || !('type' in event.data)) return;
    const data = event.data;
    if (typeof data === 'object' && data !== null && 'type' in data &&
        data.type === 'focal-preview-material' && isPreviewMaterial(data)) {
      previewMaterial = data;
      if (started) setPreviewMaterial(module, previewMaterial);
      return;
    }
    if (data.type === 'focal-preview-speed' && 'speed' in data && isPreviewSpeed(data.speed)) {
      previewSpeed = data.speed;
      if (started) setPreviewSpeed(module, previewSpeed);
      return;
    }
    if (data.type !== 'focal-preview-backdrop' || !('backdrop' in data) || !('theme' in data)) return;
    const backdrop = data.backdrop;
    const theme = data.theme;
    if ((backdrop === 'aurora' || backdrop === 'stripes' || backdrop === 'photo' || backdrop === 'plain') &&
        (theme === 'light' || theme === 'dark')) {
      services.setBackdrop?.(backdrop, theme);
    }
  });
  if (window.parent !== window) {
    window.parent.postMessage({ type: 'focal-preview-ready' }, window.location.origin);
  }
  module = await loader({
    locateFile: path => new URL(path, import.meta.url).href,
    focalRasterizeGlyph: rasterize,
    focalBeforeFrame: nowMs => {
      missingGlyph = '';
      if (!started) return;
      if (toolbar && cssWidth > 0 && cssHeight > 0) {
        if (toolbar.choice === 'auto' && toolbar.density !== window.devicePixelRatio) {
          location.reload();
          return;
        }
        const density = Math.min(toolbar.density, densityLimit);
        const w = Math.max(1, Math.round(cssWidth * density));
        const h = Math.max(1, Math.round(cssHeight * density));
        if (canvas.width !== w || canvas.height !== h) {
          canvas.width = w;
          canvas.height = h;
          toolbar.updateDimensions();
          module.ccall('focal_web_resize', null, ['number', 'number'], [w, h]);
        }
      }
      services.beforeFrame?.(module, nowMs);
    },
    focalImage: id => services.image?.(id),
    focalFrameResult: (result, drew, now) => {
      if (!result && now !== undefined) {
        if (adaptiveDensity) trackMotionDensity(Boolean(drew), now);
        toolbar?.updateFps(Boolean(drew), now);
      }
      updateSearchInput(started && !result ? module : undefined);
      if (result) {
        status.dataset.state = 'error';
        status.textContent = errorMessage('FocalUI frame failed', result);
        console.error(status.textContent);
      } else {
        if (!status.dataset.state) status.dataset.state = 'ready';
        afterFrame();
      }
    },
  });

  installAccessibility(module);
  if (previewMaterial) setPreviewMaterial(module, previewMaterial);
  if (fixedOutput && (canvas.width !== width || canvas.height !== height))
    module.ccall('focal_web_resize', null, ['number', 'number'], [canvas.width, canvas.height]);
  const result = module.ccall('focal_web_start', 'number',
    ['string', 'number', 'number', 'number', 'number'],
    [`#${CSS.escape(canvas.id)}`, width, height, density, Number(services.manualFrames ?? false)]);
  if (result) throw Error(errorMessage('FocalUI could not initialize its WebGL preview', result));
  started = true;
  if (!services.manualFrames) setPreviewSpeed(module, previewSpeed);
  let workPointer = 0;
  const frameWork = (): FocalFrameWork => {
    workPointer ||= module.ccall('focal_web_frame_stats', 'number', ['number'], [1]);
    const words = new DataView(module.HEAPU8.buffer, workPointer);
    const word = (index: number): number => words.getUint32(4 * index, true);
    return {
      layouts: word(0), contentUpdates: word(1), dirtyPixels: word(2), translucentPixels: word(3),
      changedLayers: Array.from({ length: word(4) }, (_, index) => word(5 + index)),
    };
  };
  let inputArrived = (): void => {};
  if (new URLSearchParams(window.location.search).has('stats')) {
    // "?stats" shows what the screen did since the latest input.
    const line = document.createElement('p');
    line.id = 'frame-work';
    line.setAttribute('role', 'status');
    line.style.cssText = 'margin: 6px 0 0; font: 12px/1.4 ui-monospace, monospace; color: #aaa;';
    status.after(line);
    const area = width * height;
    let previous = frameWork();
    let origin = previous;
    let frames = 0;
    let dirtyPeak = 0;
    let translucentPeak = 0;
    const show = (): void => {
      const layouts = previous.layouts - origin.layouts;
      const updates = previous.contentUpdates - origin.contentUpdates;
      Object.assign(line.dataset, {
        frames: String(frames), layouts: String(layouts), updates: String(updates),
        dirty: dirtyPeak.toFixed(1), translucent: translucentPeak.toFixed(1),
      });
      const count = (value: number, noun: string): string => `${value} ${noun}${value === 1 ? '' : 's'}`;
      line.textContent = `since the latest input: ${count(frames, 'frame')} drawn · ${count(layouts, 'layout')} · `
        + `${count(updates, 'layer update')} · peak ${dirtyPeak.toFixed(1)}% of the screen dirty · `
        + `peak ${translucentPeak.toFixed(1)}% translucent`;
    };
    inputArrived = () => {
      origin = previous;
      frames = 0;
      dirtyPeak = translucentPeak = 0;
      show();
    };
    afterFrame = () => {
      const work = frameWork();
      if (work.layouts !== previous.layouts || work.contentUpdates !== previous.contentUpdates ||
          work.dirtyPixels) {
        ++frames;
        dirtyPeak = Math.max(dirtyPeak, 100 * work.dirtyPixels / area);
        translucentPeak = Math.max(translucentPeak, 100 * work.translucentPixels / area);
      }
      previous = work;
      show();
    };
    show();
  }
  let frameTime = 0;
  let awaitingPresentation = false;
  const checkTime = (nowMs: number): void => {
    if (!services.manualFrames) throw Error('Manual frames are disabled');
    if (!Number.isInteger(nowMs) || nowMs < frameTime || nowMs > 0xffffffff)
      throw RangeError('Frame time must be a nondecreasing uint32 millisecond');
  };
  const checkPrediction = (nowMs: number, prediction?: readonly [number, number]): void => {
    if (!prediction) return;
    const [nextMs, followingMs] = prediction;
    if (!Number.isInteger(nextMs) || !Number.isInteger(followingMs) || nextMs < nowMs ||
        followingMs <= nextMs || followingMs > 0xffffffff)
      throw RangeError('Presentation times must be increasing uint32 milliseconds starting at or after the frame time');
  };
  const inputs = (input: FocalPreviewInput, nowMs: number): void => {
    if (input.type === 'key' || input.phase !== 2) inputArrived();
    const args = input.type === 'key'
      ? [input.kind, input.direction ?? 0, input.amount ?? 0, nowMs]
      : [input.phase, input.x, input.y, nowMs];
    module.ccall(input.type === 'key' ? 'focal_web_key' : 'focal_web_touch',
      null, ['number', 'number', 'number', 'number'], args);
  };
  const key = (kind: number, direction = 0, amount = 0): void => {
    inputs({ type: 'key', kind, direction, amount },
      services.manualFrames ? frameTime : performance.now());
  };
  if (!services.manualFrames) {
    const cameraKey = canvas.dataset.cameraKeys === 'true'
      ? (name: string, down: boolean): boolean => {
        if (down) inputArrived();
        return Boolean(module.ccall('focal_web_camera_key', 'number', ['string', 'number', 'number'],
          [name, Number(down), performance.now()]));
      }
      : undefined;
    installInput(canvas, width, height, module, readPreviewActions(), {
      key,
      touch(slot, phase, x, y, pointer) {
        if (phase !== 2) inputArrived();
        module.ccall('focal_web_touch_finger', null,
          ['number', 'number', 'number', 'number', 'number', 'number'],
          [slot, phase, x, y, performance.now(), pointer ? 1 : 0]);
      },
      cameraKey,
    });
  }
  return {
    key,
    frameWork,
    dispatch(nowMs, events) {
      checkTime(nowMs);
      frameTime = nowMs;
      for (const event of events) inputs(event, nowMs);
    },
    render(nowMs, prediction, layoutMs = 0, recordedDraw = false) {
      checkTime(nowMs);
      if (awaitingPresentation && !recordedDraw)
        throw Error('The previous render is awaiting presentation');
      checkPrediction(nowMs, prediction);
      if (!Number.isInteger(layoutMs) || layoutMs < 0 || layoutMs > 0xffffffff)
        throw RangeError('Layout time must be a uint32 millisecond');
      const [nextMs, followingMs] = prediction ?? [0, 0];
      frameTime = nowMs;
      const result = module.ccall('focal_web_render', 'number', ['number', 'number', 'number', 'number', 'number'],
        [nowMs, nextMs, followingMs, layoutMs, Number(recordedDraw)]);
      if (result) throw Error(errorMessage('FocalUI frame failed', result));
      awaitingPresentation = true;
    },
    layout(nowMs, layoutMs) {
      checkTime(nowMs);
      frameTime = nowMs;
      const result = module.ccall('focal_web_layout', 'number', ['number', 'number'],
        [nowMs, millisecond(layoutMs)]);
      if (result) throw Error(errorMessage('FocalUI layout failed', result));
    },
    draw(nowMs) {
      checkTime(nowMs);
      frameTime = nowMs;
      const result = module.ccall('focal_web_draw_prepared', 'number', ['number'], [nowMs]);
      if (result) throw Error(errorMessage('FocalUI draw failed', result));
      awaitingPresentation = true;
    },
    presented(nowMs, presentationMs = nowMs) {
      checkTime(nowMs);
      if (!awaitingPresentation) throw Error('No render is awaiting presentation');
      frameTime = nowMs;
      module.ccall('focal_web_presented', null, ['number'], [millisecond(presentationMs)]);
      awaitingPresentation = false;
    },
    step(nowMs, events = [], presentation) {
      checkTime(nowMs);
      if (awaitingPresentation) throw Error('The previous render is awaiting presentation');
      const [nextMs, followingMs, presentedMs = nowMs] = presentation ?? [0, 0];
      if (presentation) checkPrediction(nowMs, [nextMs, followingMs]);
      if (!Number.isInteger(presentedMs) || presentedMs < nowMs || presentedMs > 0xffffffff)
        throw RangeError('Display acknowledgment time must be a uint32 millisecond at or after the frame time');
      frameTime = nowMs;
      for (const event of events) inputs(event, nowMs);
      const result = module.ccall('focal_web_step', 'number', ['number', 'number', 'number', 'number'],
        [nowMs, nextMs, followingMs, presentedMs]);
      if (result) throw Error(errorMessage('FocalUI frame failed', result));
    },
  };
}

function readPreviewActions(): ReadonlySet<string> {
  const metadata = document.querySelector<HTMLMetaElement>(
    'meta[name="focal-preview-actions"]');
  if (!metadata) return new Set();
  const actions: unknown = JSON.parse(metadata.content);
  if (!Array.isArray(actions) || actions.some(action => typeof action !== 'string'))
    throw Error('Focal preview action metadata is invalid');
  return new Set(actions as string[]);
}

function installSearchInput(canvas: HTMLCanvasElement, width: number, height: number): (module?: FocalWebModule) => void {
  type Box = [x: number, y: number, width: number, height: number];
  let field: { place(box: Box): void; close(): void } | undefined;
  return module => {
    const pointer = module?._focal_web_search_input();
    if (!module || !pointer) {
      field?.close();
      field = undefined;
      return;
    }
    // Canvas bounds and the first three Wasm32 fields after the box.
    const report = new DataView(module.HEAPU8.buffer, pointer, 28);
    const box: Box = [
      report.getFloat32(0, true), report.getFloat32(4, true),
      report.getFloat32(8, true), report.getFloat32(12, true),
    ];
    if (field) {
      field.place(box);
      return;
    }
    const heap = module.HEAPU8;
    const decoder = new TextDecoder();
    const stringAt = (address: number) =>
      address ? decoder.decode(heap.subarray(address, heap.indexOf(0, address))) : '';
    const label = stringAt(report.getUint32(16, true));
    const form = document.createElement('form');
    form.className = 'focal-search-input';
    form.setAttribute('role', 'search');
    const input = document.createElement('input');
    input.type = 'search';
    input.enterKeyHint = 'search';
    input.placeholder = label;
    input.setAttribute('aria-label', label);
    input.value = stringAt(report.getUint32(20, true));
    input.maxLength = report.getUint32(24, true);
    input.addEventListener('input', () => {
      module.ccall('focal_web_search_change', null, ['string'], [input.value]);
    });
    let composing = false;
    input.addEventListener('compositionstart', () => { composing = true; });
    input.addEventListener('compositionend', () => { composing = false; });
    form.addEventListener('submit', event => {
      event.preventDefault();
      if (!composing) sendKey(module, FOCAL_BACK);
    });
    input.addEventListener('keydown', event => {
      if (event.key !== 'Escape' || event.isComposing || composing) return;
      event.preventDefault();
      sendKey(module, FOCAL_BACK);
    });
    form.append(input);
    document.body.append(form);
    let placed = box;
    const resize = () => {
      const canvasBox = canvas.getBoundingClientRect();
      const sx = canvasBox.width / width;
      const sy = canvasBox.height / height;
      form.style.left = `${canvasBox.left + placed[0] * sx}px`;
      form.style.top = `${canvasBox.top + placed[1] * sy}px`;
      form.style.width = `${placed[2]}px`;
      form.style.height = `${placed[3]}px`;
      form.style.transform = `scale(${sx}, ${sy})`;
    };
    const observer = new ResizeObserver(resize);
    observer.observe(canvas);
    window.addEventListener('scroll', resize, true);
    field = {
      place(next) {
        if (next.every((value, index) => value === placed[index])) return;
        placed = next;
        resize();
      },
      close() {
        observer.disconnect();
        window.removeEventListener('scroll', resize, true);
        if (document.activeElement === input) canvas.focus({ preventScroll: true });
        form.remove();
      },
    };
    resize();
    input.focus({ preventScroll: true });
  };
}

function readForcedPalette(): [canvas: number, text: number] {
  const sample = document.createElement('span');
  sample.style.cssText =
    'position:absolute; visibility:hidden; color:CanvasText; background-color:Canvas; forced-color-adjust:none';
  document.body.append(sample);
  const { backgroundColor, color } = getComputedStyle(sample);
  sample.remove();

  // Let the browser convert its computed system colors to sRGB bytes.
  const pixel = document.createElement('canvas');
  pixel.width = pixel.height = 1;
  const context = pixel.getContext('2d', { willReadFrequently: true });
  if (!context) return [0xffffff, 0];
  const rgb = (css: string) => {
    context.fillStyle = css;
    context.fillRect(0, 0, 1, 1);
    const [red, green, blue] = context.getImageData(0, 0, 1, 1).data;
    return (red << 16) | (green << 8) | blue;
  };
  return [rgb(backgroundColor), rgb(color)];
}

function installAccessibility(module: FocalWebModule): void {
  // Bit order follows Focal_Accessibility in focal_ui.h.
  const forced = matchMedia('(forced-colors: active)');
  const queries = [
    matchMedia('(prefers-reduced-motion: reduce)'),
    matchMedia('(prefers-reduced-transparency: reduce)'),
    matchMedia('(prefers-contrast: more)'),
    forced,
  ];
  const update = () => {
    const mask = queries.reduce((flags, query, index) => flags | (Number(query.matches) << index), 0);
    const [canvas, text] = forced.matches ? readForcedPalette() : [0, 0];
    module.ccall('focal_web_accessibility', null, ['number', 'number', 'number'], [mask, canvas, text]);
  };
  for (const query of queries) query.addEventListener('change', update);
  matchMedia('(prefers-color-scheme: dark)').addEventListener('change', () => {
    if (forced.matches) update();
  });
  update();
}

interface PreviewInput {
  key(kind: number, direction: number, amount?: number): void;
  touch(slot: number, phase: number, x: number, y: number, pointer: boolean): void;
  /** A camera key by name, through the runtime's key filter; true when taken. */
  cameraKey?(name: string, down: boolean): boolean;
}

function installInput(canvas: HTMLCanvasElement, width: number, height: number, module: FocalWebModule,
                     previewActions: ReadonlySet<string>, input: PreviewInput): void {
  canvas.tabIndex = 0;
  // Mirrors FOCAL_FINGERS. Keep a pointer in its slot until it ends.
  const pointers: (PointerEvent | undefined)[] = [undefined, undefined];
  const slotOf = (event: PointerEvent): number =>
    pointers.findIndex(pointer => pointer?.pointerId === event.pointerId);
  const touch = (slot: number, phase: number, x: number, y: number, pointer = false): void =>
    input.touch(slot, phase, x, y, pointer);
  const key = (kind: number, direction: number, amount = 0) => input.key(kind, direction, amount);
  const point = (event: PointerEvent): [number, number] => {
    const box = canvas.getBoundingClientRect();
    return [
      (event.clientX - box.left) * width / box.width,
      (event.clientY - box.top) * height / box.height,
    ];
  };
  const hover = (event: PointerEvent, inside: boolean): void => {
    const [x, y] = point(event);
    module.ccall('focal_web_pointer_hover', null,
      ['number', 'number', 'number', 'number'], [x, y, inside ? 1 : 0, performance.now()]);
  };
  canvas.addEventListener('contextmenu', event => event.preventDefault());
  canvas.addEventListener('pointerdown', event => {
    if (event.button !== 0 || slotOf(event) !== -1) return;
    if (pointers.some(pointer => pointer &&
        (pointer.pointerType !== 'touch' || event.pointerType !== 'touch'))) return;
    const slot = pointers.indexOf(undefined);
    if (slot === -1) return;
    canvas.focus({ preventScroll: true });
    canvas.setPointerCapture(event.pointerId);
    pointers[slot] = event;
    touch(slot, 1, ...point(event), event.pointerType !== 'touch');
  });
  canvas.addEventListener('pointermove', event => {
    const slot = slotOf(event);
    if (slot !== -1) {
      pointers[slot] = event;
      touch(slot, 2, ...point(event));
    } else if (!pointers.some(Boolean) && (event.pointerType === 'mouse' || event.pointerType === 'pen')) {
      hover(event, true);
    }
  });
  const end = (event: PointerEvent): void => {
    const slot = slotOf(event);
    const last = pointers[slot];
    if (!last) return;
    pointers[slot] = undefined;
    const canceled = event.type !== 'pointerup';
    const [x, y] = point(event.type === 'lostpointercapture' ? last : event);
    touch(slot, canceled ? 4 : 3, x, y);
    if (event.pointerType === 'mouse' || event.pointerType === 'pen') {
      hover(event, !canceled && x >= 0 && y >= 0 && x < width && y < height);
    }
  };
  canvas.addEventListener('pointerup', end);
  canvas.addEventListener('pointercancel', end);
  canvas.addEventListener('lostpointercapture', end);
  canvas.addEventListener('pointerleave', event => {
    if (event.pointerType === 'mouse' || event.pointerType === 'pen') hover(event, false);
  });
  // The keyboard and an embedding page's camera buttons use the same input path.
  const buttons = new Map<string, [number, number, number?]>([
    ['ArrowUp', [0, 0]], ['ArrowDown', [0, 1]], ['ArrowLeft', [0, 2]], ['ArrowRight', [0, 3]],
    ['Enter', [1, 0]], [' ', [1, 0]], ['Escape', [FOCAL_BACK, 0]],
    ['[', [3, 0, -1]], [']', [3, 0, 1]],
  ]);
  const held = new Map<string, string>();
  const pressCameraKey = (identity: string, name: string): boolean => {
    if (held.has(identity)) return true;
    if (!input.cameraKey?.(name, true)) return false;
    held.set(identity, name);
    return true;
  };
  const releaseCameraKey = (identity: string): boolean => {
    const name = held.get(identity);
    if (name === undefined) return false;
    held.delete(identity);
    return input.cameraKey?.(name, false) ?? false;
  };
  let heldActivation: string | undefined;
  const activationFeedback = (pressed: boolean) => {
    module.ccall('focal_web_activation_feedback', null, ['number', 'number'],
      [Number(pressed), performance.now()]);
  };
  const releaseActivation = () => {
    if (heldActivation === undefined) return;
    heldActivation = undefined;
    activationFeedback(false);
  };
  window.addEventListener('keydown', event => {
    if (event.defaultPrevented || event.target instanceof HTMLInputElement) return;
    if (event.ctrlKey || event.altKey || event.metaKey || event.isComposing) return;
    const button = buttons.get(event.key);
    if (!button) {
      if (pressCameraKey(event.code || event.key.toLowerCase(), event.key.toLowerCase()))
        event.preventDefault();
      return;
    }
    event.preventDefault();
    if ((event.key === 'Enter' || event.key === ' ') && !event.repeat) {
      releaseActivation();
      heldActivation = event.key;
      activationFeedback(true);
    }
    key(...button);
  });
  window.addEventListener('keyup', event => {
    if (event.key === heldActivation) releaseActivation();
    if (releaseCameraKey(event.code || event.key.toLowerCase())) event.preventDefault();
  });
  window.addEventListener('blur', () => {
    releaseActivation();
    for (const identity of held.keys()) releaseCameraKey(identity);
  });
  canvas.addEventListener('blur', releaseActivation);
  // An embedding page sends keys by name and touches in screen pixels.
  window.addEventListener('message', (event: MessageEvent<unknown>) => {
    if (window.parent === window || event.source !== window.parent ||
        event.origin !== window.location.origin ||
        typeof event.data !== 'object' || event.data === null || !('type' in event.data)) return;
    const data = event.data as {
      type: unknown; key?: unknown; pressed?: unknown; phase?: unknown; x?: unknown; y?: unknown;
      targetId?: unknown;
    };
    if (data.type === 'focal-preview-key' && typeof data.key === 'string') {
      const button = buttons.get(data.key);
      if (button) {
        if (data.pressed !== false) key(...button);
      } else {
        const name = data.key.toLowerCase();
        const identity = `embed:${name}`;
        if (data.pressed === false) releaseCameraKey(identity);
        else if (pressCameraKey(identity, name) && data.pressed !== true) releaseCameraKey(identity);
      }
    } else if (data.type === 'focal-preview-touch' && typeof data.phase === 'number' &&
               typeof data.x === 'number' && typeof data.y === 'number') {
      // A camera-sized page receives touches in its output pixels.
      const scale = canvas.dataset.layoutWidth === undefined ? 1 : width / canvas.width;
      touch(0, data.phase, data.x * scale, data.y * scale);
    } else if (data.type === 'focal-preview-action' && typeof data.targetId === 'string' &&
               previewActions.has(data.targetId)) {
      module.ccall('focal_preview_action', 'number', ['string'], [data.targetId]);
    }
  });
}
