"""Build a FocalUI root for the browser with Emscripten.

The output is an HTML entry point, its ES-module loader and Wasm module, and a
page runtime that connects browser input and fonts. The toolkit and WebGL
backend run in Wasm.
"""
from __future__ import annotations

from dataclasses import dataclass
import hashlib
import html
import json
import os
from pathlib import Path
import re
import shlex
import shutil
import subprocess
import tempfile

from decomp.tools.mod_package_layout import portable_sources
from decomp.tools.ninja_graph import Graph, NinjaWorkspace, write_if_changed
from tools.focalized_ui.host_recipes import common_include_dirs
from tools.focalized_ui.web_js_library import write as write_js_library


ROOT = Path(__file__).resolve().parents[2]
LIBS = ROOT / "decomp/mods/lib"
WEB = LIBS / "focal/web"
EMSDK = Path(os.environ.get("EMSDK", Path.home() / ".local/share/mise/installs/emsdk/6.0.13"))


@dataclass(frozen=True)
class WebBuild:
    html: Path
    wasm: Path
    runtime: Path
    loader: Path
    page: Path
    glyphs: Path
    app: Path
    extra_assets: tuple[Path, ...] = ()

    @property
    def assets(self) -> tuple[Path, ...]:
        """Every file the HTML entry point needs, including itself."""
        return (self.html, self.wasm, self.runtime, self.glyphs, self.loader, self.page,
                *self.extra_assets)


def _library_sources(path: Path) -> list[Path]:
    manifest = json.loads((path / "lib.json").read_text(encoding="utf-8"))
    if "sources" in manifest:
        return [path / name for name in manifest["sources"] if not name.startswith("arch/aarch64/")]
    return portable_sources(path)


def _sources() -> list[Path]:
    """Every portable toolkit source the browser host needs, in link order."""
    names = (
        "rect", "focal/geometry", "focal/effects", "focal/layer-layout", "focal/layer", "focal/motion", "focal/display-list",
        "focal/gl-renderer", "focal/row-window", "focal/ui", "focal/ui/gestures", "focal/components",
        "focal/fluid-kit",
    )
    sources = [LIBS / "clay/clay.c"]
    for name in names:
        directory = LIBS / name
        # The browser host draws through OpenGL ES (WebGL), as the 32-bit
        # bodies do; an arch/aarch64 source is X-Processor 5's variant of the
        # same functions.
        sources.extend(source for source in _library_sources(directory)
                       if not source.relative_to(directory).as_posix().startswith("arch/aarch64/"))
    sources.extend((LIBS / name / source for name, source in (
        ("glyphs", "glyphs.c"), ("glyphs", "wants.c"),
        ("vectors", "lookup.c"), ("vectors", "vectors.c"), ("vectors", "shadow_ids.c"),
        ("icons", "cpu/icons.c"), ("icons", "outline_ids.c"),
        ("icons", "icons_preview.generated.c"), ("icons", "tab_icons.generated.c"),
        ("icons", "raster.c"),
    )))
    sources.extend(_library_sources(WEB))
    sources.extend(sorted((LIBS / "focal-host").glob("*.c")))
    sources.extend(LIBS / "focal-host" / name for name in (
        "camera/engine.c", "camera/page-frames/page_frames.c", "web/provider.c"))
    return sources


def _include_dirs() -> list[Path]:
    return list(dict.fromkeys((WEB / "private", WEB / "include", LIBS / "focal-host/web/include",
                               *common_include_dirs(ROOT, with_settings=False))))


def _emcc() -> Path:
    candidates = (
        EMSDK / "upstream/emscripten/emcc",
        Path(shutil.which("emcc") or ""),
    )
    for candidate in candidates:
        if candidate.is_file():
            return candidate
    raise FileNotFoundError("emcc not found; install emsdk 6.0.13")


def _python() -> str:
    configured = os.environ.get("EMSDK_PYTHON")
    if configured and Path(configured).is_file():
        return configured
    for candidate in (
        ROOT / ".venv/bin/python",
        Path.home() / ".local/share/mise/installs/python/3.14.8/bin/python3.14",
    ):
        if candidate.is_file():
            return str(candidate)
    return shutil.which("python3") or "python3"


