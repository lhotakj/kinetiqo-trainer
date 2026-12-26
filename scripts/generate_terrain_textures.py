#!/usr/bin/env python3
"""Generate original, seamless, CC0/MIT procedural 256x256 PNG textures for Kinetiqo Trainer 3D.

Uses only Python standard library modules (math, random, struct, zlib) so generation
is 100% deterministic, reproducible, and free of external dependencies or copyrighted assets.
"""
from __future__ import annotations

import math
import os
import random
import struct
import zlib
from pathlib import Path

SIZE = 256


def clamp_u8(v: float) -> int:
    if v <= 0.0:
        return 0
    if v >= 255.0:
        return 255
    return int(round(v))


def write_png_rgb(path: Path, pixels: bytearray, width: int = SIZE, height: int = SIZE) -> None:
    def chunk(tag: bytes, data: bytes) -> bytes:
        crc = zlib.crc32(tag + data) & 0xFFFFFFFF
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)

    raw = bytearray()
    stride = width * 3
    for y in range(height):
        raw.append(0)  # filter type: None
        raw.extend(pixels[y * stride:(y + 1) * stride])
    ihdr = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", zlib.compress(bytes(raw), 9)) + chunk(b"IEND", b"")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(png)


def make_tileable_value_noise(seed: int, grid_size: int) -> list[list[float]]:
    rng = random.Random(seed)
    grid = [[rng.random() for _ in range(grid_size)] for _ in range(grid_size)]
    out = [[0.0] * SIZE for _ in range(SIZE)]
    step = SIZE / grid_size
    for y in range(SIZE):
        gy = y / step
        y0 = int(math.floor(gy)) % grid_size
        y1 = (y0 + 1) % grid_size
        fy = gy - math.floor(gy)
        sy = fy * fy * (3.0 - 2.0 * fy)
        for x in range(SIZE):
            gx = x / step
            x0 = int(math.floor(gx)) % grid_size
            x1 = (x0 + 1) % grid_size
            fx = gx - math.floor(gx)
            sx = fx * fx * (3.0 - 2.0 * fx)
            v00 = grid[y0][x0]
            v10 = grid[y0][x1]
            v01 = grid[y1][x0]
            v11 = grid[y1][x1]
            i0 = v00 + (v10 - v00) * sx
            i1 = v01 + (v11 - v01) * sx
            out[y][x] = i0 + (i1 - i0) * sy
    return out


def fbm(seed: int, octaves: tuple[tuple[int, float], ...]) -> list[list[float]]:
    acc = [[0.0] * SIZE for _ in range(SIZE)]
    total = 0.0
    for idx, (g, w) in enumerate(octaves):
        layer = make_tileable_value_noise(seed + idx * 977, g)
        total += w
        for y in range(SIZE):
            row = acc[y]
            lrow = layer[y]
            for x in range(SIZE):
                row[x] += lrow[x] * w
    inv = 1.0 / total
    for y in range(SIZE):
        row = acc[y]
        for x in range(SIZE):
            row[x] *= inv
    return acc


def gen_asphalt() -> bytearray:
    n_macro = fbm(101, ((4, 0.5), (8, 0.35), (16, 0.15)))
    n_grain = fbm(202, ((32, 0.35), (64, 0.4), (128, 0.25)))
    rng = random.Random(303)
    buf = bytearray(SIZE * SIZE * 3)
    for y in range(SIZE):
        for x in range(SIZE):
            base = 92.0 + n_macro[y][x] * 24.0 + (n_grain[y][x] - 0.5) * 30.0
            speck = (rng.random() - 0.5) * 18.0
            # Faint longitudinal tire-wear darkening.
            wear = math.sin(x * 2.0 * math.pi / SIZE * 2.0) * 5.0
            v = base + speck - wear
            i = (y * SIZE + x) * 3
            buf[i] = clamp_u8(v * 0.99)
            buf[i + 1] = clamp_u8(v * 1.0)
            buf[i + 2] = clamp_u8(v * 1.02)
    # Subtle tar-filled hairline cracks (tileable wrap)
    for c in range(4):
        cx = rng.randint(0, SIZE - 1)
        cy = rng.randint(0, SIZE - 1)
        angle = rng.random() * math.pi * 2.0
        for _ in range(90):
            ix = int(cx) % SIZE
            iy = int(cy) % SIZE
            i = (iy * SIZE + ix) * 3
            buf[i] = clamp_u8(buf[i] * 0.62)
            buf[i + 1] = clamp_u8(buf[i + 1] * 0.62)
            buf[i + 2] = clamp_u8(buf[i + 2] * 0.64)
            angle += (rng.random() - 0.5) * 0.65
            cx += math.cos(angle)
            cy += math.sin(angle)
    return buf


