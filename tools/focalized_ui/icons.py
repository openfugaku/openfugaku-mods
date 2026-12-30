"""Generate and preview the Focalized UI's compact OpenVG icon paths."""

from __future__ import annotations

import argparse
import math
import re
import sys
import xml.etree.ElementTree as ET
from dataclasses import dataclass
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw

ROOT = Path(__file__).resolve().parents[2]
ICON_ROOT = ROOT / "decomp/mods/lib/icons"
SVG_ROOT = ROOT / "fujimod/packages/camera-icons/controls"
GENERATED_C = ICON_ROOT / "icons.generated.c"
# Icons only previews draw; camera images never link this table.
PREVIEW_SVG_ROOT = ICON_ROOT / "svg/preview"
PREVIEW_GENERATED_C = ICON_ROOT / "icons_preview.generated.c"
PREVIEW_HEADER = ICON_ROOT / "include/x70_preview_icons.h"
FIXED_SCALE = 16
SUPERSAMPLE = 6

SEGMENT_CODES = {
    "Z": 0x00,
    "M": 0x02,
    "L": 0x04,
    "H": 0x06,
    "V": 0x08,
    "Q": 0x0A,
    "C": 0x0C,
    "SCCW": 0x12,
    "SCW": 0x14,
    "LCCW": 0x16,
    "LCW": 0x18,
}
COORDINATE_COUNTS = {
    "Z": 0, "M": 2, "L": 2, "H": 1, "V": 1, "Q": 4, "C": 6, "A": 7,
    "SCCW": 5, "SCW": 5, "LCCW": 5, "LCW": 5,
}
ARC_FLAGS = {
    "SCCW": (0, 1), "SCW": (0, 0), "LCCW": (1, 1), "LCW": (1, 0),
}
SVG_ARC_OPS = {(0, 1): "SCCW", (0, 0): "SCW",
               (1, 1): "LCCW", (1, 0): "LCW"}
CAPS = {"butt": 0x1700, "round": 0x1701, "square": 0x1702}
JOINS = {"miter": 0x1800, "round": 0x1801, "bevel": 0x1802}
TOKEN = re.compile(r"[A-Za-z]|[-+]?(?:\d+\.?(?:\d*)?|\.\d+)(?:[eE][-+]?\d+)?")
COMMAND = re.compile(r"[MLHVQCAZ]")


@dataclass(frozen=True)
class PathCommand:
    op: str
    values: tuple[float, ...] = ()


@dataclass(frozen=True)
class Icon:
    name: str
    icon_id: int
    paths: tuple[IconPath, ...]

    @property
    def path_data_bytes(self) -> int:
        return sum(path.path_data_bytes for path in self.paths)


@dataclass(frozen=True)
class IconPath:
    commands: tuple[PathCommand, ...]
    segments: bytes
    coordinates: tuple[int, ...]
    paint_modes: int
    fill_rule: int
    stroke_width: int
    stroke_miter_limit: int
    stroke_cap: int
    stroke_join: int

    @property
    def path_data_bytes(self) -> int:
        return len(self.segments) + 2 * len(self.coordinates)


def icon_id(name: str) -> int:
    value = 0x811C9DC5
    for byte in name.encode("ascii"):
        value = ((value ^ byte) * 0x01000193) & 0xFFFFFFFF
    index = value & 0x00FFFFFF
    return index or 1