def _page_html(title: str, module: str, width: int, height: int,
               xpp_glyphs: str | None = None, output_size: tuple[int, int] | None = None,
               glyph_fallback: bool = False, camera_keys: bool = False,
               actions: tuple[str, ...] = (), font_href: str | None = None) -> str:
    page_title = html.escape(title)
    glyph_attribute = f' data-xpp-glyphs="./{xpp_glyphs}"' if xpp_glyphs else ""
    if glyph_fallback:
        glyph_attribute += ' data-xpp-glyph-fallback="canvas"'
    key_attribute = ' data-camera-keys="true"' if camera_keys else ''
    output_width, output_height = output_size or (width, height)
    layout_attributes = (f' data-layout-width="{width}" data-layout-height="{height}"'
                         if (output_width, output_height) != (width, height) else "")
    font_link = (f'<link rel="preload" as="font" type="font/woff2" crossorigin '
                 f'href="{html.escape(font_href, quote=True)}">' if font_href else "")
    action_metadata = ""
    if actions:
        if len(actions) != len(set(actions)) or any(
                not re.fullmatch(r"[a-z][a-z0-9-]*:[a-z][a-z0-9-]*", action)
                for action in actions):
            raise ValueError("preview actions must be unique namespaced action IDs")
        encoded_actions = html.escape(json.dumps(actions, separators=(",", ":")), quote=True)
        action_metadata = f'<meta name="focal-preview-actions" content="{encoded_actions}">\n'
    return f'''<!doctype html>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
{action_metadata}{font_link}
<title>{page_title}</title>
<style>
  html, body {{ margin: 0; min-height: 100%; background: #000; color: #ddd; font: 14px/1.4 system-ui, sans-serif; }}
  body {{ display: grid; place-items: center; }}
  #frame {{ width: min(100vw, {output_width}px); display: grid; position: relative; }}
  canvas {{
    display: block; width: 100%; height: auto; aspect-ratio: {output_width} / {output_height}; background: #000;
    touch-action: none; -webkit-user-select: none; user-select: none; -webkit-touch-callout: none;
  }}
  .focal-search-input {{ position: fixed; z-index: 1; margin: 0; transform-origin: top left; }}
  .focal-search-input input {{
    box-sizing: border-box; display: block; width: 100%; height: 100%;
    margin: 0; padding: 0; border: 0; outline: 0; background: transparent;
    color: #f8f9fc; font: 16px "Source Sans 3", "Helvetica Neue", Arial, sans-serif;
  }}
  .focal-search-input input::placeholder {{ color: #d6dbe6; }}
  @media (forced-colors: active) {{
    .focal-search-input input, .focal-search-input input::placeholder {{ color: CanvasText; }}
  }}
  #status:not([data-state="error"], [data-comparison]) {{ display: none; }}
  #status[data-state="error"] {{
    position: absolute; inset: 0; display: grid; place-items: center;
    margin: 0; padding: 16px; background: #171719; overflow-wrap: anywhere;
  }}
</style>
<main id="frame"><canvas id="focal" width="{output_width}" height="{output_height}" aria-label="{page_title}"{layout_attributes}{glyph_attribute}{key_attribute}></canvas><p id="status" role="status"></p></main>
<script type="module" src="./{module}.page.js"></script>
'''