def gen_gravel() -> bytearray:
    n_base = fbm(404, ((8, 0.45), (16, 0.35), (32, 0.2)))
    rng = random.Random(505)
    buf = bytearray(SIZE * SIZE * 3)
    for y in range(SIZE):
        for x in range(SIZE):
            t = n_base[y][x]
            r = 112.0 + t * 44.0
            g = 104.0 + t * 40.0
            b = 88.0 + t * 34.0
            i = (y * SIZE + x) * 3
            buf[i] = clamp_u8(r)
            buf[i + 1] = clamp_u8(g)
            buf[i + 2] = clamp_u8(b)
    # Crisp packed pebbles wrapped across edges.
    for _ in range(1800):
        px = rng.randint(0, SIZE - 1)
        py = rng.randint(0, SIZE - 1)
        rad = rng.randint(1, 3)
        shade = rng.uniform(-34.0, 38.0)
        warm = rng.uniform(-8.0, 12.0)
        for dy in range(-rad, rad + 1):
            for dx in range(-rad, rad + 1):
                if dx * dx + dy * dy <= rad * rad:
                    ix = (px + dx) % SIZE
                    iy = (py + dy) % SIZE
                    i = (iy * SIZE + ix) * 3
                    rim = -10.0 if (dx > 0 and dy > 0) else 6.0 if (dx < 0 and dy < 0) else 0.0
                    buf[i] = clamp_u8(buf[i] + shade + warm + rim)
                    buf[i + 1] = clamp_u8(buf[i + 1] + shade + rim)
                    buf[i + 2] = clamp_u8(buf[i + 2] + shade - warm * 0.5 + rim)
    return buf


def gen_dirt() -> bytearray:
    n = fbm(606, ((8, 0.4), (16, 0.35), (64, 0.25)))
    rng = random.Random(707)
    buf = bytearray(SIZE * SIZE * 3)
    for y in range(SIZE):
        for x in range(SIZE):
            t = n[y][x]
            sp = (rng.random() - 0.5) * 18.0
            i = (y * SIZE + x) * 3
            buf[i] = clamp_u8(94.0 + t * 48.0 + sp)
            buf[i + 1] = clamp_u8(74.0 + t * 38.0 + sp * 0.85)
            buf[i + 2] = clamp_u8(50.0 + t * 24.0 + sp * 0.7)
    return buf