def parse_path(data: str) -> tuple[PathCommand, ...]:
    tokens = TOKEN.findall(data)
    residue = TOKEN.sub("", data)
    if residue.replace(",", "").strip():
        raise ValueError(f"unsupported SVG path syntax: {residue!r}")
    commands: list[PathCommand] = []
    index = 0
    active: str | None = None
    while index < len(tokens):
        if tokens[index].isalpha():
            active = tokens[index]
            index += 1
            if not COMMAND.fullmatch(active):
                raise ValueError(f"unsupported SVG path command {active!r}")
        if active is None:
            raise ValueError("SVG path data must begin with a command")
        op = active
        if op == "Z":
            commands.append(PathCommand("Z"))
            active = None
            continue
        count = COORDINATE_COUNTS[op]
        start = index
        while index < len(tokens) and not tokens[index].isalpha():
            index += 1
        remaining = index - start
        if not remaining or remaining % count:
            raise ValueError(f"incomplete SVG {op} command")
        groups = [tuple(float(value) for value in tokens[pos:pos + count])
                  for pos in range(start, index, count)]
        for group_index, values in enumerate(groups):
            if op == "M" and group_index:
                commands.append(PathCommand("L", values))
            elif op == "A":
                rx, ry, rotation, large_arc, sweep, x, y = values
                if large_arc not in (0.0, 1.0) or sweep not in (0.0, 1.0):
                    raise ValueError("SVG arc flags must be zero or one")
                if rx == 0 or ry == 0:
                    commands.append(PathCommand("L", (x, y)))
                else:
                    # SVG viewBox Y increases downward; OpenVG user-space Y
                    # increases upward, so an SVG clockwise sweep becomes OpenVG CCW.
                    arc_op = SVG_ARC_OPS[(int(large_arc), int(sweep))]
                    commands.append(PathCommand(
                        arc_op, (abs(rx), abs(ry), rotation, x, y)))
            else:
                commands.append(PathCommand(op, values))
        if op == "M":
            active = "L"
    return tuple(commands)


def _arc_points(start: tuple[float, float], command: PathCommand,
                scale: float) -> list[tuple[float, float]]:
    rx, ry, rotation, end_x, end_y = command.values
    large_arc, sweep = ARC_FLAGS[command.op]
    end = (end_x, end_y)
    rx, ry = abs(rx), abs(ry)
    if start == end or rx == 0 or ry == 0:
        return [end]

    phi = math.radians(rotation % 360.0)
    cos_phi, sin_phi = math.cos(phi), math.sin(phi)
    half_x, half_y = (start[0] - end_x) / 2, (start[1] - end_y) / 2
    prime_x = cos_phi * half_x + sin_phi * half_y
    prime_y = -sin_phi * half_x + cos_phi * half_y
    radius_ratio = prime_x ** 2 / rx ** 2 + prime_y ** 2 / ry ** 2
    if radius_ratio > 1:
        factor = math.sqrt(radius_ratio)
        rx *= factor
        ry *= factor

    numerator = max(0.0, rx ** 2 * ry ** 2 - rx ** 2 * prime_y ** 2 -
                    ry ** 2 * prime_x ** 2)
    denominator = rx ** 2 * prime_y ** 2 + ry ** 2 * prime_x ** 2
    direction = -1.0 if large_arc == sweep else 1.0
    coefficient = direction * math.sqrt(numerator / denominator) if denominator else 0.0
    center_prime_x = coefficient * rx * prime_y / ry
    center_prime_y = coefficient * -ry * prime_x / rx
    center_x = cos_phi * center_prime_x - sin_phi * center_prime_y + \
        (start[0] + end_x) / 2
    center_y = sin_phi * center_prime_x + cos_phi * center_prime_y + \
        (start[1] + end_y) / 2

    ux = (prime_x - center_prime_x) / rx
    uy = (prime_y - center_prime_y) / ry
    vx = (-prime_x - center_prime_x) / rx
    vy = (-prime_y - center_prime_y) / ry
    theta = math.atan2(uy, ux)
    delta = math.atan2(ux * vy - uy * vx, ux * vx + uy * vy)
    if not sweep and delta > 0:
        delta -= 2 * math.pi
    elif sweep and delta < 0:
        delta += 2 * math.pi
    steps = max(4, math.ceil(abs(delta) * math.sqrt(max(rx, ry) * scale / 2.8)))
    points = []
    for index in range(1, steps + 1):
        angle = theta + delta * index / steps
        points.append((center_x + cos_phi * rx * math.cos(angle) -
                       sin_phi * ry * math.sin(angle),
                       center_y + sin_phi * rx * math.cos(angle) +
                       cos_phi * ry * math.sin(angle)))
    points[-1] = end
    return points


