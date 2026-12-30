"""Prepare an X-T20 2.11 LUT from a 3D .cube with Rec.709 display RGB output."""

import argparse
from dataclasses import dataclass
import json
from pathlib import Path
import re
from zlib import crc32

import numpy as np

from . import live_residual, prepare_model as model
from .add_live_fit import HEADER, NODES, live_fields


INPUTS = ("F-LOG", "LOG C3", "REC.709")


def read_cube(path):
    title, size, rows = None, None, []
    for line in path.read_text(encoding="utf-8-sig").splitlines():
        content = line.partition("#")[0].strip()
        if not content:
            continue
        key, *values = content.split()
        if key == "TITLE":
            title = content[len(key):].strip().strip('"')
        elif key == "LUT_3D_SIZE":
            if size is not None or len(values) != 1 or not 2 <= int(values[0]) <= 65:
                raise ValueError("expected one LUT_3D_SIZE in 2..65")
            size = int(values[0])
        elif key in ("DOMAIN_MIN", "DOMAIN_MAX", "LUT_3D_INPUT_RANGE"):
            expected = {"DOMAIN_MIN": [0, 0, 0], "DOMAIN_MAX": [1, 1, 1],
                        "LUT_3D_INPUT_RANGE": [0, 1]}[key]
            if list(map(float, values)) != expected:
                raise ValueError("the cube domain must be 0..1")
        elif key == "LUT_1D_SIZE":
            raise ValueError("1D LUTs and combined 1D/3D cubes are unsupported")
        else:
            if size is None or len(values) != 2 or len(rows) >= size ** 3:
                raise ValueError("unexpected cube data or directive")
            rows.append([float(key), *map(float, values)])
    table = np.array(rows, np.float32)
    if size is None or table.shape != (size ** 3, 3) or not np.isfinite(table).all():
        raise ValueError("the cube must contain exactly size³ finite RGB rows")
    return title, table, size


@dataclass
class Candidate:
    mode: str
    matrix: np.ndarray
    points: np.ndarray
    nodes: np.ndarray | None = None


def neutral_curves(address_model, look, matrix):
    neutral = address_model.neutral_sweeps()
    address = model.mix_address(address_model.neutral_address(neutral), matrix)
    target = look.shaped(look.coordinates(np.clip(neutral, 0, address_model.clip), matrix))
    channel = np.arange(3)
    weights = model.BASIS[address[channel, :, channel]]
    values = target[channel, :, channel]
    shared = model.fit_curve(weights.reshape(-1, 28), values.ravel())
    curves = np.stack([model.fit_curve(w, v) for w, v in zip(weights, values, strict=True)])
    return shared, curves


def fit_monochrome(address, target):
    best = None
    for red_weight in (.64, .72, .80, .88, .96):
        red, blue = model.round_code(np.array([red_weight, (1 - red_weight) / 6]) * 1024)
        row = np.array([red, 1024 - red - blue, blue])
        matrix = np.tile(row, (3, 1))
        codes = model.mix_address(address, matrix)[:, 0]
        points = model.fit_curve(model.BASIS[codes], target)
        error = np.mean((model.curve_table(points)[codes] / model.MAX_Y - target) ** 2)
        if best is None or error < best[0]:
            best = error, Candidate("hardware", matrix, points)
    return best[1]


def scoring_axis():
    return ((np.arange(16) + .5) / 16) ** 1.5


def scoring_tints(scale=1):
    rng = np.random.default_rng(20261206)
    light = ((np.arange(2048) + .5) / 2048)[:, None] ** 1.5 * scale
    return light * np.exp(rng.normal(0, .18, (2048, 3)))


def synthetic_samples(clip):
    axis = scoring_axis()
    broad = np.stack(np.meshgrid(axis, axis, axis, indexing="ij"), axis=-1).reshape(-1, 3) * clip
    tinted = scoring_tints(clip.max())
    neutral = np.broadcast_to(np.linspace(0, clip.max(), 2048)[:, None], (2048, 3))
    return np.concatenate((broad, tinted, neutral))