def gen_grass() -> bytearray:
    n_patch = fbm(808, ((4, 0.45), (16, 0.35), (64, 0.2)))
    rng = random.Random(909)
    buf = bytearray(SIZE * SIZE * 3)
    for y in range(SIZE):
        for x in range(SIZE):
            t = n_patch[y][x]
            sp = (rng.random() - 0.5) * 18.0
            i = (y * SIZE + x) * 3
            buf[i] = clamp_u8(62.0 + t * 46.0 + sp * 0.6)
            buf[i + 1] = clamp_u8(98.0 + t * 56.0 + sp)
            buf[i + 2] = clamp_u8(46.0 + t * 26.0 + sp * 0.5)
    # Fine grass blades.
    for _ in range(1400):
        bx = rng.randint(0, SIZE - 1)
        by = rng.randint(0, SIZE - 1)
        blen = rng.randint(2, 5)
        light = rng.uniform(10.0, 28.0)
        for k in range(blen):
            ix = (bx + (k // 2)) % SIZE
            iy = (by - k) % SIZE
            i = (iy * SIZE + ix) * 3
            buf[i] = clamp_u8(buf[i] + light * 0.45)
            buf[i + 1] = clamp_u8(buf[i + 1] + light)
            buf[i + 2] = clamp_u8(buf[i + 2] + light * 0.35)
    return buf


def gen_field() -> bytearray:
    n = fbm(1010, ((4, 0.5), (16, 0.35), (64, 0.15)))
    rng = random.Random(1111)
    buf = bytearray(SIZE * SIZE * 3)
    for y in range(SIZE):
        # Seamless agricultural crop rows (16 rows per tile).
        furrow = math.sin(y * 2.0 * math.pi * 16.0 / SIZE)
        crop = 0.5 + 0.5 * furrow
        for x in range(SIZE):
            t = n[y][x]
            sp = (rng.random() - 0.5) * 14.0
            r = 104.0 + crop * 34.0 + (t - 0.5) * 28.0 + sp
            g = 116.0 + crop * 38.0 + (t - 0.5) * 24.0 + sp
            b = 58.0 + crop * 14.0 + (t - 0.5) * 16.0 + sp * 0.6
            i = (y * SIZE + x) * 3
            buf[i] = clamp_u8(r)
            buf[i + 1] = clamp_u8(g)
            buf[i + 2] = clamp_u8(b)
    return buf


def gen_forest_floor() -> bytearray:
    n = fbm(1212, ((8, 0.45), (16, 0.35), (64, 0.2)))
    rng = random.Random(1313)
    buf = bytearray(SIZE * SIZE * 3)
    for y in range(SIZE):
        for x in range(SIZE):
            t = n[y][x]
            sp = (rng.random() - 0.5) * 16.0
            i = (y * SIZE + x) * 3
            buf[i] = clamp_u8(42.0 + t * 38.0 + sp)
            buf[i + 1] = clamp_u8(62.0 + t * 44.0 + sp * 0.9)
            buf[i + 2] = clamp_u8(30.0 + t * 20.0 + sp * 0.5)
    # Fallen pine needles & leaf litter specks.
    for _ in range(900):
        px = rng.randint(0, SIZE - 1)
        py = rng.randint(0, SIZE - 1)
        autumn = rng.random() > 0.45
        i = (py * SIZE + px) * 3
        if autumn:
            buf[i] = clamp_u8(buf[i] + rng.uniform(22, 52))
            buf[i + 1] = clamp_u8(buf[i + 1] + rng.uniform(10, 26))
        else:
            buf[i + 1] = clamp_u8(buf[i + 1] + rng.uniform(14, 30))
    return buf


def gen_rock() -> bytearray:
    n_macro = fbm(1414, ((4, 0.4), (8, 0.3), (16, 0.2), (64, 0.1)))
    rng = random.Random(1515)
    buf = bytearray(SIZE * SIZE * 3)
    for y in range(SIZE):
        for x in range(SIZE):
            # Subtle stratified rock bands wrapped seamlessly.
            strata = 0.5 + 0.5 * math.sin((y * 2.0 * math.pi * 6.0 / SIZE) + n_macro[y][x] * 4.5)
            v = 86.0 + n_macro[y][x] * 62.0 + strata * 26.0 + (rng.random() - 0.5) * 16.0
            i = (y * SIZE + x) * 3
            buf[i] = clamp_u8(v * 0.99)
            buf[i + 1] = clamp_u8(v * 0.97)
            buf[i + 2] = clamp_u8(v * 0.94)
    return buf


def gen_building_facade() -> bytearray:
    # 4 columns x 2 stories per seamless tile -> crisp windows at world scale.
    n = fbm(1616, ((8, 0.5), (32, 0.3), (64, 0.2)))
    buf = bytearray(SIZE * SIZE * 3)
    for y in range(SIZE):
        floor_y = y % 128
        is_slab = floor_y < 8 or floor_y > 120
        for x in range(SIZE):
            col_x = x % 64
            t = n[y][x]
            # Warm sunlit European cream-ochre plaster wall base
            r = 224.0 + (t - 0.5) * 22.0
            g = 204.0 + (t - 0.5) * 20.0
            b = 172.0 + (t - 0.5) * 18.0
            if is_slab:
                r -= 16.0
                g -= 16.0
                b -= 14.0
            # Crisp white window frame & sunlit sky-reflecting glass pane
            in_frame = (14 <= col_x <= 50) and (26 <= floor_y <= 98)
            in_glass = (18 <= col_x <= 46) and (30 <= floor_y <= 94)
            in_mullion = (col_x in (31, 32)) or (floor_y in (61, 62))
            if in_glass and not in_mullion:
                grad = (94 - floor_y) / 64.0
                r = 72.0 + grad * 48.0
                g = 102.0 + grad * 60.0
                b = 138.0 + grad * 68.0
            elif in_frame:
                r = 244.0
                g = 242.0
                b = 236.0
            # Soft sill shadow beneath each window
            elif (14 <= col_x <= 50) and (99 <= floor_y <= 104):
                r *= 0.80
                g *= 0.80
                b *= 0.80
            i = (y * SIZE + x) * 3
            buf[i] = clamp_u8(r)
            buf[i + 1] = clamp_u8(g)
            buf[i + 2] = clamp_u8(b)
    return buf


def gen_building_roof() -> bytearray:
    n = fbm(1818, ((8, 0.5), (32, 0.5)))
    buf = bytearray(SIZE * SIZE * 3)
    for y in range(SIZE):
        row_h = y % 32
        offset = 16 if (y // 32) % 2 else 0
        for x in range(SIZE):
            col_w = (x + offset) % 32
            t = n[y][x]
            edge = 0.72 if (row_h < 3 or col_w < 2) else 1.0
            curve = 0.90 + 0.14 * math.sin(col_w * math.pi / 32.0)
            r = (188.0 + (t - 0.5) * 32.0) * edge * curve
            g = (90.0 + (t - 0.5) * 22.0) * edge * curve
            b = (62.0 + (t - 0.5) * 16.0) * edge * curve
            i = (y * SIZE + x) * 3
            buf[i] = clamp_u8(r)
            buf[i + 1] = clamp_u8(g)
            buf[i + 2] = clamp_u8(b)
    return buf


def gen_water() -> bytearray:
    n1 = fbm(2020, ((4, 0.4), (8, 0.35), (16, 0.25)))
    buf = bytearray(SIZE * SIZE * 3)
    for y in range(SIZE):
        for x in range(SIZE):
            ripple = math.sin(x * 2.0 * math.pi * 6.0 / SIZE + n1[y][x] * 5.0) * \
                     math.cos(y * 2.0 * math.pi * 4.0 / SIZE + n1[y][x] * 4.0)
            spark = max(0.0, ripple) ** 2 * 38.0
            t = n1[y][x]
            i = (y * SIZE + x) * 3
            buf[i] = clamp_u8(28.0 + t * 28.0 + spark * 0.85)
            buf[i + 1] = clamp_u8(78.0 + t * 44.0 + spark * 0.95)
            buf[i + 2] = clamp_u8(138.0 + t * 48.0 + spark)
    return buf


def gen_tree_bark() -> bytearray:
    # Seamless furrowed brown bark with vertical ridges and subtle moss hints.
    n_ridge = fbm(2222, ((8, 0.4), (16, 0.35), (64, 0.25)))
    n_moss = fbm(2323, ((4, 0.55), (16, 0.45)))
    rng = random.Random(2424)
    buf = bytearray(SIZE * SIZE * 3)
    for y in range(SIZE):
        for x in range(SIZE):
            furrow = 0.5 + 0.5 * math.sin(x * 2.0 * math.pi * 12.0 / SIZE + n_ridge[y][x] * 5.0)
            ridge = 0.65 + 0.35 * furrow
            t = n_ridge[y][x]
            sp = (rng.random() - 0.5) * 14.0
            r = (88.0 + t * 44.0) * ridge + sp
            g = (60.0 + t * 30.0) * ridge + sp * 0.8
            b = (40.0 + t * 18.0) * ridge + sp * 0.6
            moss = max(0.0, n_moss[y][x] - 0.62) * 2.1
            if moss > 0.0:
                r = r * (1.0 - moss * 0.45) + 48.0 * (moss * 0.45)
                g = g * (1.0 - moss * 0.45) + 86.0 * (moss * 0.45)
                b = b * (1.0 - moss * 0.45) + 34.0 * (moss * 0.45)
            i = (y * SIZE + x) * 3
            buf[i] = clamp_u8(r)
            buf[i + 1] = clamp_u8(g)
            buf[i + 2] = clamp_u8(b)
    return buf


def gen_foliage_conifer() -> bytearray:
    # Layered dark-spruce & sunlit pine needle tufts with deep inner shadows.
    n = fbm(2525, ((8, 0.4), (16, 0.35), (64, 0.25)))
    rng = random.Random(2626)
    buf = bytearray(SIZE * SIZE * 3)
    for y in range(SIZE):
        for x in range(SIZE):
            t = n[y][x]
            i = (y * SIZE + x) * 3
            buf[i] = clamp_u8(20.0 + t * 28.0)
            buf[i + 1] = clamp_u8(46.0 + t * 48.0)
            buf[i + 2] = clamp_u8(24.0 + t * 24.0)
    for _ in range(2800):
        px = rng.randint(0, SIZE - 1)
        py = rng.randint(0, SIZE - 1)
        ang = rng.uniform(0.0, math.pi * 2.0)
        length = rng.randint(3, 7)
        shade = rng.uniform(-16.0, 38.0)
        warm = rng.uniform(-4.0, 12.0)
        for k in range(length):
            ix = int(px + math.cos(ang) * k) % SIZE
            iy = int(py + math.sin(ang) * k) % SIZE
            i = (iy * SIZE + ix) * 3
            tip = k / max(1, length - 1)
            buf[i] = clamp_u8(buf[i] + shade * 0.45 + warm * tip)
            buf[i + 1] = clamp_u8(buf[i + 1] + shade + 10.0 * tip)
            buf[i + 2] = clamp_u8(buf[i + 2] + shade * 0.4)
    return buf


def gen_foliage_broadleaf() -> bytearray:
    # Rich overlapping oak/beech leaf clusters with sunny highlights and deep shadow gaps.
    n = fbm(2727, ((4, 0.35), (16, 0.4), (64, 0.25)))
    rng = random.Random(2828)
    buf = bytearray(SIZE * SIZE * 3)
    for y in range(SIZE):
        for x in range(SIZE):
            t = n[y][x]
            i = (y * SIZE + x) * 3
            buf[i] = clamp_u8(34.0 + t * 38.0)
            buf[i + 1] = clamp_u8(66.0 + t * 52.0)
            buf[i + 2] = clamp_u8(24.0 + t * 22.0)
    for _ in range(2200):
        cx = rng.randint(0, SIZE - 1)
        cy = rng.randint(0, SIZE - 1)
        rad = rng.randint(2, 5)
        lit = rng.random() > 0.38
        dr = rng.uniform(10.0, 34.0) if lit else rng.uniform(-22.0, -8.0)
        dg = rng.uniform(14.0, 42.0) if lit else rng.uniform(-26.0, -10.0)
        db = rng.uniform(2.0, 14.0) if lit else rng.uniform(-16.0, -6.0)
        for dy in range(-rad, rad + 1):
            for dx in range(-rad, rad + 1):
                if dx * dx + dy * dy <= rad * rad:
                    ix = (cx + dx) % SIZE
                    iy = (cy + dy) % SIZE
                    i = (iy * SIZE + ix) * 3
                    buf[i] = clamp_u8(buf[i] + dr)
                    buf[i + 1] = clamp_u8(buf[i + 1] + dg)
                    buf[i + 2] = clamp_u8(buf[i + 2] + db)
    return buf


def main() -> None:
    out_dir = Path(__file__).resolve().parent.parent / "textures"
    generators = {
        "asphalt_road.png": gen_asphalt,
        "gravel_road.png": gen_gravel,
        "dirt_trail.png": gen_dirt,
        "grass_meadow.png": gen_grass,
        "field_crop.png": gen_field,
        "forest_floor.png": gen_forest_floor,
        "rock_cliff.png": gen_rock,
        "building_facade.png": gen_building_facade,
        "building_roof.png": gen_building_roof,
        "water_surface.png": gen_water,
        "tree_bark.png": gen_tree_bark,
        "foliage_conifer.png": gen_foliage_conifer,
        "foliage_broadleaf.png": gen_foliage_broadleaf,
    }
    for name, fn in generators.items():
        target = out_dir / name
        write_png_rgb(target, fn())
        print(f"Generated {target} ({target.stat().st_size} bytes)")


if __name__ == "__main__":
    main()