def _path_subpaths(commands: tuple[PathCommand, ...], steps: int = 16,
                   scale: float = 1.0
                   ) -> list[tuple[list[tuple[float, float]], bool]]:
    subpaths: list[tuple[list[tuple[float, float]], bool]] = []
    points: list[tuple[float, float]] | None = None
    current = (0.0, 0.0)
    start = current

    def begin(point: tuple[float, float]) -> None:
        nonlocal points, start, current
        points = [point]
        start = point
        current = point
        subpaths.append((points, False))

    for command in commands:
        op, values = command.op, command.values
        if op == "M":
            begin((values[0], values[1]))
            continue
        if points is None:
            raise ValueError("SVG path must move before drawing")
        if op == "Z":
            subpaths[-1] = (points, True)
            current = start
            continue
        if op == "L":
            current = (values[0], values[1])
            points.append(current)
        elif op == "H":
            current = (values[0], current[1])
            points.append(current)
        elif op == "V":
            current = (current[0], values[0])
            points.append(current)
        elif op == "Q":
            origin = current
            control = (values[0], values[1])
            end = (values[2], values[3])
            for step in range(1, steps + 1):
                t = step / steps
                inverse = 1.0 - t
                points.append((inverse * inverse * origin[0] +
                               2 * inverse * t * control[0] + t * t * end[0],
                               inverse * inverse * origin[1] +
                               2 * inverse * t * control[1] + t * t * end[1]))
            current = end
        elif op == "C":
            origin = current
            first = (values[0], values[1])
            second = (values[2], values[3])
            end = (values[4], values[5])
            for step in range(1, steps + 1):
                t = step / steps
                inverse = 1.0 - t
                points.append((inverse ** 3 * origin[0] +
                               3 * inverse ** 2 * t * first[0] +
                               3 * inverse * t ** 2 * second[0] + t ** 3 * end[0],
                               inverse ** 3 * origin[1] +
                               3 * inverse ** 2 * t * first[1] +
                               3 * inverse * t ** 2 * second[1] + t ** 3 * end[1]))
            current = end
        elif op in ARC_FLAGS:
            points.extend(_arc_points(current, command, scale))
            current = (values[3], values[4])
        else:
            raise ValueError(f"unsupported path command {op!r}")
    return subpaths


def _shape_name(path: Path) -> str:
    name = path.stem
    if not re.fullmatch(r"[a-z][a-z0-9_]*", name):
        raise ValueError(f"icon filenames must use lowercase snake case: {path.name}")
    return name