def _compile(source: Path, function: str | None, width: int, height: int,
             defines: tuple[str, ...], includes: tuple[Path, ...],
             emcc: Path, env: dict[str, str], extra_sources: tuple[Path, ...],
             actions: tuple[str, ...] = ()) -> list[Path]:
    """Reuse the toolkit objects across multiple roots. Ninja tracks their headers."""
    flags = ["-std=gnu99", "-O2", "-Wno-missing-braces", "-Wno-unused-parameter",
             "-Wno-unused-variable", "-Wno-unknown-pragmas",
             # The browser also draws the four-path Wi-Fi icon and three-path dial icons.
             "-DX70_ICON_RASTER_PATHS=4",
             *(f"-D{name}" for name in defines), *(f"-I{path}" for path in includes)]
    # Parity packets use the camera's atlas layout on both sides.
    if "FOCAL_RENDER_PARITY" not in defines:
        flags.extend(("-DFOCAL_LAYER_GL_ATLAS=1024", "-DFOCAL_LAYER_GL_RADIUS=192",
                      "-DFOCAL_CORNER_MASK_RADIUS=192", "-DFOCAL_LAYER_GL_QUADS=4096"))
    flags.extend(("-DFOCAL_EFFECTS_MESH_VERTICES=16384", "-DFOCAL_EFFECTS_MESH_INDICES=32768"))
    if "FOCAL_PREVIEWS" in defines:
        flags.append("-DFOCAL_LAYER_GL_IMAGES=16")
    context = [str(emcc), env["EMSDK_PYTHON"], env.get("EM_CONFIG"),
               env.get("EM_COMPILER_WRAPPER"), *flags]
    profile = hashlib.sha256(json.dumps(context).encode()).hexdigest()[:24]
    workspace = NinjaWorkspace(ROOT / "out/ninja/focal-web" / profile)
    compiler_inputs = tuple(path for path in (
        emcc, emcc.with_name("emcc.py"), emcc.parent.parent / "bin/clang",
    ) if path.is_file())

    def object_graph():
        graph = Graph(ROOT)
        graph.rule("focal_web_compile", f"{shlex.join([str(emcc), *flags])} -MD -MF $out.d -c $in -o $out",
                   depfile=True, audit=True)
        return graph

    with workspace.locked() as run:
        sources = _sources()
        if "FOCAL_PREVIEWS" in defines:
            sources.append(LIBS / "focal/components/preview/sdk_artwork.c")
        if "FOCAL_RENDER_PARITY" in defines:
            sources.extend((WEB / "tests/render_capture.c",
                            LIBS / "focal/software-renderer/software.c",
                            LIBS / "focal/effects/preview/software_effects.c"))
        graph = object_graph()
        library_dir = run.directory / "library"
        library_dir.mkdir(exist_ok=True)
        library_objects = {}
        for index, item in enumerate(sources):
            obj = library_dir / f"{index:03d}-{item.stem}.o"
            graph.edge([obj], "focal_web_compile", [item], implicit=compiler_inputs)
            library_objects[item.resolve()] = obj
        run.register("library", graph)

        entry_key = hashlib.sha256(json.dumps([str(source), function, width, height, actions]).encode()).hexdigest()[:24]
        app = source
        entry_dir = run.directory / entry_key
        entry_dir.mkdir(exist_ok=True)
        if function:
            app = entry_dir / "focal-web-entry.c"
            targets = ", ".join(json.dumps(name) for name in actions)
            configuration = f"#define FOCAL_PREVIEW_ACTION_TARGETS {targets}\n" if targets else ""
            write_if_changed(
                app,
                configuration + '#include "focal_web.h"\n'
                f'#include {json.dumps(str(source))}\n'
                f'void focal_web_main(void) {{ (void)Focal_Web_init({function}, {width}, {height}); }}\n',
            )
            # This translation unit already provides the component's definitions.
            library_objects.pop(source, None)
        entry_obj = entry_dir / "entry.o"
        graph = object_graph()
        graph.edge([entry_obj], "focal_web_compile", [app], implicit=compiler_inputs)
        extra_objects = []
        for item in extra_sources:
            source_key = hashlib.sha256(os.fsencode(item)).hexdigest()[:16]
            obj = entry_dir / f"{item.stem}-{source_key}.o"
            graph.edge([obj], "focal_web_compile", [item], implicit=compiler_inputs)
            extra_objects.append(obj)
        run.register(f"entry-{entry_key}", graph)
        objects = [*library_objects.values(), entry_obj, *extra_objects]
        try:
            run.build(*objects, env=env, capture_output=True)
        except subprocess.CalledProcessError as error:
            details = '\n'.join(part.strip() for part in (error.stdout, error.stderr) if part)
            if not details:
                raise
            raise RuntimeError(f'Focal web compilation failed\n{details}') from None
    return objects