def choose(look, address_model, *, scores=None):
    basis = address_model.gamut if look.kind == "F-LOG" else model.IDENTITY
    grid = model.grid(model.KNOTS)
    shared, curves = neutral_curves(address_model, look, basis)
    nodes = model.pack_residual(look.apply(look.unshape(grid)), grid)

    address, scene = live_residual.sensor_scene(address_model, model.samples(address_model))
    target = look.apply(look.coordinates(scene, basis))
    initial = model.fit_color(address / (model.NATIVE_CODES - 1), target, basis / 1024, shared / model.MAX_Y, 1)[2]
    matrix, points, _ = model.fit_color(address / (model.NATIVE_CODES - 1), target, basis / 1024, initial, 3)
    v2 = Candidate("hardware", matrix, points)
    candidates = {"V2": v2}
    if address_model.inverse is None:
        candidates["Still shared"] = Candidate("residual", basis, shared, nodes)
    else:
        nodes = live_residual.residual_nodes(address_model, look, basis, curves)
    candidates["Still-N"] = Candidate("still-n", basis, curves, nodes)
    if not np.array_equal(basis, model.IDENTITY):
        _, curves = neutral_curves(address_model, look, model.IDENTITY)
        if address_model.inverse is None:
            linear = model.decode_flog(look.unshape(grid))
            nodes = model.pack_residual(look.apply(look.coordinates(linear, basis)), grid)
        else:
            nodes = live_residual.residual_nodes(address_model, look, model.IDENTITY, curves)
        candidates["Still-N identity"] = Candidate("still-n", model.IDENTITY, curves, nodes)
    if address_model.inverse is None and np.all(np.ptp(np.clip(look.table, 0, 1), axis=1) == 0):
        candidates["Rank-one mono"] = fit_monochrome(address, target[:, 0])

    address, scene = live_residual.sensor_scene(address_model, synthetic_samples(address_model.clip))
    reference = model.lab(look.apply(look.coordinates(scene, basis)))
    metrics = {}
    for name, candidate in candidates.items():
        rgb = model.flat_span(address, candidate.matrix, candidate.points, candidate.nodes, still=True)
        error = model.delta_e(reference, model.lab(rgb))
        metrics[name] = np.percentile(error, (95, 99))

    best_tail = min(tail for _, tail in metrics.values())
    limit = best_tail + max(.5, .15 * best_tail)
    eligible = {name: p95 for name, (p95, p99) in metrics.items() if p99 <= limit}
    winner = min(eligible, key=eligible.__getitem__)
    if "V2" in eligible and eligible["V2"] <= eligible[winner] + .15:
        winner = "V2"
    # A candidate whose typical error is far lower may lose only on a synthetic tail near clip; the mean of
    # p95 and p99 then decides.
    balanced = {name: p95 + p99 for name, (p95, p99) in metrics.items()}
    best = min(balanced, key=balanced.__getitem__)
    if balanced[best] < balanced[winner]:
        winner = best
    if scores is not None:
        scores.update(metrics)
    return winner, candidates[winner], v2


def encode_recipe(title, kind, candidate, live):
    def curve(points):
        return {"widths": model.WIDTHS, "points": points.tolist()}

    if candidate.points.ndim == 1:
        curves = {"combined": curve(candidate.points)}
    else:
        curves = {channel: curve(points)
                  for channel, points in zip(("red", "green", "blue"), candidate.points, strict=True)}
    document = {
        "name": title, "input": kind, "base": "provia", "mode": candidate.mode,
        "matrix": candidate.matrix.ravel().tolist(), "chroma": [1024, 1024, 0, 0],
        "luma": {"bounds": [0] * 4, "shift": [0] * 5, "gain": [256] * 5},
        "tone_curve": curves,
        "live": live_fields({"matrix_q10": live.matrix.tolist(), "points_u14": live.points.tolist()}),
    }
    recipe = (json.dumps(document, separators=(",", ":"), allow_nan=False) + "\n").encode("ascii")
    if candidate.nodes is None:
        return recipe, None
    payload = candidate.nodes.tobytes()
    return recipe, HEADER.pack(b"FML1", crc32(recipe), crc32(payload), NODES) + payload


def prepare(path, kind, stem, *, include_live_residual=True):
    if kind not in INPUTS:
        raise ValueError(f"unsupported input transfer {kind!r}")
    title, table, size = read_cube(path)
    title = "".join(c if c.isascii() and c.isprintable() else "?" for c in title or stem)[:27]
    look = model.Look(kind, table, size)
    files, choices = {}, {}
    for base, recipe_ext, table_ext, live_ext in (
        (100, "JSN", "LUT", "LVN"), (400, "JS4", "LU4", "LV4"),
    ):
        address_model = model.AddressModel(base)
        winner, candidate, live = choose(look, address_model)
        recipe, companion = encode_recipe(title, kind, candidate, live)
        files[f"{stem}.{recipe_ext}"] = recipe
        if companion is not None:
            files[f"{stem}.{table_ext}"] = companion
        if include_live_residual:
            points, nodes = live_residual.fit(address_model, look, live.matrix)
            files[f"{stem}.{live_ext}"] = live_residual.encode(recipe, live.matrix, points, nodes)
        choices[base] = winner
    return files, choices


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cube", type=Path)
    parser.add_argument("--input", required=True, choices=INPUTS)
    parser.add_argument("--stem", required=True, help="1–8 ASCII letters, digits or underscores")
    parser.add_argument("--output", required=True, type=Path, help="existing output directory")
    parser.add_argument("--live-residual", action=argparse.BooleanOptionalAction, default=True,
                        help="export LV-N companions (enabled by default)")
    args = parser.parse_args()
    stem = args.stem.upper()
    if not re.fullmatch(r"[A-Za-z0-9_]{1,8}", args.stem):
        parser.error("--stem must contain 1–8 ASCII letters, digits or underscores")
    created = []
    try:
        # Refuse stale companions even if a new hardware recipe would omit them.
        for ext in ("JSN", "LUT", "JS4", "LU4", "LVN", "LV4"):
            path = args.output / f"{stem}.{ext}"
            if path.exists():
                raise FileExistsError(path)
        files, choices = prepare(args.cube, args.input, stem, include_live_residual=args.live_residual)
        for name, data in files.items():
            path = args.output / name
            with path.open("xb") as stream:
                created.append(path)
                stream.write(data)
    except (OSError, ValueError, RuntimeError) as error:
        for path in created:
            path.unlink()
        parser.error(str(error))
    for base, choice in choices.items():
        print(f"DR{base} {choice}")


if __name__ == "__main__":
    main()