def compile_svg(path: Path) -> Icon:
    name = _shape_name(path)
    root = ET.parse(path).getroot()
    if root.tag.rsplit("}", 1)[-1] != "svg":
        raise ValueError(f"{path}: root element must be svg")
    view_box = [float(value) for value in root.get("viewBox", "").replace(",", " ").split()]
    if view_box != [0.0, 0.0, 24.0, 24.0]:
        raise ValueError(f"{path}: viewBox must be 0 0 24 24")
    paths: list[IconPath] = []
    for element in root:
        if element.tag.rsplit("}", 1)[-1] != "path" or len(element):
            raise ValueError(f"{path}: only path elements are supported")
        unsupported = set(element.attrib) - {
            "d", "fill", "stroke", "stroke-width", "stroke-linecap",
            "stroke-linejoin", "stroke-miterlimit", "fill-rule",
        }
        if unsupported:
            raise ValueError(f"{path}: unsupported path attributes {sorted(unsupported)}")
        source = parse_path(element.get("d", ""))
        fill = element.get("fill", "none").lower()
        stroke = element.get("stroke", "none").lower()
        fill_rule = element.get("fill-rule", "nonzero").lower()
        if fill not in {"none", "white", "#fff", "#ffffff", "currentcolor"}:
            raise ValueError(f"{path}: only white fills are supported")
        if stroke not in {"none", "white", "#fff", "#ffffff", "currentcolor"}:
            raise ValueError(f"{path}: only white strokes are supported")
        if fill_rule not in {"nonzero", "evenodd"}:
            raise ValueError(f"{path}: fill-rule must be nonzero or evenodd")
        if fill == "none" and stroke == "none":
            raise ValueError(f"{path}: path needs a fill or stroke")
        line_cap = element.get("stroke-linecap", "butt").lower()
        line_join = element.get("stroke-linejoin", "miter").lower()
        if line_cap not in CAPS:
            raise ValueError(f"{path}: unsupported stroke-linecap {line_cap!r}")
        if line_join not in JOINS:
            raise ValueError(f"{path}: unsupported stroke-linejoin {line_join!r}")
        stroke_width = float(element.get("stroke-width", "1")) if stroke != "none" else 0
        miter_limit = float(element.get("stroke-miterlimit", "4")) if stroke != "none" else 4
        if not math.isfinite(stroke_width) or stroke_width < 0:
            raise ValueError(f"{path}: stroke-width must be nonnegative")
        if stroke != "none" and stroke_width == 0:
            raise ValueError(f"{path}: a stroked path needs a positive stroke-width")
        if not math.isfinite(miter_limit) or miter_limit <= 0:
            raise ValueError(f"{path}: stroke-miterlimit must be positive")
        stroke_width_fixed = round(stroke_width * FIXED_SCALE)
        miter_limit_fixed = round(miter_limit * FIXED_SCALE)
        if stroke_width_fixed > 65535 or miter_limit_fixed > 65535:
            raise ValueError(f"{path}: stroke settings exceed fixed-point range")

        quantized: list[PathCommand] = []
        segments = bytearray()
        coordinates: list[int] = []
        for command in source:
            values = tuple(round(value * FIXED_SCALE) for value in command.values)
            if any(value < -32768 or value > 32767 for value in values):
                raise ValueError(f"{path}: fixed-point coordinate is out of range")
            quantized.append(PathCommand(command.op, tuple(value / FIXED_SCALE
                                                             for value in values)))
            segments.append(SEGMENT_CODES[command.op])
            coordinates.extend(values)
        if len(segments) > 65535 or len(coordinates) > 65535:
            raise ValueError(f"{path}: path exceeds the OpenVG path limits")
        paint_modes = (2 if fill != "none" else 0) | (1 if stroke != "none" else 0)
        paths.append(IconPath(
            tuple(quantized), bytes(segments), tuple(coordinates), paint_modes,
            0x1900 if fill_rule == "evenodd" else 0x1901,
            stroke_width_fixed, miter_limit_fixed, CAPS[line_cap], JOINS[line_join]))
    if not paths:
        raise ValueError(f"{path}: no drawable paths")
    return Icon(name, icon_id(name), tuple(paths))


def svg_paths() -> list[Path]:
    """Use the same filename order for SDK controls and camera-specific controls."""
    shared = list(SVG_ROOT.glob("*.svg"))
    if not shared:
        raise ValueError(f"no SVG icons found in {SVG_ROOT}")
    return sorted([*shared, *(ICON_ROOT / "svg").glob("*.svg")], key=lambda path: path.name)


def preview_svg_paths() -> list[Path]:
    return sorted(PREVIEW_SVG_ROOT.glob("*.svg"), key=lambda path: path.name)


def compile_icons(paths: list[Path] | None = None) -> tuple[Icon, ...]:
    icons = tuple(compile_svg(path) for path in (svg_paths() if paths is None else paths))
    ids: dict[int, str] = {}
    for icon in icons:
        if icon.icon_id in ids:
            raise ValueError(f"icon ID collision: {ids[icon.icon_id]} and {icon.name}")
        ids[icon.icon_id] = icon.name
    return icons