def build(source: Path, out: Path, *, title: str = "FocalUI",
          width: int = 720, height: int = 480,
          output_size: tuple[int, int] | None = None,
          function: str | None = None, include_dirs: tuple[Path, ...] = (),
          defines: tuple[str, ...] = (), extra_sources: tuple[Path, ...] = (),
          page_source: Path | None = None, exports: tuple[str, ...] = (),
          xpp: bool = False, xpp_glyphs: Path | None = None, glyph_fallback: bool = False,
          camera_keys: bool = False, actions: tuple[str, ...] = (),
          font_href: str | None = None) -> WebBuild:
    """Compile `source` into `out`.

    `source` may define focal_web_main itself. With `function`, it is an
    ordinary preview component and the generated entry includes it and
    initializes the host with that root at the requested size. Source files are
    compiled independently; the output's HTML imports only adjacent files.
    ``output_size`` sets the raster dimensions when the display scales the
    logical layout. ``xpp`` selects XPP font tracking and fit rules.
    ``xpp_glyphs`` bundles an XPG1 fixture and selects the XPP font rules.
    ``glyph_fallback`` allows browser fonts and resampling captured pictograms.
    """
    out = out.resolve()
    if out.suffix != ".html":
        raise ValueError("the web output must end in .html")
    if min(width, height) <= 0:
        raise ValueError("the web layout size must be positive")
    if output_size is not None and min(output_size) <= 0:
        raise ValueError("the web output size must be positive")
    if actions:
        _page_html(title, out.stem, width, height, actions=actions)
        exports = tuple(dict.fromkeys((*exports, "_focal_preview_action")))
    source = source.resolve()
    out.parent.mkdir(parents=True, exist_ok=True)
    module_name = out.stem
    if not re.fullmatch(r"[A-Za-z0-9_][A-Za-z0-9._-]*", module_name):
        raise ValueError("the HTML filename may contain only letters, digits, dots, underscores, and hyphens")
    wasm = out.with_suffix(".wasm")
    runtime_js = out.parent / "focal-runtime.js"
    wasm_js = out.parent / f"{module_name}.wasm.js"
    page_js = out.parent / f"{module_name}.page.js"
    if xpp_glyphs is not None and not xpp_glyphs.is_file():
        raise ValueError("an XPP glyph fixture requires an existing file")
    if glyph_fallback and xpp_glyphs is None:
        raise ValueError("glyph fallback requires an XPP glyph fixture")
    emcc = _emcc()
    env = dict(os.environ, EMSDK_PYTHON=_python())
    if xpp or xpp_glyphs is not None:
        defines = (*defines, "FOCAL_WEB_XPP")
    objects = _compile(source, function, width, height, defines,
                       tuple(dict.fromkeys((*_include_dirs(), *include_dirs))), emcc, env,
                       tuple(path.resolve() for path in extra_sources), actions)
    with tempfile.TemporaryDirectory(prefix="focal-web-") as temporary:
        js_library = write_js_library(Path(temporary), capture_parity="FOCAL_RENDER_PARITY" in defines)
        subprocess.run([
            str(emcc), *objects, "-O2", "-sMODULARIZE=1",
            "-sEXPORT_NAME=FocalModule", "-sENVIRONMENT=web",
            "-sALLOW_MEMORY_GROWTH=1",
            "-sALLOW_TABLE_GROWTH=1",
            "-sEXPORTED_FUNCTIONS=_focal_web_start,_focal_web_step,_focal_web_touch,_focal_web_key,"
            "_focal_web_render,_focal_web_presented,_focal_web_error_name,_focal_web_error_detail,"
            "_focal_web_accessibility,_focal_web_touch_finger,"
            "_focal_web_pointer_hover,_focal_web_activation_feedback,"
            "_focal_web_search_input,_focal_web_search_change,_focal_web_set_speed"
            + "".join("," + entry for entry in exports),
            "-sSTACK_SIZE=65536",
            "-sEXPORTED_RUNTIME_METHODS=ccall,HEAPU8,UTF8ToString",
            "-sEXPORT_ES6=1", "-sASSERTIONS=1",
            f"--js-library={js_library}",
            "-o", str(out.parent / (module_name + ".wasm.js")),
        ], check=True, cwd=ROOT, env=env)
    if not wasm_js.is_file():
        raise RuntimeError("emcc did not write the JavaScript loader")
    generated_wasm = out.parent / f"{module_name}.wasm.wasm"
    if not generated_wasm.is_file():
        raise RuntimeError("emcc did not write the Wasm module")
    generated_wasm.replace(wasm)
    loader = wasm_js.read_text(encoding="utf-8")
    # emcc appends ".wasm" to the JavaScript output name. Point the loader at
    # the adjacent module's final name after moving it.
    loader = loader.replace(f"{module_name}.wasm.wasm", f"{module_name}.wasm")
    wasm_js.write_text(loader, encoding="utf-8")
    # Compile the page and its browser services together.
    runtime_source = out.parent / "focal-runtime.ts"
    glyphs_source = out.parent / "web_glyphs.ts"
    shutil.copy2(ROOT / "tools/focalized_ui/web_runtime.ts", runtime_source)
    shutil.copy2(ROOT / "tools/focalized_ui/web_glyphs.ts", glyphs_source)
    page_input = page_source or ROOT / "tools/focalized_ui/web_page.ts"
    page_typescript = out.parent / f"{module_name}.page.ts"
    page_typescript.write_text(
        page_input.read_text(encoding="utf-8").replace(
            "'./web_runtime.js'", "'./focal-runtime.js'"),
        encoding="utf-8")
    try:
        subprocess.run(["node", str(ROOT / "node_modules/typescript/bin/tsc"),
                        "--ignoreConfig", "--target", "ES2022", "--module", "ESNext",
                        "--moduleResolution", "Bundler", "--strict", "--skipLibCheck",
                        "--outDir", str(out.parent), str(runtime_source),
                        str(glyphs_source), str(page_typescript)], check=True, cwd=ROOT)
    finally:
        runtime_source.unlink(missing_ok=True)
        glyphs_source.unlink(missing_ok=True)
        page_typescript.unlink(missing_ok=True)
    if not runtime_js.is_file() or not page_js.is_file():
        raise RuntimeError("TypeScript did not write the runtime and page modules")
    fixture = out.with_suffix(".glyphs.bin") if xpp_glyphs is not None else None
    if fixture is not None and fixture != xpp_glyphs.resolve():
        shutil.copyfile(xpp_glyphs, fixture)
    out.write_text(_page_html(title, module_name, width, height, fixture.name if fixture else None,
                              output_size, glyph_fallback, camera_keys, actions, font_href),
                   encoding="utf-8")
    return WebBuild(out, wasm, runtime_js, wasm_js, page_js,
                    out.parent / "web_glyphs.js", source, (fixture,) if fixture else ())