def compile_preview_icons() -> tuple[Icon, ...]:
    """The camera icons and the preview-only icons, as previews link them."""
    camera = compile_icons()
    preview = compile_icons(preview_svg_paths())
    ids = {icon.icon_id: icon.name for icon in camera}
    for icon in preview:
        if icon.icon_id in ids:
            raise ValueError(f"icon ID collision: {ids[icon.icon_id]} and {icon.name}")
    return tuple(sorted((*camera, *preview), key=lambda icon: icon.name))


def encode_commands(commands: tuple[PathCommand, ...]) -> tuple[bytes, tuple[int, ...]]:
    segments = bytearray()
    coordinates: list[int] = []
    for command in commands:
        segments.append(SEGMENT_CODES[command.op])
        coordinates.extend(round(value * FIXED_SCALE) for value in command.values)
    return bytes(segments), tuple(coordinates)


def decode_commands(segments: bytes, coordinates: tuple[int, ...]
                    ) -> tuple[PathCommand, ...]:
    output: list[PathCommand] = []
    offset = 0
    by_code = {code: op for op, code in SEGMENT_CODES.items()}
    for segment in segments:
        try:
            op = by_code[segment]
        except KeyError as error:
            raise ValueError(f"unsupported generated OpenVG segment {segment:#x}") from error
        count = COORDINATE_COUNTS[op]
        values = tuple(coordinates[offset:offset + count])
        if len(values) != count:
            raise ValueError("generated path has too few coordinates")
        output.append(PathCommand(op, tuple(value / FIXED_SCALE for value in values)))
        offset += count
    if offset != len(coordinates):
        raise ValueError("generated path has unused coordinates")
    return tuple(output)


def generated_source(icons: tuple[Icon, ...], table: str = "x70_icon_definition",
                     header: str = "include/x70_icons.h") -> str:
    lines = [
        "/* Generated by tools/focalized_ui/icons.py. Do not edit. */",
        f'#include "{header}"',
        "",
    ]
    for icon in icons:
        for path_index, path in enumerate(icon.paths):
            prefix = f"x70_icon_{icon.name}_{path_index}"
            lines.append(f"static const unsigned char {prefix}_segments[] = {{")
            for start in range(0, len(path.segments), 16):
                values = ", ".join(
                    f"0x{value:02x}" for value in path.segments[start:start + 16])
                lines.append(f"    {values},")
            lines.extend(["};", f"static const short {prefix}_coordinates[] = {{"])
            for start in range(0, len(path.coordinates), 12):
                values = ", ".join(
                    str(value) for value in path.coordinates[start:start + 12])
                lines.append(f"    {values},")
            lines.extend(["};", ""])
        lines.append(
            f"static const struct x70_icon_path_definition "
            f"x70_icon_{icon.name}_paths[] = {{")
        for path_index, path in enumerate(icon.paths):
            prefix = f"x70_icon_{icon.name}_{path_index}"
            lines.append(
                f"    {{ {prefix}_segments, {prefix}_coordinates, "
                f"{len(path.segments)}, {len(path.coordinates)}, "
                f"{path.stroke_width}, {path.stroke_miter_limit}, "
                f"0x{path.stroke_cap:04x}, 0x{path.stroke_join:04x}, "
                f"0x{path.fill_rule:04x}, {path.paint_modes} }},")
        lines.extend(["};", ""])
    lines.append(f"const struct x70_icon_definition {table}s[] = {{")
    for icon in icons:
        lines.append(
            f'    {{ "{icon.name}", X70_ICON_ID(0x{icon.icon_id:06x}u), '
            f"{len(icon.paths)}, x70_icon_{icon.name}_paths }},")
    lines.extend([
        "};",
        f"const unsigned int {table}_count =",
        f"    sizeof {table}s / sizeof {table}s[0];",
        "",
    ])
    return "\n".join(lines)


def validate_id_macros(icons: tuple[Icon, ...], header: Path = ICON_ROOT / "include/x70_icons.h"
                       ) -> None:
    source = header.read_text()
    for icon in icons:
        macro = f"X70_ICON_{icon.name.upper()}"
        expected = rf"#define\s+{macro}\s+X70_ICON_ID\(0x{icon.icon_id:06x}u\)"
        if not re.search(expected, source):
            raise ValueError(f"{header} must define {macro} with ID {icon.icon_id:06x}")


def _paint_span(draw: ImageDraw.ImageDraw, left: float, right: float,
                y: int, width: int) -> None:
    first = max(0, math.ceil(left - 0.5))
    last = min(width - 1, math.ceil(right - 0.5) - 1)
    if first <= last:
        draw.line((first, y, last, y), fill=255)


def _fill_mask(commands: tuple[PathCommand, ...], size: int, scale: float,
               fill_rule: int) -> Image.Image:
    mask = Image.new("L", (size, size), 0)
    draw = ImageDraw.Draw(mask)
    contours = []
    for points, _closed in _path_subpaths(commands, steps=20, scale=scale):
        if len(points) < 3:
            continue
        scaled = [(x * scale, y * scale) for x, y in points]
        if scaled[-1] == scaled[0]:
            scaled.pop()
        if len(scaled) >= 3:
            contours.append(scaled)

    for y in range(size):
        scan = y + 0.5
        crossings: list[tuple[float, int]] = []
        for points in contours:
            for index, first in enumerate(points):
                second = points[(index + 1) % len(points)]
                if first[1] <= scan < second[1]:
                    direction = 1
                elif second[1] <= scan < first[1]:
                    direction = -1
                else:
                    continue
                x = first[0] + (scan - first[1]) * \
                    (second[0] - first[0]) / (second[1] - first[1])
                crossings.append((x, direction))
        crossings.sort()
        inside = False
        winding = 0
        start = 0.0
        index = 0
        while index < len(crossings):
            x = crossings[index][0]
            count = 0
            direction = 0
            while index < len(crossings) and abs(crossings[index][0] - x) < 1e-7:
                count += 1
                direction += crossings[index][1]
                index += 1
            if fill_rule == 0x1900:
                if count % 2:
                    if not inside:
                        start = x
                    else:
                        _paint_span(draw, start, x, y, size)
                    inside = not inside
            else:
                before = winding
                winding += direction
                if before == 0 and winding != 0:
                    start = x
                elif before != 0 and winding == 0:
                    _paint_span(draw, start, x, y, size)
    return mask


def _stroke_mask(commands: tuple[PathCommand, ...], path: IconPath,
                 size: int, scale: float) -> Image.Image:
    mask = Image.new("L", (size, size), 0)
    draw = ImageDraw.Draw(mask)
    line_width = max(1, round(path.stroke_width / FIXED_SCALE * scale))
    radius = line_width / 2
    for points, closed in _path_subpaths(commands, steps=20, scale=scale):
        if len(points) < 2:
            continue
        scaled = [(x * scale, y * scale) for x, y in points]
        if closed and scaled[-1] != scaled[0]:
            scaled.append(scaled[0])
        elif not closed and path.stroke_cap == CAPS["square"]:
            first_dx = scaled[1][0] - scaled[0][0]
            first_dy = scaled[1][1] - scaled[0][1]
            last_dx = scaled[-1][0] - scaled[-2][0]
            last_dy = scaled[-1][1] - scaled[-2][1]
            first_length = math.hypot(first_dx, first_dy) or 1.0
            last_length = math.hypot(last_dx, last_dy) or 1.0
            scaled[0] = (scaled[0][0] - first_dx * radius / first_length,
                         scaled[0][1] - first_dy * radius / first_length)
            scaled[-1] = (scaled[-1][0] + last_dx * radius / last_length,
                          scaled[-1][1] + last_dy * radius / last_length)
        draw.line(scaled, fill=255, width=line_width,
                  joint="curve" if path.stroke_join == JOINS["round"] else None)
        if not closed and path.stroke_cap == CAPS["round"]:
            for x, y in (scaled[0], scaled[-1]):
                draw.ellipse((x - radius, y - radius, x + radius, y + radius),
                             fill=255)
    return mask


def render_icon(icon: Icon, size: int, color: tuple[int, int, int] = (255, 255, 255)
                ) -> Image.Image:
    if size <= 0:
        raise ValueError("icon size must be positive")
    scale = size * SUPERSAMPLE / 24
    canvas_size = size * SUPERSAMPLE
    mask = Image.new("L", (canvas_size, canvas_size), 0)
    for path in icon.paths:
        commands = decode_commands(path.segments, path.coordinates)
        layer = Image.new("L", (canvas_size, canvas_size), 0)
        if path.paint_modes & 2:
            layer = ImageChops.lighter(
                layer, _fill_mask(commands, canvas_size, scale, path.fill_rule))
        if path.paint_modes & 1:
            layer = ImageChops.lighter(
                layer, _stroke_mask(commands, path, canvas_size, scale))
        mask = ImageChops.lighter(mask, layer)
    mask = mask.resize((size, size), Image.Resampling.BOX)
    image = Image.new("RGBA", (size, size), (*color, 0))
    image.putalpha(mask)
    return image


def preview_sheet(icons: tuple[Icon, ...], sizes: tuple[int, ...] = (24, 32, 36)
                  ) -> Image.Image:
    gutter, label_height = 18, 22
    native_column_width = max(80, max(sizes))
    enlarged_column_width = max(120, max(sizes) * 4)
    width = gutter + len(icons) * (native_column_width + gutter) + \
        len(icons) * (enlarged_column_width + gutter) + gutter
    height = gutter + sum(size * 4 + label_height + gutter for size in sizes)
    sheet = Image.new("RGBA", (width, height), (32, 36, 42, 255))
    draw = ImageDraw.Draw(sheet)
    y = gutter
    for size in sizes:
        for index, icon in enumerate(icons):
            x = gutter + index * (native_column_width + gutter)
            draw.text((x, y), f"{icon.name} {size}px", fill=(230, 234, 240, 255))
            image = render_icon(icon, size)
            sheet.alpha_composite(
                image, (x + (native_column_width - size) // 2,
                        y + label_height + (size * 4 - size) // 2))
        enlarged_x = gutter + len(icons) * (native_column_width + gutter)
        for index, icon in enumerate(icons):
            x = enlarged_x + index * (enlarged_column_width + gutter)
            draw.text((x, y), f"{icon.name} {size}px x4",
                      fill=(230, 234, 240, 255))
            image = render_icon(icon, size).resize(
                (size * 4, size * 4), Image.Resampling.NEAREST)
            sheet.alpha_composite(
                image, (x + (enlarged_column_width - size * 4) // 2,
                        y + label_height))
        y += size * 4 + label_height + gutter
    return sheet


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true",
                        help="fail when icons.generated.c is out of date")
    parser.add_argument("--preview", type=Path,
                        help="write native 24/32/36 icons and 4x enlargements to this PNG")
    args = parser.parse_args(argv)
    icons = compile_icons()
    validate_id_macros(icons)
    preview_icons = compile_preview_icons()
    validate_id_macros(compile_icons(preview_svg_paths()), PREVIEW_HEADER)
    for path, output in ((GENERATED_C, generated_source(icons)),
                         (PREVIEW_GENERATED_C, generated_source(preview_icons))):
        if args.check:
            if not path.exists() or path.read_text() != output:
                print(f"{path} is out of date; run python tools/focalized_ui/icons.py",
                      file=sys.stderr)
                return 1
        else:
            path.write_text(output)
    for icon in icons:
        print(f"{icon.name}: {icon.path_data_bytes} bytes of fixed-point path data")
    if args.preview:
        args.preview.parent.mkdir(parents=True, exist_ok=True)
        preview_sheet(icons).save(args.preview)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
